// Copyright (c) 2026 Westward Studio. All Rights Reserved.

// The real-clip benchmark: reads every FBX under a folder with the engine's own animation reader, builds one pose
// database from all of them and reports the build and the search. Off unless POSEDRIVE_CLIP_DIR names the folder, so
// the normal test run never reads it. POSEDRIVE_BENCHMARK_OUT names a file the report is also written to.

#include "animation_clip_asset.h"
#include "fbx_mesh_converter.h"
#include "posedrive_api.h"
#include "posedrive_asset_clip_support.h"
#include "posedrive_database_builder.h"
#include "posedrive_search.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

using Clock = std::chrono::steady_clock;

std::vector<std::byte> ReadAll(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    std::vector<std::byte> bytes(static_cast<std::size_t>(file.tellg()));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return bytes;
}

double Seconds(const Clock::time_point since) {
    return std::chrono::duration<double>(Clock::now() - since).count();
}

struct Loaded final {
    std::string name;
    std::shared_ptr<const PoseClip> clip;
    bool looping = false;
};

/// The axis of the root joint that points where the character faces: the world direction from its feet (left foot minus
/// right foot, crossed with up) taken into the joint's own frame, snapped to the nearest axis.
Math::Vector3 FacingAxis(const PoseClip& clip, const std::string& rootJoint) {
    const std::vector<ClipBone>& bones = clip.Bones();
    std::vector<LocalTransform> local;
    if (!clip.SampleLocal(0.0, true, local)) {
        return {0.0F, 0.0F, 1.0F};
    }
    std::vector<Math::Quaternion> world(bones.size());
    for (std::size_t i = 0U; i < bones.size(); ++i) {
        world[i] = bones[i].parent < 0 ? local[i].rotation : Math::Multiply(world[static_cast<std::size_t>(bones[i].parent)], local[i].rotation);
    }
    const std::vector<Api::PosedJoint> pose = Api::SamplePose(clip, 0.0, true);
    std::size_t root = 0U;
    Math::Vector3 left{};
    Math::Vector3 right{};
    for (std::size_t i = 0U; i < bones.size(); ++i) {
        if (bones[i].name == rootJoint) {
            root = i;
        }
        if (bones[i].name == "foot_l") {
            left = {pose[i].x, pose[i].y, pose[i].z};
        }
        if (bones[i].name == "foot_r") {
            right = {pose[i].x, pose[i].y, pose[i].z};
        }
    }
    const Math::Vector3 lateral{left.x - right.x, 0.0F, left.z - right.z};
    // forward = lateral x up (+Y), in a right-handed space.
    const Math::Vector3 forward{-lateral.z, 0.0F, lateral.x};
    const Math::Quaternion q = world[root];
    const Math::Quaternion inverse{-q.x, -q.y, -q.z, q.w};
    const Math::Vector3 inJoint = Math::RotateVector(inverse, forward);
    const float ax = std::abs(inJoint.x);
    const float ay = std::abs(inJoint.y);
    const float az = std::abs(inJoint.z);
    if (ax >= ay && ax >= az) {
        return {inJoint.x > 0.0F ? 1.0F : -1.0F, 0.0F, 0.0F};
    }
    return ay >= az ? Math::Vector3{0.0F, inJoint.y > 0.0F ? 1.0F : -1.0F, 0.0F} : Math::Vector3{0.0F, 0.0F, inJoint.z > 0.0F ? 1.0F : -1.0F};
}

PoseSchema MannequinSchema(const Math::Vector3& forward) {
    PoseSchema schema = Api::MakeStarterSchema();
    schema.rootJoint = "pelvis";
    schema.forwardAxis = forward;
    for (FeatureChannel& channel : schema.channels) {
        if (channel.joint == "LeftFoot") {
            channel.joint = "foot_l";
        } else if (channel.joint == "RightFoot") {
            channel.joint = "foot_r";
        } else if (channel.joint == "Head") {
            channel.joint = "head";
        } else if (channel.joint == "Hips") {
            channel.joint = "pelvis";
        }
    }
    return schema;
}

struct Percentiles final {
    double p50 = 0.0;
    double p95 = 0.0;
    double p99 = 0.0;
};

Percentiles Summarize(std::vector<double> micros) {
    std::ranges::sort(micros);
    const auto at = [&](const double f) { return micros[std::min(micros.size() - 1U, static_cast<std::size_t>(f * static_cast<double>(micros.size())))]; };
    return {at(0.50), at(0.95), at(0.99)};
}

const char* IndexName(const Native::IndexKind kind) {
    return kind == Native::IndexKind::KdTree ? "kd-tree" : kind == Native::IndexKind::VpTree ? "vp-tree" : "none (linear)";
}

TEST(PoseDriveRealClips, ReadsBuildsAndSearchesTheFolder) {
    const char* directory = std::getenv("POSEDRIVE_CLIP_DIR");
    if (directory == nullptr) {
        GTEST_SKIP() << "set POSEDRIVE_CLIP_DIR to a folder of FBX clips";
    }
    if (!Native::IsAvailable()) {
        GTEST_SKIP() << "the Rust core is not in this build";
    }
    std::ostringstream report;
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(directory)) {
        std::string extension = entry.path().extension().string();
        std::ranges::transform(extension, extension.begin(), [](const unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (entry.is_regular_file() && extension == ".fbx") {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    ASSERT_FALSE(files.empty());

    // ---- read
    std::vector<Loaded> clips;
    std::size_t failed = 0U;
    std::size_t skipped = 0U;
    std::size_t samples = 0U;
    double totalSeconds = 0.0;
    std::string skeleton;
    auto start = Clock::now();
    for (const std::filesystem::path& file : files) {
        const std::vector<std::byte> bytes = ReadAll(file);
        auto read = Asset::ReadFbxAnimations(bytes, Asset::kMaximumAnimationAssetBones);
        if (read.empty()) {
            ++failed;
            continue;
        }
        auto asset = std::make_shared<Asset::AnimationClipAsset>(std::move(read.front()));
        asset->clipId = file.stem().string();
        asset->conformed = true;
        // A one-frame clip is a pose, not a movement: it has nothing to search through.
        if (asset->durationSeconds < 0.2) {
            ++skipped;
            continue;
        }
        std::string names;
        for (const auto& bone : asset->rest) {
            names += bone.bone + ",";
        }
        if (skeleton.empty()) {
            skeleton = names;
        } else if (names != skeleton) {
            ++skipped;
            continue;
        }
        totalSeconds += asset->durationSeconds;
        Loaded loaded;
        loaded.name = asset->clipId;
        loaded.looping = loaded.name.find("Loop") != std::string::npos;
        loaded.clip = MakeAssetClip(std::move(asset));
        clips.push_back(std::move(loaded));
    }
    const double readSeconds = Seconds(start);
    report << "Real clips (" << files.size() << " FBX files): " << clips.size() << " clips used, " << failed << " unreadable, " << skipped
           << " skipped (one-frame poses or another skeleton).\n";
    report << "Read: " << readSeconds << " s (" << (readSeconds * 1000.0 / static_cast<double>(files.size())) << " ms per file); " << totalSeconds
           << " s of animation.\n";
    ASSERT_FALSE(clips.empty());

    // ---- schema and build
    const Math::Vector3 forward = FacingAxis(*clips.front().clip, "pelvis");
    report << "Skeleton: " << clips.front().clip->Bones().size() << " bones; facing axis of the pelvis: (" << forward.x << ", " << forward.y << ", "
           << forward.z << ").\n";
    const PoseSchema schema = MannequinSchema(forward);
    std::vector<BuildClip> build;
    for (const Loaded& loaded : clips) {
        BuildClip clip;
        clip.clip = loaded.clip.get();
        clip.looping = loaded.looping;
        build.push_back(clip);
    }
    struct Variant final {
        const char* name;
        Native::Quantization quantization;
    };
    std::map<std::string, PoseDatabase> databases;
    for (const Variant variant : {Variant{"float32", Native::Quantization::Float32}, Variant{"float16", Native::Quantization::Float16},
                                  Variant{"uint8", Native::Quantization::UInt8}}) {
        BuildOptions options;
        options.quantization = variant.quantization;
        options.requireConformed = false;
        options.maxSamples = 8'000'000U;
        options.index = IndexChoice::Auto;
        PoseDatabase database;
        start = Clock::now();
        const BuildResult result = BuildPoseDatabase(schema, build, options, database);
        const double seconds = Seconds(start);
        ASSERT_TRUE(result.IsOk()) << variant.name << ": " << result.message;
        report << "\nBuild " << variant.name << ": " << seconds << " s, " << result.samples << " poses (" << result.droppedSamples
               << " left out at clip ends), " << database.Dimensions() << " dimensions, " << database.Image().size() / 1024U / 1024U
               << " MiB, index chosen: " << IndexName(result.index) << ".\n";
        for (const BackendTiming& timing : result.timings) {
            report << "  backend " << (timing.backend == Native::SearchBackend::Linear ? "linear" : timing.backend == Native::SearchBackend::KdTree ? "kd-tree" : "vp-tree")
                   << ": median " << timing.medianMicroseconds << " us, " << timing.meanRowsEvaluated << " rows evaluated per search, index build "
                   << timing.buildSeconds << " s, " << (timing.exact ? "exact" : "NOT exact") << ".\n";
        }
        databases.emplace(variant.name, std::move(database));
    }

    // ---- search: queries are the database's own rows (a character that is playing one of the clips)
    for (auto& [name, database] : databases) {
        std::mt19937 random(42);
        std::vector<double> micros;
        std::vector<float> features(database.Dimensions());
        std::vector<SearchHit> hits(8U);
        std::uint32_t wrongBest = 0U;
        for (int i = 0; i < 2000; ++i) {
            const std::uint32_t row = random() % database.SampleCount();
            ASSERT_TRUE(database.ReadRow(row, features));
            SearchQuery query;
            query.features = features;
            query.k = 8U;
            query.normalized = true;
            const auto t = Clock::now();
            const SearchOutcome outcome = SearchPoseDatabase(database, query, hits);
            micros.push_back(std::chrono::duration<double, std::micro>(Clock::now() - t).count());
            ASSERT_TRUE(outcome.IsOk()) << outcome.message;
            if (outcome.found == 0U || hits[0].distance > 1.0e-3F) {
                ++wrongBest; // a row's nearest neighbour is itself (distance ~0); only quantization can move it
            }
        }
        const Percentiles p = Summarize(micros);
        report << "Search " << name << " (k = 8, 2000 queries from the database's own poses): p50 " << p.p50 << " us, p95 " << p.p95 << " us, p99 "
               << p.p99 << " us; " << wrongBest << " queries whose best hit was not the pose itself.\n";
    }
    std::cout << report.str();
    if (const char* out = std::getenv("POSEDRIVE_BENCHMARK_OUT")) {
        std::ofstream(out) << report.str();
    }
}

} // namespace
} // namespace AE::PoseDrive
