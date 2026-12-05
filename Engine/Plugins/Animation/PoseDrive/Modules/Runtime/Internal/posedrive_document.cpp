// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_document.h"

#include "posedrive_database_builder.h"

#include <algorithm>
#include <system_error>
#include <utility>

namespace AE::PoseDrive {

namespace {

[[nodiscard]] DocumentResult Fail(const DocumentCode code, std::string message) {
    DocumentResult result;
    result.code = code;
    result.message = std::move(message);
    return result;
}

[[nodiscard]] std::string Utf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

[[nodiscard]] bool IsDefaultRule(const DocumentClip& clip) noexcept {
    return clip.enabled && !clip.looping && clip.tags.empty();
}

[[nodiscard]] Native::Quantization QuantizationOf(const std::string& name) noexcept {
    if (name == "float16") {
        return Native::Quantization::Float16;
    }
    return name == "uint8" ? Native::Quantization::UInt8 : Native::Quantization::Float32;
}

[[nodiscard]] IndexChoice IndexOf(const std::string& name) noexcept {
    if (name == "linear") {
        return IndexChoice::Linear;
    }
    if (name == "kd") {
        return IndexChoice::KdTree;
    }
    return name == "vp" ? IndexChoice::VpTree : IndexChoice::Auto;
}

} // namespace

PoseSchema MakeStarterSchema() {
    PoseSchema schema;
    schema.id = "humanoid-locomotion";
    schema.sampleRate = 30.0F;
    schema.rootJoint = "Hips";
    schema.tags = {"locomotion", "idle", "turn", "start", "stop", "loop"};
    const auto joint = [](const char* id, const ChannelKind kind, const char* name, const float weight) {
        FeatureChannel channel;
        channel.id = id;
        channel.kind = kind;
        channel.joint = name;
        channel.weight = weight;
        return channel;
    };
    const auto trajectory = [](const char* id, const ChannelKind kind, const float weight) {
        FeatureChannel channel;
        channel.id = id;
        channel.kind = kind;
        channel.offsetsSeconds = {0.2F, 0.4F, 0.6F};
        channel.weight = weight;
        return channel;
    };
    FeatureChannel rootVelocity;
    rootVelocity.id = "root-velocity";
    rootVelocity.kind = ChannelKind::RootVelocity;
    rootVelocity.weight = 1.5F;
    schema.channels = {joint("left-foot-position", ChannelKind::JointPosition, "LeftFoot", 1.0F),
                       joint("right-foot-position", ChannelKind::JointPosition, "RightFoot", 1.0F),
                       joint("head-position", ChannelKind::JointPosition, "Head", 0.5F),
                       joint("left-foot-velocity", ChannelKind::JointVelocity, "LeftFoot", 0.75F),
                       joint("right-foot-velocity", ChannelKind::JointVelocity, "RightFoot", 0.75F),
                       rootVelocity,
                       trajectory("future-position", ChannelKind::TrajectoryPosition, 2.0F),
                       trajectory("future-facing", ChannelKind::TrajectoryFacing, 1.0F)};
    return schema;
}

bool CreateStarterPoseDatabase(const std::filesystem::path& path) {
    Asset::PoseDatabaseAsset asset;
    asset.databaseId = Utf8(path.stem());
    if (asset.databaseId.empty()) {
        return false;
    }
    asset.schemaJson = SerializePoseSchema(MakeStarterSchema());
    return Asset::SavePoseDatabaseAsset(asset, path);
}

PoseDatabaseDocument::PoseDatabaseDocument(DocumentResolver resolver) : m_resolver(std::move(resolver)) {}

std::filesystem::path PoseDatabaseDocument::OutputPath() const {
    std::filesystem::path output = m_path;
    output.replace_extension(".pddb");
    return output;
}

std::size_t PoseDatabaseDocument::EnabledClipCount() const noexcept {
    return static_cast<std::size_t>(std::ranges::count_if(m_clips, [](const DocumentClip& c) { return c.enabled; }));
}

DocumentClip* PoseDatabaseDocument::Find(const Asset::AssetGuid clip) {
    const auto found = std::ranges::find_if(m_clips, [&](const DocumentClip& c) { return c.clip == clip; });
    return found == m_clips.end() ? nullptr : &*found;
}

void PoseDatabaseDocument::Revalidate() {
    m_schemaProblem.clear();
    if (const SchemaResult result = ValidatePoseSchema(m_schema); !result.IsValid()) {
        m_schemaProblem = result.field.empty() ? result.message : result.field + ": " + result.message;
    }
}

void PoseDatabaseDocument::StoreRules() {
    m_asset.clipRules.clear();
    for (const DocumentClip& clip : m_clips) {
        if (!IsDefaultRule(clip)) {
            m_asset.clipRules.push_back(Asset::PoseDatabaseClipRule{clip.clip, clip.enabled, clip.looping, clip.tags});
        }
    }
}

PoseDatabaseDocument::Snapshot PoseDatabaseDocument::Capture() const {
    return Snapshot{m_asset, m_schema, m_clips};
}

void PoseDatabaseDocument::Restore(Snapshot snapshot) {
    m_asset = std::move(snapshot.asset);
    m_schema = std::move(snapshot.schema);
    m_clips = std::move(snapshot.clips);
    Revalidate();
}

void PoseDatabaseDocument::Remember() {
    m_undo.push_back(Capture());
    if (m_undo.size() > kMaximumUndo) {
        m_undo.erase(m_undo.begin());
    }
    m_redo.clear();
}

bool PoseDatabaseDocument::Undo() {
    if (m_undo.empty()) {
        return false;
    }
    m_redo.push_back(Capture());
    Restore(std::move(m_undo.back()));
    m_undo.pop_back();
    return true;
}

bool PoseDatabaseDocument::Redo() {
    if (m_redo.empty()) {
        return false;
    }
    m_undo.push_back(Capture());
    Restore(std::move(m_redo.back()));
    m_redo.pop_back();
    return true;
}

namespace {

/// The clips a library lists, each with the rule the asset holds for it.
[[nodiscard]] DocumentResult ReadClips(const Asset::AssetGuid libraryGuid, const std::filesystem::path& libraryPath,
                                       const DocumentResolver& resolver, const Asset::PoseDatabaseAsset& rules,
                                       std::vector<DocumentClip>& out) {
    Asset::AnimationLibraryAsset library;
    if (libraryPath.empty() || !Asset::LoadAnimationLibraryAsset(libraryPath, library)) {
        return Fail(DocumentCode::LibraryUnreadable, "The animation library " + std::to_string(libraryGuid.value) + " could not be read.");
    }
    out.clear();
    out.reserve(library.entries.size());
    for (const Asset::AnimationLibraryEntry& entry : library.entries) {
        DocumentClip clip;
        clip.clip = entry.clip;
        clip.name = entry.name;
        if (const auto rule = std::ranges::find_if(rules.clipRules, [&](const Asset::PoseDatabaseClipRule& r) { return r.clip == entry.clip; });
            rule != rules.clipRules.end()) {
            clip.enabled = rule->enabled;
            clip.looping = rule->looping;
            clip.tags = rule->tags;
        }
        std::error_code error;
        const std::filesystem::path file = resolver ? resolver(entry.clip) : std::filesystem::path{};
        clip.missing = file.empty() || !std::filesystem::is_regular_file(file, error);
        out.push_back(std::move(clip));
    }
    return {};
}

} // namespace

DocumentResult PoseDatabaseDocument::Open(const std::filesystem::path& path) {
    Asset::PoseDatabaseAsset asset;
    if (!Asset::LoadPoseDatabaseAsset(path, asset)) {
        return Fail(DocumentCode::CannotRead, Utf8(path.filename()) + " is not a readable Pose Database.");
    }
    PoseSchema schema;
    std::string problem;
    if (asset.schemaJson.empty()) {
        schema = MakeStarterSchema();
    } else if (const SchemaResult parsed = ParsePoseSchema(asset.schemaJson, schema); !parsed.IsValid()) {
        schema = PoseSchema{};
        problem = parsed.field.empty() ? parsed.message : parsed.field + ": " + parsed.message;
    }
    std::vector<DocumentClip> clips;
    DocumentResult libraryResult;
    if (asset.animationLibrary != Asset::kInvalidAssetGuid) {
        const std::filesystem::path libraryPath = m_resolver ? m_resolver(asset.animationLibrary) : std::filesystem::path{};
        libraryResult = ReadClips(asset.animationLibrary, libraryPath, m_resolver, asset, clips);
    }
    m_open = true;
    m_path = path;
    m_asset = asset;
    m_saved = asset;
    m_schema = std::move(schema);
    m_clips = std::move(clips);
    m_undo.clear();
    m_redo.clear();
    if (problem.empty()) {
        Revalidate();
    } else {
        m_schemaProblem = std::move(problem);
    }
    return libraryResult;   // an unreadable library is reported, the document is open all the same
}

DocumentResult PoseDatabaseDocument::Save() {
    if (!m_open) {
        return Fail(DocumentCode::CannotWrite, "There is no Pose Database open.");
    }
    if (!m_schemaProblem.empty()) {
        return Fail(DocumentCode::InvalidSchema, "The schema is not valid, so it is not saved: " + m_schemaProblem);
    }
    if (!Asset::SavePoseDatabaseAsset(m_asset, m_path)) {
        return Fail(DocumentCode::CannotWrite, "Could not write " + Utf8(m_path.filename()) + ".");
    }
    m_saved = m_asset;
    return {};
}

DocumentResult PoseDatabaseDocument::SetAnimationLibrary(const Asset::AssetGuid guid, const std::filesystem::path& libraryPath) {
    std::vector<DocumentClip> clips;
    if (DocumentResult read = ReadClips(guid, libraryPath, m_resolver, m_asset, clips); !read.IsOk()) {
        return read;
    }
    Remember();
    m_asset.animationLibrary = guid;
    m_clips = std::move(clips);
    StoreRules();
    return {};
}

void PoseDatabaseDocument::ClearAnimationLibrary() {
    if (m_asset.animationLibrary == Asset::kInvalidAssetGuid && m_clips.empty()) {
        return;
    }
    Remember();
    m_asset.animationLibrary = Asset::kInvalidAssetGuid;
    m_clips.clear();
    m_asset.clipRules.clear();
}

bool PoseDatabaseDocument::SetClipEnabled(const Asset::AssetGuid clip, const bool enabled) {
    DocumentClip* const found = Find(clip);
    if (found == nullptr || found->enabled == enabled) {
        return found != nullptr;
    }
    Remember();
    found->enabled = enabled;
    StoreRules();
    return true;
}

bool PoseDatabaseDocument::SetClipLooping(const Asset::AssetGuid clip, const bool looping) {
    DocumentClip* const found = Find(clip);
    if (found == nullptr || found->looping == looping) {
        return found != nullptr;
    }
    Remember();
    found->looping = looping;
    StoreRules();
    return true;
}

bool PoseDatabaseDocument::SetClipTags(const Asset::AssetGuid clip, std::vector<std::string> tags) {
    DocumentClip* const found = Find(clip);
    if (found == nullptr) {
        return false;
    }
    std::ranges::sort(tags);
    tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
    for (const std::string& tag : tags) {
        if (std::ranges::find(m_schema.tags, tag) == m_schema.tags.end()) {
            return false;
        }
    }
    if (found->tags == tags) {
        return true;
    }
    Remember();
    found->tags = std::move(tags);
    StoreRules();
    return true;
}

bool PoseDatabaseDocument::SetAllClipsEnabled(const bool enabled) {
    if (m_clips.empty() || std::ranges::all_of(m_clips, [&](const DocumentClip& c) { return c.enabled == enabled; })) {
        return !m_clips.empty();
    }
    Remember();
    for (DocumentClip& clip : m_clips) {
        clip.enabled = enabled;
    }
    StoreRules();
    return true;
}

bool PoseDatabaseDocument::SetQuantization(const std::string& quantization) {
    Asset::PoseDatabaseAsset candidate = m_asset;
    candidate.quantization = quantization;
    if (!Asset::IsPoseDatabaseAssetValid(candidate)) {
        return false;
    }
    if (quantization != m_asset.quantization) {
        Remember();
        m_asset.quantization = quantization;
    }
    return true;
}

bool PoseDatabaseDocument::SetIndex(const std::string& index) {
    Asset::PoseDatabaseAsset candidate = m_asset;
    candidate.index = index;
    if (!Asset::IsPoseDatabaseAssetValid(candidate)) {
        return false;
    }
    if (index != m_asset.index) {
        Remember();
        m_asset.index = index;
    }
    return true;
}

void PoseDatabaseDocument::EditSchema(const std::function<void(PoseSchema&)>& edit) {
    PoseSchema candidate = m_schema;
    edit(candidate);
    if (candidate == m_schema) {
        return;
    }
    Remember();
    m_schema = std::move(candidate);
    m_asset.schemaJson = SerializePoseSchema(m_schema);
    // A tag the schema no longer has cannot stay on a clip.
    for (DocumentClip& clip : m_clips) {
        std::erase_if(clip.tags, [&](const std::string& tag) { return std::ranges::find(m_schema.tags, tag) == m_schema.tags.end(); });
    }
    StoreRules();
    Revalidate();
}

DocumentResult PoseDatabaseDocument::PrepareBuild(DocumentBuildPlan& outPlan) const {
    if (m_asset.animationLibrary == Asset::kInvalidAssetGuid) {
        return Fail(DocumentCode::NoLibrary, "Choose an animation library to build from.");
    }
    if (!m_schemaProblem.empty()) {
        return Fail(DocumentCode::InvalidSchema, "The schema is not valid: " + m_schemaProblem);
    }
    DocumentBuildPlan plan;
    plan.schema = m_schema;
    plan.options.quantization = QuantizationOf(m_asset.quantization);
    plan.options.index = IndexOf(m_asset.index);
    for (const DocumentClip& clip : m_clips) {
        if (!clip.enabled) {
            continue;
        }
        const std::filesystem::path file = m_resolver ? m_resolver(clip.clip) : std::filesystem::path{};
        auto asset = std::make_shared<Asset::AnimationClipAsset>();
        if (file.empty() || !Asset::LoadAnimationClipAsset(file, *asset)) {
            return Fail(DocumentCode::ClipUnreadable, "The clip \"" + clip.name + "\" could not be read.");
        }
        std::uint32_t mask = 0U;
        for (const std::string& tag : clip.tags) {
            const auto at = std::ranges::find(m_schema.tags, tag);
            if (at == m_schema.tags.end()) {
                return Fail(DocumentCode::UnknownTag, "The clip \"" + clip.name + "\" has the tag \"" + tag + "\", which the schema does not.");
            }
            mask |= 1U << static_cast<std::uint32_t>(at - m_schema.tags.begin());
        }
        plan.clips.push_back(AsyncClip{std::move(asset), clip.looping, mask, {}});
    }
    if (plan.clips.empty()) {
        return Fail(DocumentCode::NoClips, "No clip is switched on.");
    }
    outPlan = std::move(plan);
    return {};
}

DocumentResult PoseDatabaseDocument::WriteBuilt(const PoseDatabase& database) const {
    const std::filesystem::path output = OutputPath();
    std::filesystem::path temporary = output;
    temporary += ".tmp";
    if (const DatabaseResult saved = database.Save(temporary); !saved.IsOk()) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return Fail(DocumentCode::CannotWrite, saved.message);
    }
    std::error_code error;
    std::filesystem::rename(temporary, output, error);
    if (error) {
        std::filesystem::remove(temporary, error);
        return Fail(DocumentCode::CannotWrite, "Could not write " + Utf8(output.filename()) + ".");
    }
    return {};
}

} // namespace AE::PoseDrive
