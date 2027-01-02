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
        const auto stem = destination.stem().string();
        auto suffix = source.clipId.substr(source.clipId.find_last_of('|') + 1);
        for (char& ch : suffix) {
            if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                  (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == ' ')) ch = '_';
        }
        std::string id = clips.size() == 1 ? stem : stem + "_" + suffix;
        const std::string base = id;
        for (unsigned n = 2; !names.insert(id).second; ++n) id = base + "_" + std::to_string(n);
        const auto final = destination.parent_path() / (id + ".acast");
        if (!IsNewPath(final, database)) return false;
        const auto local = batch.stage / final.filename();
        auto clip = source;
        clip.clipId = id;
        std::vector<std::byte> bytes;
        AnimationClipAsset check;
        if (!SerializeCookedAnimationClipPayload(clip, bytes) ||
            !WriteAeFile(local, AssetKind::Animation, bytes) || !LoadAnimationClipAsset(local, check) ||
            clip.clipId != check.clipId || clip.durationSeconds != check.durationSeconds ||
            clip.samples != check.samples || clip.bones != check.bones || clip.objects != check.objects ||
            clip.events != check.events || clip.rest != check.rest || clip.morphWeights != check.morphWeights ||
            clip.conformed != check.conformed || pending.Register(local) == kInvalidAssetGuid) return false;
        batch.files.push_back({local, final, {}, false});
        completed.push_back(final);
    }
    if (completed.empty() || !database.CommitImport(pending.records, [&] { return batch.Publish(); })) return false;
    paths = std::move(completed);
    return true;
}
} // namespace

NativeSourceImportResult ImportFreshNativeSource(const fs::path& source, const fs::path& prospectiveSourceCopy,
    const fs::path& contentRoot, IAssetImporter& importer, AssetDatabase& database,
    const std::uint32_t maxTextureResolution) {
    NativeSourceImportResult result;
    std::string ext = source.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (ext != ".fbx" && ext != ".glb" && ext != ".gltf") return result;
    try {
        const auto root = fs::canonical(contentRoot);
        const auto original = fs::canonical(source);
        const auto parent = fs::weakly_canonical(prospectiveSourceCopy.parent_path());
        if (!Within(parent, root) || Within(original, root) || fs::is_symlink(fs::symlink_status(source))) return result;
        const auto copy = parent / prospectiveSourceCopy.filename();
        // A prior source copy means an existing authoring workflow and possibly existing derived IDs.
        if (!IsNewPath(copy, database)) return result;
        result.state = NativeSourceImportState::Failed;
        fs::create_directories(parent);
        if (ext == ".fbx") {
            std::vector<std::byte> bytes;
            if (!Detail::ReadBoundedSourceBytes(source, "NativeSourceImport", kMaximumFbxMeshSourceBytes, bytes)) return result;
            const auto summary = DescribeFbxSource(bytes);
            if (!summary || summary->boneCount > kMaximumAnimationAssetBones) return result;
            if (summary->IsAnimationOnly()) {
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
} // namespace AE::Asset
