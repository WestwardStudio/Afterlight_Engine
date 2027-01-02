// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#include "model_import_batch.h"
#include "native_source_import.h"
#include "animation_clip_compression.h"
#include "fbx_mesh_converter.h"
#include "import_helpers.h"
#include <cctype>
#include <unordered_set>

#include "ae_file_envelope.h"
#include "asset_database.h"
#include "logging_macros.h"
#include "material_asset.h"
#include "mesh_asset.h"
#include "model_animations.h"
#include "texture_asset.h"

#include <algorithm>
#include <map>
#include <iterator>
#include <system_error>

namespace AE::Asset::Detail {
namespace {
namespace fs = std::filesystem;

// Reserve identities privately. A failed converter must not leave entries in the live catalog.
class Pending final : public IAssetDatabase {
public:
    Pending(AssetDatabase& live, fs::path stage, fs::path destination)
        : live_(live), stage_(std::move(stage)), destination_(std::move(destination)) {}

    bool Load(const fs::path&) override { return false; }
    bool Save() override { return false; }
    bool Save(const fs::path&) override { return false; }
    AssetGuid Register(const fs::path& path) override {
        if (path.parent_path() != stage_ || path.filename().empty() ||
            path.filename() == "." || path.filename() == "..") return kInvalidAssetGuid;
        if (const auto it = ids_.find(path); it != ids_.end()) return it->second;
        const auto final = Final(path);
        const auto existing = live_.FindRegisteredGuid(final);
        const auto guid = existing == kInvalidAssetGuid ? GenerateAssetGuid() : existing;
        ids_.emplace(path, guid);
        records.push_back({guid, final});
        return guid;
    }
    fs::path Resolve(AssetGuid guid) const override {
        for (const auto& [path, id] : ids_) if (guid == id) return path;
        return live_.Resolve(guid);
    }
    bool HasGuid(AssetGuid guid) const override { return !Resolve(guid).empty(); }
    std::vector<AssetRecord> GetRegisteredAssets() const override {
        return live_.GetRegisteredAssets();
    }
    fs::path Final(const fs::path& path) const { return destination_ / path.filename(); }
    bool Registered(const fs::path& path) const { return ids_.contains(path); }

    std::vector<AssetRecord> records;
private:
    AssetDatabase& live_;
    fs::path stage_, destination_;
    std::map<fs::path, AssetGuid> ids_;
};

struct File final {
    fs::path staged, final, backup;
    bool replace = false;
    bool saved = false;
    bool published = false;
};

// Nothing in this directory existed before create_directory succeeded. Retain backups if
// the filesystem itself fails while restoring them. Never remove an author's source file.
struct Batch final {
    fs::path stage;
    std::vector<File> files;
    bool cleanup = false;
    ~Batch() {
        std::error_code ec;
        if (cleanup) fs::remove_all(stage, ec);
    }

    bool Publish() {
        std::error_code ec;
        for (auto& file : files) {
            if (!file.replace && fs::exists(file.final, ec)) {
                ec = std::make_error_code(std::errc::file_exists);
                break;
            }
            if (ec) break;
            if (file.replace) {
                fs::rename(file.final, file.backup, ec);
                if (ec) break;
                file.saved = true;
            }
            fs::rename(file.staged, file.final, ec);
            if (ec) break;
            file.published = true;
        }
        if (!ec) return true;
        for (auto it = files.rbegin(); it != files.rend(); ++it) {
            if (it->published) {
                fs::rename(it->final, it->staged, ec);
                if (ec) cleanup = false;
            }
            if (it->saved) {
                fs::rename(it->backup, it->final, ec);
                if (ec) cleanup = false;
            }
        }
        if (!cleanup) AE_ERROR("Model import: recovery files retained in {}", stage.string());
        return false;
    }
};

bool ValidateFile(const fs::path& path, AssetKind kind, Pending& db) {
    if (kind == AssetKind::Texture) {
        TextureAsset texture;
        return LoadTextureAsset(path, texture);
    }
    if (kind == AssetKind::Material) {
        MaterialAsset material;
        if (!LoadMaterialAsset(path, material)) return false;
        for (auto id : {material.albedoTexture, material.normalTexture, material.aoTexture,
                        material.metallicRoughnessTexture, material.emissiveTexture,
                        material.metallicTexture, material.roughnessTexture, material.heightTexture}) {
            if (id == kInvalidAssetGuid) continue;
            auto header = ReadAeFileHeader(db.Resolve(id));
            if (!header || header->assetType != AssetKind::Texture) return false;
        }
        return true;
    }
    if (kind != AssetKind::Mesh) return false;
    MeshAsset mesh;
    if (!LoadMeshAsset(path, mesh)) return false;
    for (const auto id : mesh.materialGuids) {
        auto header = ReadAeFileHeader(db.Resolve(id));
        if (!header || header->assetType != AssetKind::Material) return false;
    }
    for (const auto& take : ListModelAnimations(path)) {
        AnimationClipAsset clip;
        if (!LoadModelAnimation(path, take.name, clip) || clip.clipId != take.name ||
            db.Register(MakeEmbeddedClipPath(path, take.name)) == kInvalidAssetGuid) return false;
    }
    return true;
}
} // namespace

std::filesystem::path ModelPublicationPath(const fs::path& path, const IAssetDatabase& database) {
    const auto* pending = dynamic_cast<const Pending*>(&database);
    return pending ? pending->Final(path) : path;
}

bool ImportModelBatch(const fs::path& source, const fs::path& destination, IAssetDatabase& database,
                      const AssetImportSettings& settings, const IAssetImporter::DatabaseAwareImportFunc& convert) {
    auto* live = dynamic_cast<AssetDatabase*>(&database);
    if (!live) return convert(source, destination, database, settings); // external registries own their transaction
    const auto dir = destination.parent_path();
    if (!dir.empty()) fs::create_directories(dir);
    Batch batch;
    batch.stage = dir / (".ae-import-" + std::to_string(GenerateAssetGuid().value));
    if (!fs::create_directory(batch.stage)) return false;
    batch.cleanup = true;
    Pending pending(*live, batch.stage, dir);
    const auto model = batch.stage / destination.filename();
    if (!convert(source, model, pending, settings) || !fs::is_regular_file(model) ||
        pending.Register(model) == kInvalidAssetGuid) return false;

    for (const auto& entry : fs::directory_iterator(batch.stage)) {
        const auto& path = entry.path();
        if (!fs::is_regular_file(entry.symlink_status())) return false;
        const auto final = pending.Final(path);
        const auto current = fs::symlink_status(final);
        const bool replace = fs::exists(current);
        const auto* modelSettings = dynamic_cast<const ModelImportSettings*>(&settings);
        if (replace && (!fs::is_regular_file(current) || (modelSettings && modelSettings->requireNewOutputs))) return false;
        if (path.extension() == ".aehierarchy") {
            if (replace && live->FindRegisteredGuid(destination) == kInvalidAssetGuid) return false;
        } else {
            if (!pending.Registered(path)) return false;
            const auto header = ReadAeFileHeader(path);
            if (!header || !ValidateFile(path, header->assetType, pending)) return false;
            if (replace) {
                const auto previous = ReadAeFileHeader(final);
                if (!previous || previous->assetType != header->assetType ||
                    live->FindRegisteredGuid(final) == kInvalidAssetGuid) return false;
                if (header->assetType == AssetKind::Mesh) {
                    const auto takes = ListModelAnimations(path);
                    for (const auto& old : ListModelAnimations(final)) {
                        if (std::ranges::find(takes, old.name, &ModelAnimationEntry::name) == takes.end())
                            return false; // no orphaned model#take references
                    }
                }
            }
        }
        batch.files.push_back({path, final, batch.stage / "previous" / path.filename(), replace});
    }
    for (const auto& record : pending.records) {
        const auto* modelSettings = dynamic_cast<const ModelImportSettings*>(&settings);
        if (modelSettings && modelSettings->requireNewOutputs && live->FindRegisteredGuid(record.path) != kInvalidAssetGuid) return false;
        const auto local = pending.Resolve(record.guid);
        fs::path owner;
        std::string name;
        if (SplitEmbeddedClipPath(local, owner, name)) {
            if (!InspectModelAnimationSummary(owner, name).valid) return false;
        } else if (!fs::is_regular_file(local)) return false;
    }
    if (!fs::create_directory(batch.stage / "previous")) return false;
    // Publish dependencies before their owner. No registry reader sees partially inserted GUIDs.
    std::stable_partition(batch.files.begin(), batch.files.end(), [&](const File& f) { return f.staged != model; });
    return live->CommitImport(pending.records, [&] { return batch.Publish(); });
}
} // namespace AE::Asset::Detail

namespace AE::Asset {
namespace {
namespace fs = std::filesystem;

bool Within(const fs::path& child, const fs::path& parent) {
    const auto relative = child.lexically_relative(parent);
    return !relative.empty() && !relative.has_root_path() && *relative.begin() != "..";
}

bool IsNewPath(const fs::path& path, const AssetDatabase& database) {
    std::error_code error;
    const auto status = fs::symlink_status(path, error);
    return (error == std::errc::no_such_file_or_directory || (!error && !fs::exists(status))) &&
           database.FindRegisteredGuid(path) == kInvalidAssetGuid;
}

// Compare the complete editable channel model, not just key counts or a valid header.
bool EquivalentClip(const AnimationClipAsset& lhs, const AnimationClipAsset& rhs) {
    return lhs.clipId == rhs.clipId && lhs.durationSeconds == rhs.durationSeconds &&
           lhs.samples == rhs.samples && lhs.bones == rhs.bones && lhs.objects == rhs.objects &&
           lhs.events == rhs.events && lhs.rest == rhs.rest && lhs.morphWeights == rhs.morphWeights &&
           lhs.conformed == rhs.conformed;
}

bool WriteValidatedCookedClip(const fs::path& path, const AnimationClipAsset& clip) {
    std::vector<std::byte> bytes;
    AnimationClipAsset check;
    return SerializeCookedAnimationClipPayload(clip, bytes) &&
           WriteAeFile(path, AssetKind::Animation, bytes) && LoadAnimationClipAsset(path, check) &&
           EquivalentClip(clip, check);
}

std::string LooseClipId(const fs::path& destination, const AnimationClipAsset& source,
                        std::size_t takeCount, std::unordered_set<std::string>& names) {
    const auto stem = destination.stem().string();
    auto suffix = source.clipId.substr(source.clipId.find_last_of('|') + 1);
    for (char& ch : suffix) {
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == ' ')) ch = '_';
    }
    std::string id = takeCount == 1 ? stem : stem + "_" + suffix;
    const std::string base = id;
    for (unsigned n = 2; !names.insert(id).second; ++n) id = base + "_" + std::to_string(n);
    return id;
}

bool PublishLooseClips(const fs::path& destination, const std::vector<AnimationClipAsset>& clips,
                       AssetDatabase& database, std::vector<fs::path>& paths) {
    Detail::Batch batch;
    batch.stage = destination.parent_path() / (".ae-import-" + std::to_string(GenerateAssetGuid().value));
    if (!fs::create_directory(batch.stage)) return false;
    batch.cleanup = true;
    Detail::Pending pending(database, batch.stage, destination.parent_path());
    std::unordered_set<std::string> names;
    std::vector<fs::path> completed;
    for (const auto& source : clips) {
        const auto id = LooseClipId(destination, source, clips.size(), names);
        const auto final = destination.parent_path() / (id + ".acast");
        if (!IsNewPath(final, database)) return false;
        const auto local = batch.stage / final.filename();
        auto clip = source;
        clip.clipId = id;
        if (!WriteValidatedCookedClip(local, clip) || pending.Register(local) == kInvalidAssetGuid) return false;
        batch.files.push_back({local, final, {}, false});
        completed.push_back(final);
    }
    if (completed.empty() || !database.CommitImport(pending.records, [&] { return batch.Publish(); })) return false;
    paths = std::move(completed);
    return true;
}
// A registry with two legacy GUIDs for the same path cannot relocate both to the
// same destination. Refuse that ambiguous case rather than breaking one reference.
bool UniqueRawGuid(const fs::path& source, const AssetDatabase& database, AssetGuid& guid) {
    guid = database.FindRegisteredGuid(source);
    if (guid == kInvalidAssetGuid) return true;
    std::size_t count = 0;
    for (const auto& record : database.GetRegisteredAssets()) {
        if (record.path.lexically_normal() == source && ++count > 1) return false;
    }
    return count == 1;
}

// Preserve the raw source's identity if it was registered. Both directions reject any
// destination conflict; if the registry cannot be published, restore the previous path.
bool MoveSourceWithIdentity(const fs::path& source, const fs::path& destination, AssetDatabase& database) {
    AssetGuid guid;
    if (!UniqueRawGuid(source, database, guid) || !IsNewPath(destination, database)) return false;
    // A sibling archive is on the same volume. An exclusive hard link never replaces
    // an existing destination, uses no extra storage, and retains the original until
    // the registry is durable. Refuse filesystems without that guarantee.
    std::error_code error;
    fs::create_hard_link(source, destination, error);
    if (error) return false;
    const bool persisted = guid == kInvalidAssetGuid ||
                           (database.Relocate(guid, destination) && database.Save());
    if (persisted && fs::equivalent(source, destination, error) && !error && fs::remove(source, error) && !error) return true;
    // On failure keep the original if still present. Only remove the backup link after
    // its identical original is confirmed and any changed registry has been restored.
    error.clear();
    if (fs::equivalent(source, destination, error) && !error) {
        const bool restored = guid == kInvalidAssetGuid || (database.Relocate(guid, source) && database.Save());
        if (restored) {
            error.clear();
            fs::remove(destination, error);
            return false;
        }
    }
    AE_ERROR("Animation source recovery: file retained at {}", destination.string());
    return false;
}

bool IsFbxPath(const fs::path& path) {
    auto ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return ext == ".fbx";
}

} // namespace

bool SaveImportedLooseAnimation(const AnimationClipAsset& clip, const fs::path& destination) {
    try {
        const auto parent = fs::canonical(destination.parent_path());
        const auto final = parent / destination.filename();
        const auto status = fs::symlink_status(final);
        const bool replace = fs::exists(status);
        if (replace) {
            if (!fs::is_regular_file(status)) return false;
            const auto header = ReadAeFileHeader(final);
            if (!header || header->assetType != AssetKind::Animation) return false;
        } else if (destination.extension() != ".acast" && destination.extension() != ".aeanim") return false;
        Detail::Batch batch;
        batch.stage = parent / (".ae-import-" + std::to_string(GenerateAssetGuid().value));
        if (!fs::create_directory(batch.stage)) return false;
        batch.cleanup = true;
        const auto local = batch.stage / destination.filename();
        if (!WriteValidatedCookedClip(local, clip) || !fs::create_directory(batch.stage / "previous")) return false;
        batch.files.push_back({local, final, batch.stage / "previous" / destination.filename(), replace});
        return batch.Publish();
    } catch (const std::exception&) {
        return false;
    }
}

NativeSourceImportResult ImportFreshNativeSource(const fs::path& source, const fs::path& prospectiveSourceCopy,
    const fs::path& contentRoot, IAssetImporter& importer, AssetDatabase& database,
    const std::uint32_t maxTextureResolution, const bool requireModel) {
    NativeSourceImportResult result;
    std::string ext = source.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (ext != ".fbx" && ext != ".glb" && ext != ".gltf") return result;
    // Supported formats cannot fall back to raw copying after a rejected native import.
    result.state = NativeSourceImportState::Failed;
    try {
        const auto root = fs::canonical(contentRoot);
        const auto original = fs::canonical(source);
        const auto parent = fs::weakly_canonical(prospectiveSourceCopy.parent_path());
        if (!Within(parent, root) || Within(original, root) || fs::is_symlink(fs::symlink_status(source))) return result;
        const auto copy = parent / prospectiveSourceCopy.filename();
        // A prior source copy means an existing authoring workflow and possibly existing derived IDs.
        if (!IsNewPath(copy, database)) return result;
        fs::create_directories(parent);
        if (ext == ".fbx") {
            std::vector<std::byte> bytes;
            if (!Detail::ReadBoundedSourceBytes(source, "NativeSourceImport", kMaximumFbxMeshSourceBytes, bytes)) return result;
            const auto summary = DescribeFbxSource(bytes);
            if (!summary || summary->boneCount > kMaximumAnimationAssetBones) return result;
            if (summary->IsAnimationOnly()) {
                if (requireModel) return result;
                const auto clips = ReadFbxAnimations(bytes, kMaximumAnimationAssetBones);
                // Unlike legacy exporter convenience filtering, never discard any source take.
                if (clips.size() != summary->animationCount || !PublishLooseClips(copy, clips, database, result.nativeFiles)) return result;
                result.state = NativeSourceImportState::Succeeded;
                return result;
            }
        } else {
            bool animationOnly = false;
            std::vector<AnimationClipAsset> clips;
            if (!Detail::ReadGltfLooseAnimations(source, animationOnly, clips)) return result;
            if (animationOnly) {
                if (requireModel) return result;
                if (!PublishLooseClips(copy, clips, database, result.nativeFiles)) return result;
                result.state = NativeSourceImportState::Succeeded;
                return result;
            }
        }
        auto model = copy;
        model.replace_extension(".amodel");
        if (!IsNewPath(model, database)) return result;
        ModelImportSettings settings;
        settings.maxEmbeddedTextureResolution = maxTextureResolution;
        settings.requireCompleteDependencies = true;
        settings.requireNewOutputs = true;
        if (importer.Import(source, model, database, settings) == kInvalidAssetGuid) return result;
        result.nativeFiles.push_back(model);
        result.state = NativeSourceImportState::Succeeded;
    } catch (const std::exception&) {
        result.state = NativeSourceImportState::Failed;
    }
    return result;
}
bool CompactExistingLooseAnimation(const fs::path& path, const fs::path& contentRoot) {
    try {
        const auto root = fs::canonical(contentRoot);
        const auto original = fs::canonical(path);
        if (fs::absolute(contentRoot).lexically_normal() != root || fs::absolute(path).lexically_normal() != original ||
            !Within(original, root) || original == root || !fs::is_regular_file(fs::symlink_status(path)) ||
            (original.extension() != ".acast" && original.extension() != ".aeanim")) return false;
        const auto stamp = fs::last_write_time(original);
        AnimationClipAsset clip;
        const auto stored = ReadAeFile(original);
        if (!stored || stored->first.assetType != AssetKind::Animation || !LoadAnimationClipAsset(original, clip) ||
            stamp != fs::last_write_time(original)) return false;
        if (IsCookedAnimationPayload(stored->second)) return true;
        return SaveImportedLooseAnimation(clip, original);
    } catch (const std::exception&) {
        return false;
    }
}

fs::path LegacyAnimationBackupRoot(const fs::path& contentRoot) {
    std::error_code error;
    const auto root = fs::canonical(contentRoot, error);
    if (error) return {};
    const auto project = root.parent_path();
    if (project.filename().empty() || project == project.parent_path()) return {};
    auto backupName = project.filename();
    backupName += ".ae-source-backups";
    return project.parent_path() / backupName;
}

NativeSourceImportResult ArchiveVerifiedLegacyAnimationFbx(const fs::path& source, const fs::path& contentRoot,
                                                          AssetDatabase& database) {
    NativeSourceImportResult result;
    if (!IsFbxPath(source)) return result;
    result.state = NativeSourceImportState::Failed;
    try {
        const auto root = fs::canonical(contentRoot);
        const auto original = fs::canonical(source);
        if (fs::absolute(contentRoot).lexically_normal() != root || fs::absolute(source).lexically_normal() != original ||
            !Within(original, root) || original == root || !fs::is_regular_file(fs::symlink_status(source))) return result;
        const auto relative = original.lexically_relative(root);
        const auto sourceTime = fs::last_write_time(original);
        const auto sourceSize = fs::file_size(original);
        std::vector<std::byte> raw;
        if (!Detail::ReadBoundedSourceBytes(original, "ArchiveLegacyAnimation", kMaximumFbxMeshSourceBytes, raw)) return result;
        const auto summary = DescribeFbxSource(raw);
        if (!summary || !summary->IsAnimationOnly() || summary->boneCount > kMaximumAnimationAssetBones) return result;
        auto clips = ReadFbxAnimations(raw, kMaximumAnimationAssetBones);
        if (clips.empty() || clips.size() != summary->animationCount) return result;
        std::unordered_set<std::string> names;
        std::vector<fs::path> validated;
        std::vector<fs::file_time_type> validatedTimes;
        for (auto& clip : clips) {
            clip.clipId = LooseClipId(original, clip, clips.size(), names);
            const auto native = original.parent_path() / (clip.clipId + ".acast");
            AnimationClipAsset current;
            if (!fs::is_regular_file(fs::symlink_status(native)) || !LoadAnimationClipAsset(native, current) ||
                database.FindRegisteredGuid(native) == kInvalidAssetGuid) return result;
            if (!EquivalentClip(clip, current)) {
                // Legacy JSON loading normalizes quaternions. Accept exactly its former
                // deterministic serialization/readback too, not a tolerance that could
                // accidentally classify a small artist edit as an untouched source.
                std::vector<std::byte> legacyBytes;
                AnimationClipAsset legacy;
                if (!SerializeAnimationClipPayload(clip, legacyBytes) || !ParseAnimationClipPayload(legacyBytes, legacy) ||
                    !EquivalentClip(legacy, current)) return result;
            }
            // Compact what the editor actually reads today. Even legacy normalization
            // must not alter its currently authored values or timestamp/key sequence.
            clip = std::move(current);
            validated.push_back(native);
            validatedTimes.push_back(fs::last_write_time(native));
        }
        // All source takes are present before touching anything. Compact matching legacy
        // JSON ACast files in-place only after verifying the exact editable key data.
        for (std::size_t i = 0; i < validated.size(); ++i) {
            if (fs::last_write_time(validated[i]) != validatedTimes[i]) return result;
            const auto payload = ReadAeFile(validated[i]);
            if (!payload) return result;
            if (!IsCookedAnimationPayload(payload->second) && !SaveImportedLooseAnimation(clips[i], validated[i])) return result;
        }
        // Preserve both native IDs and their exact motion/metadata. Never move a source
        // that changed while being verified or while compacting its existing takes.
        if (sourceTime != fs::last_write_time(original) || sourceSize != fs::file_size(original)) return result;
        const auto backupRoot = LegacyAnimationBackupRoot(root);
        if (backupRoot.empty()) return result;
        fs::create_directories(backupRoot);
        if (fs::canonical(backupRoot) != backupRoot) return result;
        const auto backup = backupRoot / std::to_string(GenerateAssetGuid().value);
        if (!fs::create_directory(backup)) return result;
        const auto archived = backup / relative;
        fs::create_directories(archived.parent_path());
        if (!MoveSourceWithIdentity(original, archived, database)) return result;
        result.archivedSource = archived;
        result.nativeFiles = std::move(validated);
        result.state = NativeSourceImportState::Succeeded;
    } catch (const std::exception&) {
        result.state = NativeSourceImportState::Failed;
    }
    return result;
}

fs::path RestoreArchivedAnimationFbx(const fs::path& archivedSource, const fs::path& contentRoot, AssetDatabase& database) {
    if (!IsFbxPath(archivedSource)) return {};
    try {
        const auto root = fs::canonical(contentRoot);
        const auto backupRoot = LegacyAnimationBackupRoot(root);
        if (backupRoot.empty() || fs::canonical(backupRoot) != backupRoot || !fs::is_regular_file(fs::symlink_status(archivedSource))) return {};
        const auto archived = fs::canonical(archivedSource);
        if (fs::absolute(contentRoot).lexically_normal() != root || fs::absolute(archivedSource).lexically_normal() != archived ||
            !Within(archived, backupRoot)) return {};
        const auto storedPath = archived.lexically_relative(backupRoot);
        fs::path relative;
        // Skip the private per-source archive ID; the rest is the original Content path.
        for (auto it = std::next(storedPath.begin()); it != storedPath.end(); ++it) relative /= *it;
        if (relative.empty()) return {};
        const auto parent = fs::weakly_canonical((root / relative).parent_path());
        if (!Within(parent, root)) return {};
        const auto target = parent / relative.filename();
        fs::create_directories(parent);
        if (!MoveSourceWithIdentity(archived, target, database)) return {};
        // Only empty directories belonging to the backup are removed. Other archived
        // originals and unrelated files remain untouched.
        std::error_code error;
        for (auto dir = archived.parent_path(); Within(dir, backupRoot) && dir != backupRoot; dir = dir.parent_path()) {
            if (!fs::remove(dir, error) || error) break;
        }
        return target;
    } catch (const std::exception&) {
        return {};
    }
}

} // namespace AE::Asset
