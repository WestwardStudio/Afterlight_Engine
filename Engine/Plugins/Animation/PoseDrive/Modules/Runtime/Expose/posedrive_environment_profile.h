// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_environment.h"
#include "posedrive_obstacle_shape.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <string_view>
#include <vector>

namespace AE::PoseDrive {

// An environment profile is how a character looks at its surroundings, as data: the distances of the environment probes
// (`ProbeSettings`), the distances of the shape probes (`ShapeSettings`) and, for the editor and its tests, a small test
// scene of boxes the probes can be tried against without a running game. A Pose Search node takes a profile by id
// instead of one setting per distance. Nothing here knows what a wall, a vault or a ledge is: the numbers are metres the
// author chose. The file is `.aeenvironment`.

inline constexpr std::uint32_t kEnvironmentSchemaVersion = 1U;
inline constexpr std::size_t kMaximumSceneBoxes = 256U;
inline constexpr std::size_t kMaximumEnvironmentFileBytes = 1024U * 1024U;

/// A box of the test scene: its middle, its full size on each axis and its turn about +Y (0 along +Z, positive toward +X).
struct SceneBox final {
    std::string id;
    Math::Vector3 center;
    Math::Vector3 size{1.0F, 1.0F, 1.0F};
    float yaw = 0.0F;
    [[nodiscard]] bool operator==(const SceneBox&) const noexcept = default;
};

struct EnvironmentProfile final {
    std::string id;
    ProbeSettings probe;
    ShapeSettings shape;
    std::vector<SceneBox> scene;
    [[nodiscard]] bool operator==(const EnvironmentProfile&) const noexcept = default;
};

enum class EnvironmentCode : std::uint8_t {
    Valid = 0,
    FileTooLarge,
    ParseError,
    WrongType,
    MissingField,
    UnknownField,
    OutOfRange,
    Invalid,
};

struct EnvironmentResult final {
    EnvironmentCode code = EnvironmentCode::Invalid;
    /// The offending field, as a path, when there is one.
    std::string field;
    std::string message;
    [[nodiscard]] bool IsValid() const noexcept {
        return code == EnvironmentCode::Valid;
    }
};

/// Empty when the probe settings can be used, otherwise what is wrong (the same limits the node's `probe.*` settings keep).
[[nodiscard]] std::string ValidateProbeSettings(const ProbeSettings& settings);

/// Why the profile cannot be used (empty: it can): the id, the probe and shape settings (`ValidateShapeSettings`), up to
/// 256 boxes with distinct ids, a positive finite size and finite place and turn.
[[nodiscard]] std::string ValidateEnvironmentProfile(const EnvironmentProfile& profile);

/// Strict: unknown fields, wrong types and everything `ValidateEnvironmentProfile` refuses are errors. Absent `probe`,
/// `shape` and `scene` keep their defaults; a refused file leaves `out` untouched.
[[nodiscard]] EnvironmentResult ParseEnvironmentProfile(std::string_view jsonText, EnvironmentProfile& out);
/// The JSON `ParseEnvironmentProfile` reads back (the profile must be valid).
[[nodiscard]] std::string WriteEnvironmentProfileJson(const EnvironmentProfile& profile);

/// Environment profiles by id. Thread-safe; entries are shared, so a node holding one is not disturbed by a replacement.
class EnvironmentLibrary final {
public:
    /// Adds or replaces the profile under its own id after `ValidateEnvironmentProfile`; the problem, or empty.
    [[nodiscard]] std::string Set(const EnvironmentProfile& profile);
    bool Remove(const std::string& id);
    [[nodiscard]] std::shared_ptr<const EnvironmentProfile> Find(const std::string& id) const;
    [[nodiscard]] std::size_t Count() const;
    /// The ids held, in alphabetical order.
    [[nodiscard]] std::vector<std::string> Ids() const;

private:
    mutable std::mutex m_mutex;
    std::unordered_map<std::string, std::shared_ptr<const EnvironmentProfile>> m_profiles;
};

} // namespace AE::PoseDrive
