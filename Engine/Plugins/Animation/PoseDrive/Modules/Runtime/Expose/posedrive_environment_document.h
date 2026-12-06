// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_document.h"
#include "posedrive_environment_scene.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace AE::PoseDrive {

// The environment profile as the editor edits it, with no user interface in it: the open `.aeenvironment`, every edit as
// one undo step applied to a copy and checked before it is kept, the notes about the profile, and the measuring of the
// test scene with the profile's probes (the numbers, and the lines the rays make for a view).

/// The asset kind of a `.aeenvironment` file (the engine's `.ae*` envelope kinds, ae_assets.h).
inline constexpr std::uint32_t kPoseEnvironmentKind = 23U;

/// A new, valid `.aeenvironment` at `path`: the id taken from the file name, the default distances and a small scene to try
/// them on (a floor and a one metre wall ahead; the wall range as long as the shape probes' face range), to be edited.
[[nodiscard]] bool CreateStarterEnvironmentProfile(const DocumentIo& io, const std::filesystem::path& path);

/// One number the probes measured, by the name a category or rule reads it.
struct MeasuredNumber final {
    std::string name;
    double value = 0.0;
};

/// A line of the view: where it goes from and to, and its colour (0 to 1 each).
struct ViewSegment final {
    Math::Vector3 from;
    Math::Vector3 to;
    Math::Vector3 color;
};

class EnvironmentDocument final {
public:
    explicit EnvironmentDocument(DocumentIo io);

    [[nodiscard]] DocumentResult Open(const std::filesystem::path& path);
    [[nodiscard]] DocumentResult Save();
    [[nodiscard]] bool IsOpen() const noexcept {
        return m_open;
    }
    [[nodiscard]] bool IsDirty() const noexcept {
        return m_open && m_profile != m_saved;
    }
    [[nodiscard]] const std::filesystem::path& Path() const noexcept {
        return m_path;
    }
    [[nodiscard]] const EnvironmentProfile& Profile() const noexcept {
        return m_profile;
    }

    // Edits. Each is one undo step and returns the reason it was refused (the profile is then unchanged), or empty.
    [[nodiscard]] std::string SetId(const std::string& id);
    [[nodiscard]] std::string SetProbe(const ProbeSettings& probe);
    [[nodiscard]] std::string SetShape(const ShapeSettings& shape);
    /// A box at the end of the scene; an empty id gets one that is not used yet.
    [[nodiscard]] std::string AddBox(SceneBox box);
    [[nodiscard]] std::string UpdateBox(std::size_t index, const SceneBox& box);
    [[nodiscard]] std::string DuplicateBox(std::size_t index);
    [[nodiscard]] std::string RemoveBox(std::size_t index);

    [[nodiscard]] bool CanUndo() const noexcept {
        return !m_undo.empty();
    }
    [[nodiscard]] bool CanRedo() const noexcept {
        return !m_redo.empty();
    }
    bool Undo();
    bool Redo();

    /// What is wrong with the profile, or worth knowing: invalid values (then nothing else), an empty scene, a scene with
    /// no ground under the origin, a wall range shorter than the shape probes' reach.
    [[nodiscard]] std::vector<std::string> Problems() const;

    /// What a character standing at `position` (its feet) facing `headingRadians` measures in the scene.
    [[nodiscard]] SceneMeasurement Measure(const Math::Vector3& position, float headingRadians) const;
    /// Every environment and shape number of `measurement`, by name, environment first.
    [[nodiscard]] static std::vector<MeasuredNumber> Numbers(const SceneMeasurement& measurement);
    /// The view: every box as a wireframe, the character, and each ray the probes cast (to where it hit, or its full length).
    [[nodiscard]] std::vector<ViewSegment> Segments(const Math::Vector3& position, float headingRadians) const;

private:
    [[nodiscard]] std::string Apply(const std::function<std::string(EnvironmentProfile&)>& edit);

    DocumentIo m_io;
    bool m_open = false;
    std::filesystem::path m_path;
    EnvironmentProfile m_profile;
    EnvironmentProfile m_saved;
    std::vector<EnvironmentProfile> m_undo;
    std::vector<EnvironmentProfile> m_redo;
};

} // namespace AE::PoseDrive
