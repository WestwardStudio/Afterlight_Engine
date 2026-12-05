// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "animation_clip_asset.h"
#include "animation_library_asset.h"
#include "asset_guid.h"
#include "pose_database_asset.h"
#include "posedrive_async_build.h"
#include "posedrive_schema.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace AE::PoseDrive {

// The Pose Database as the editor edits it, with no user interface in it: the open `.aeposedb`, its schema, the clips of
// its animation library with the rule each has, an undo history, and building the search database from them. The editor
// window shows and drives this; tests drive it directly.

/// A schema to start from: the locomotion schema the plugin ships (feet, head, velocities, a trajectory).
[[nodiscard]] PoseSchema MakeStarterSchema();
/// A new, valid `.aeposedb` at `path`: the id taken from the file name, the starter schema, no library yet.
[[nodiscard]] bool CreateStarterPoseDatabase(const std::filesystem::path& path);

/// One clip of the animation library as the database sees it.
struct DocumentClip final {
    Asset::AssetGuid clip{};
    std::string name;
    bool enabled = true;
    bool looping = false;
    std::vector<std::string> tags;
    /// The clip's file could not be found.
    bool missing = false;
};

enum class DocumentCode : std::uint8_t {
    Ok = 0,
    CannotRead,
    NoLibrary,
    LibraryUnreadable,
    NoClips,
    ClipUnreadable,
    InvalidSchema,
    UnknownTag,
    CannotWrite,
};

struct DocumentResult final {
    DocumentCode code = DocumentCode::Ok;
    std::string message;
    [[nodiscard]] bool IsOk() const noexcept {
        return code == DocumentCode::Ok;
    }
};

/// Where the document finds files: an asset's file from its GUID (empty when unknown).
using DocumentResolver = std::function<std::filesystem::path(Asset::AssetGuid)>;

/// What a build needs, taken from the document on the main thread: the clips are read now so the job owns them.
struct DocumentBuildPlan final {
    PoseSchema schema;
    std::vector<AsyncClip> clips;
    BuildOptions options;
};

class PoseDatabaseDocument final {
public:
    explicit PoseDatabaseDocument(DocumentResolver resolver);

    [[nodiscard]] DocumentResult Open(const std::filesystem::path& path);
    [[nodiscard]] DocumentResult Save();
    [[nodiscard]] bool IsOpen() const noexcept {
        return m_open;
    }
    [[nodiscard]] bool IsDirty() const noexcept {
        return m_open && m_asset != m_saved;
    }
    [[nodiscard]] const std::filesystem::path& Path() const noexcept {
        return m_path;
    }
    /// Where the built search database is written: beside the asset, `<name>.pddb`.
    [[nodiscard]] std::filesystem::path OutputPath() const;

    [[nodiscard]] const std::string& Id() const noexcept {
        return m_asset.databaseId;
    }
    [[nodiscard]] Asset::AssetGuid AnimationLibrary() const noexcept {
        return m_asset.animationLibrary;
    }
    [[nodiscard]] const PoseSchema& Schema() const noexcept {
        return m_schema;
    }
    /// Why the schema cannot be built from, or empty when it can.
    [[nodiscard]] const std::string& SchemaProblem() const noexcept {
        return m_schemaProblem;
    }
    [[nodiscard]] const std::string& Quantization() const noexcept {
        return m_asset.quantization;
    }
    [[nodiscard]] const std::string& Index() const noexcept {
        return m_asset.index;
    }
    /// The library's clips with their rules, in library order. Empty until a library is set.
    [[nodiscard]] const std::vector<DocumentClip>& Clips() const noexcept {
        return m_clips;
    }
    [[nodiscard]] std::size_t EnabledClipCount() const noexcept;

    // Edits. Each one is a single undo step, makes the document dirty, and returns false (changing nothing) when it
    // refers to something that is not there or would store something invalid.
    /// Takes the clips from the library asset at `libraryPath` (`guid` is its asset id).
    [[nodiscard]] DocumentResult SetAnimationLibrary(Asset::AssetGuid guid, const std::filesystem::path& libraryPath);
    void ClearAnimationLibrary();
    [[nodiscard]] bool SetClipEnabled(Asset::AssetGuid clip, bool enabled);
    [[nodiscard]] bool SetClipLooping(Asset::AssetGuid clip, bool looping);
    [[nodiscard]] bool SetClipTags(Asset::AssetGuid clip, std::vector<std::string> tags);
    [[nodiscard]] bool SetAllClipsEnabled(bool enabled);
    [[nodiscard]] bool SetQuantization(const std::string& quantization);
    [[nodiscard]] bool SetIndex(const std::string& index);
    /// Changes the schema through `edit`. The change is kept even when the result does not validate (a schema is edited
    /// in steps); `SchemaProblem()` then says why it cannot be built from. A tag removed from the schema is also taken
    /// off every clip.
    void EditSchema(const std::function<void(PoseSchema&)>& edit);

    [[nodiscard]] bool CanUndo() const noexcept {
        return !m_undo.empty();
    }
    [[nodiscard]] bool CanRedo() const noexcept {
        return !m_redo.empty();
    }
    bool Undo();
    bool Redo();

    /// Reads the enabled clips' files and gathers the schema and options for a build.
    [[nodiscard]] DocumentResult PrepareBuild(DocumentBuildPlan& outPlan) const;
    /// Writes a finished database to `OutputPath()`.
    [[nodiscard]] DocumentResult WriteBuilt(const PoseDatabase& database) const;

private:
    struct Snapshot final {
        Asset::PoseDatabaseAsset asset;
        PoseSchema schema;
        std::vector<DocumentClip> clips;
    };
    [[nodiscard]] Snapshot Capture() const;
    void Restore(Snapshot snapshot);
    void Remember();
    void Revalidate();
    /// Rewrites the rules in `m_asset` from `m_clips` (only the clips that differ from the default are kept).
    void StoreRules();
    [[nodiscard]] DocumentClip* Find(Asset::AssetGuid clip);

    DocumentResolver m_resolver;
    bool m_open = false;
    std::filesystem::path m_path;
    Asset::PoseDatabaseAsset m_asset;
    Asset::PoseDatabaseAsset m_saved;
    PoseSchema m_schema;
    std::string m_schemaProblem;
    std::vector<DocumentClip> m_clips;
    std::vector<Snapshot> m_undo;
    std::vector<Snapshot> m_redo;
    static constexpr std::size_t kMaximumUndo = 200U;
};

} // namespace AE::PoseDrive
