// Copyright (c) 2026 Westward Studio. All Rights Reserved.

// Hardening: what comes from outside the plugin (a cooked database, a recording, a command's JSON) is mutated byte by byte
// and in seeded random ways, and must be refused or read without a crash, a hang or a read outside the data. The mutations
// are fixed by their seeds, so a failure is the same failure every run; run under the sanitizer build for the memory checks.

#include "posedrive_database.h"
#include "posedrive_fake_character_world.h"
#include "posedrive_search.h"
#include "posedrive_takedown_commands.h"
#include "posedrive_takedown_replay.h"
#include "posedrive_takedown_sessions.h"

#include <cmath>
#include <nlohmann/json.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

#define SKIP_WITHOUT_RUST()                                  \
    if (!Native::IsAvailable()) {                            \
        GTEST_SKIP() << "the Rust core is not in this build"; \
    }

/// A small deterministic generator (the same on every platform).
class Seeded final {
public:
    explicit Seeded(const std::uint64_t seed) : m_state(seed * 2862933555777941757ULL + 3037000493ULL) {}
    std::uint64_t Next() noexcept {
        m_state ^= m_state << 13U;
        m_state ^= m_state >> 7U;
        m_state ^= m_state << 17U;
        return m_state;
    }
    std::size_t Below(const std::size_t bound) noexcept {
        return bound == 0U ? 0U : static_cast<std::size_t>(Next() % bound);
    }

private:
    std::uint64_t m_state;
};

PoseSchema SmallSchema() {
    PoseSchema schema;
    schema.id = "small";
    schema.sampleRate = 30.0F;
    schema.rootJoint = "Hips";
    schema.tags = {"walk", "turn"};
    FeatureChannel foot;
    foot.id = "foot";
    foot.kind = ChannelKind::JointPosition;
    foot.joint = "LeftFoot";
    foot.weight = 2.0F;
    schema.channels = {foot};
    return schema;
}

/// A database image built by hand: two clips of 8 and 4 samples of the small schema.
///
/// `metadataSchema` and `metadataClips` are what the image claims; the rows and header always follow `schema` and two
/// clips, so a test can make the two disagree.
std::vector<std::byte> MakeImage(const PoseSchema& schema, const std::vector<DatabaseClip>& metadataClips,
                                 const std::uint32_t tagMask = 1U, const PoseSchema* metadataSchema = nullptr) {
    CompiledSchema compiled;
    EXPECT_TRUE(CompilePoseSchema(schema, compiled).IsValid());
    constexpr std::uint32_t kSamples = 12U;
    std::vector<float> features;
    std::vector<std::uint32_t> clip;
    std::vector<float> time;
    std::vector<std::uint32_t> tags;
    for (std::uint32_t i = 0U; i < kSamples; ++i) {
        const float t = static_cast<float>(i);
        features.insert(features.end(), {t * 0.1F, 1.0F + std::sin(t), 0.25F * t});
        clip.push_back(i < 8U ? 0U : 1U);
        time.push_back(static_cast<float>(i % 8U) / 30.0F);
        tags.push_back(tagMask);
    }
    const std::string metadata = MakeDatabaseMetadata(metadataSchema != nullptr ? *metadataSchema : schema, metadataClips);
    Native::ImageInput input;
    input.dimensions = compiled.dimensions;
    input.quantization = Native::Quantization::Float32;
    input.clipCount = 2U;
    input.sampleRate = schema.sampleRate;
    input.layoutHash = compiled.layoutHash;
    input.features = features;
    const std::vector<float> weights(compiled.dimensions, 2.0F);
    input.weights = weights;
    input.sampleClip = clip;
    input.sampleTime = time;
    input.sampleTags = tags;
    input.metadata = std::as_bytes(std::span<const char>(metadata));
    std::uint64_t size = 0U;
    EXPECT_EQ(Native::ImageSize(input.dimensions, input.quantization, kSamples, metadata.size(), Native::IndexKind::None, size), Native::Status::Ok);
    std::vector<std::byte> image(size);
    std::uint64_t written = 0U;
    EXPECT_EQ(Native::BuildImage(input, image, written), Native::Status::Ok);
    return image;
}

std::vector<DatabaseClip> TwoClips() {
    return {{"walk-forward", true}, {"turn-left", false}};
}


/// Everything a loaded database offers, read through its public surface; none of it may leave the image.
void TouchLoaded(const PoseDatabase& database) {
    const std::uint32_t samples = database.SampleCount();
    const std::uint32_t dims = database.Dimensions();
    std::vector<float> row(dims);
    for (std::uint32_t i = 0U; i < samples && i < 4096U; ++i) {
        static_cast<void>(database.Sample(i));
        static_cast<void>(database.ReadRow(i, row));
    }
    for (std::uint32_t d = 0U; d < dims && d < 4096U; ++d) {
        static_cast<void>(database.Dimension(d));
    }
    static_cast<void>(database.Clips());
    static_cast<void>(database.RawRows());
    std::vector<float> query(dims, 0.5F);
    std::vector<SearchHit> hits(4U);
    SearchQuery request;
    request.features = query;
    request.k = 4U;
    static_cast<void>(SearchPoseDatabase(database, request, hits));
}

TEST(PoseDriveFuzzTest, ACookedDatabaseWithAnyByteChangedOrCutIsRefusedOrReadSafely) {
    SKIP_WITHOUT_RUST();
    const std::vector<std::byte> image = MakeImage(SmallSchema(), TwoClips());
    {
        PoseDatabase whole;
        ASSERT_TRUE(PoseDatabase::FromImage(image, whole).IsOk());
        TouchLoaded(whole);
    }
    std::size_t refused = 0U;
    std::size_t accepted = 0U;
    const auto attempt = [&](const std::vector<std::byte>& mutated) {
        PoseDatabase database;
        if (PoseDatabase::FromImage(mutated, database).IsOk()) {
            ++accepted;
            TouchLoaded(database);
        } else {
            ++refused;
            EXPECT_FALSE(database.IsLoaded()) << "a refused image leaves nothing loaded";
        }
    };
    // Every byte, three ways.
    for (std::size_t i = 0U; i < image.size(); ++i) {
        for (const std::uint8_t how : {0x00U, 0xFFU, 0x80U}) {
            std::vector<std::byte> mutated = image;
            mutated[i] = how == 0x80U ? static_cast<std::byte>(static_cast<std::uint8_t>(mutated[i]) ^ 0x80U) : static_cast<std::byte>(how);
            attempt(mutated);
        }
    }
    // Every length, shorter and with a tail.
    for (std::size_t length = 0U; length < image.size(); ++length) {
        attempt(std::vector<std::byte>(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length)));
    }
    std::vector<std::byte> longer = image;
    longer.resize(image.size() + 64U, std::byte{0x5A});
    attempt(longer);
    // Seeded bursts: several bytes at once, anywhere.
    Seeded random(7U);
    for (int round = 0; round < 6000; ++round) {
        std::vector<std::byte> mutated = image;
        const std::size_t changes = 1U + random.Below(8U);
        for (std::size_t c = 0U; c < changes; ++c) {
            mutated[random.Below(mutated.size())] = static_cast<std::byte>(random.Next() & 0xFFU);
        }
        attempt(mutated);
    }
    EXPECT_GT(refused, 1000U) << "most corruptions are caught";
    EXPECT_GT(accepted + refused, 10000U);
}

TEST(PoseDriveFuzzTest, RandomBytesAreNeverADatabase) {
    SKIP_WITHOUT_RUST();
    Seeded random(11U);
    for (int round = 0; round < 2000; ++round) {
        std::vector<std::byte> noise(random.Below(512U));
        for (std::byte& b : noise) {
            b = static_cast<std::byte>(random.Next() & 0xFFU);
        }
        PoseDatabase database;
        EXPECT_FALSE(PoseDatabase::FromImage(noise, database).IsOk());
    }
}

/// A valid recording's JSON, cut and changed in seeded ways: the parser says no or yes, and a yes replays without a crash.
TEST(PoseDriveFuzzTest, ARecordingsJsonChangedAnywhereIsRefusedOrReplaysSafely) {
    auto set = std::make_shared<TakedownSet>();
    set->id = "silent";
    TakedownRow row;
    row.id = "far";
    row.attacker = "actor";
    row.victim = "target";
    row.pair.id = "far";
    row.pair.leader = "actor";
    row.pair.roles = {InteractionRole{"actor", "strike", PlanarPose{{0.0F, 0.0F, 1.0F}, 0.0F}, {}}, InteractionRole{"target", "fall", PlanarPose{}, {}}};
    row.anchor = AnchorSide::Victim;
    row.toleranceGround = 0.2F;
    row.toleranceTurn = 0.3F;
    set->rows = {row};
    auto world = std::make_shared<FakeCharacterWorld>();
    world->poses["ann"] = PlanarPose{{0.0F, 0.0F, 0.0F}, 0.0F};
    world->poses["bo"] = PlanarPose{{0.0F, 0.0F, 6.0F}, 0.0F};
    SessionDependencies deps;
    deps.findSet = [set](const std::string&) -> std::shared_ptr<const TakedownSet> { return set; };
    deps.clipDuration = [](const std::string&, double& seconds) {
        seconds = 1.0;
        return true;
    };
    deps.world = world;
    TakedownSessions sessions(deps);
    const SessionStart start = sessions.Start({"silent", "far", "ann", "bo"});
    ASSERT_NE(start.id, 0U);
    for (int i = 0; i < 200; ++i) {
        world->Advance(0.05);
        sessions.Update(0.05);
    }
    const auto recording = sessions.Recording(start.id);
    ASSERT_NE(recording, nullptr);
    const std::string text = WriteTakedownRecordingJson(*recording);
    Seeded random(23U);
    std::size_t parsed = 0U;
    for (int round = 0; round < 3000; ++round) {
        std::string mutated = text;
        switch (random.Below(3U)) {
            case 0U:
                mutated.resize(random.Below(mutated.size()));
                break;
            case 1U:
                for (std::size_t c = 0U, n = 1U + random.Below(6U); c < n; ++c) {
                    mutated[random.Below(mutated.size())] = static_cast<char>(32U + random.Below(95U));
                }
                break;
            default:
                mutated.erase(random.Below(mutated.size()), 1U + random.Below(12U));
                break;
        }
        TakedownRecording out;
        if (ParseTakedownRecording(mutated, out).ok) {
            ++parsed;
            static_cast<void>(ReplayTakedown(set, out));
            static_cast<void>(ExplainTakedown(out));
        }
    }
    EXPECT_LT(parsed, 3000U) << "most changes are caught";
}

/// The game's commands take JSON from a script: any text at all gets one JSON object back, never a crash.
TEST(PoseDriveFuzzTest, TheCommandsAnswerAnyTextWithOneJsonObject) {
    auto world = std::make_shared<FakeCharacterWorld>();
    SessionDependencies deps;
    deps.findSet = [](const std::string&) -> std::shared_ptr<const TakedownSet> { return nullptr; };
    deps.clipDuration = [](const std::string&, double&) { return false; };
    deps.world = world;
    TakedownCommands commands(std::make_shared<TakedownSessions>(deps), nullptr);
    const std::vector<std::string> seeds = {R"({"set":"s","row":"r","attacker":1,"victim":2,"library":"x"})", R"({"id":3,"reason":"why"})", R"({"id":1})", "{}"};
    const std::vector<std::string> names = {"start", "interrupt", "state", "recording", "explain", "nothing", ""};
    Seeded random(31U);
    for (int round = 0; round < 6000; ++round) {
        std::string arguments = seeds[random.Below(seeds.size())];
        for (std::size_t c = 0U, n = random.Below(5U); c < n && !arguments.empty(); ++c) {
            arguments[random.Below(arguments.size())] = static_cast<char>(random.Below(256U));
        }
        if (random.Below(5U) == 0U) {
            arguments.resize(random.Below(arguments.size() + 1U));
        }
        const std::string answer = commands.Run(names[random.Below(names.size())], arguments);
        const auto parsed = nlohmann::json::parse(answer, nullptr, false);
        ASSERT_TRUE(parsed.is_object()) << answer;
        ASSERT_TRUE(parsed.contains("ok")) << answer;
    }
}

} // namespace
} // namespace AE::PoseDrive
