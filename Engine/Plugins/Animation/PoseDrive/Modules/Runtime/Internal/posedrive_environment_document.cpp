// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_environment_document.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace AE::PoseDrive {
namespace {

using Math::Vector3;

constexpr std::size_t kMaximumUndoSteps = 200U;
constexpr float kCharacterHeight = 1.8F;

[[nodiscard]] DocumentResult Fail(const DocumentCode code, std::string message) {
    return DocumentResult{code, std::move(message)};
}

[[nodiscard]] std::string UniqueBoxId(const EnvironmentProfile& profile, const std::string& stem) {
    const auto used = [&](const std::string& id) {
        return std::ranges::any_of(profile.scene, [&](const SceneBox& b) { return b.id == id; });
    };
    if (!stem.empty() && !used(stem)) {
        return stem;
    }
    const std::string base = stem.empty() ? "box" : stem;
    for (std::size_t n = 2U;; ++n) {
        std::string candidate = base + "_" + std::to_string(n);
        if (!used(candidate)) {
            return candidate;
        }
    }
}

[[nodiscard]] std::string Number(const double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.4g", value);
    return text;
}

[[nodiscard]] std::string NoBox(const std::size_t index, const std::size_t size) {
    return "there is no box " + std::to_string(index) + " (" + std::to_string(size) + " in all)";
}

[[nodiscard]] EnvironmentProfile Starter(const std::string& id) {
    EnvironmentProfile profile;
    profile.id = id;
    // The wall range reaches as far as the shape probes' face range, so the two see the same walls.
    profile.probe.wallRange = profile.shape.faceRange;
    profile.scene = {SceneBox{"floor", {0.0F, -0.5F, 0.0F}, {40.0F, 1.0F, 40.0F}, 0.0F},
                     SceneBox{"wall", {0.0F, 0.5F, 2.0F}, {3.0F, 1.0F, 0.4F}, 0.0F}};
    return profile;
}

} // namespace

bool CreateStarterEnvironmentProfile(const DocumentIo& io, const std::filesystem::path& path) {
    const EnvironmentProfile profile = Starter(PathToUtf8(path.stem()));
    return io.write && ValidateEnvironmentProfile(profile).empty() &&
           io.write(PathToUtf8(path), kPoseEnvironmentKind, WriteEnvironmentProfileJson(profile));
}

EnvironmentDocument::EnvironmentDocument(DocumentIo io) : m_io(std::move(io)) {}

DocumentResult EnvironmentDocument::Open(const std::filesystem::path& path) {
    const std::optional<std::string> payload = m_io.read ? m_io.read(PathToUtf8(path), kPoseEnvironmentKind) : std::nullopt;
    if (!payload.has_value()) {
        return Fail(DocumentCode::CannotRead, PathToUtf8(path.filename()) + " is not a readable environment profile.");
    }
    EnvironmentProfile profile;
    if (const EnvironmentResult parsed = ParseEnvironmentProfile(*payload, profile); !parsed.IsValid()) {
        return Fail(DocumentCode::CannotRead, PathToUtf8(path.filename()) + ": " + (parsed.field.empty() ? parsed.message : parsed.field + ": " + parsed.message));
    }
    m_open = true;
    m_path = path;
    m_profile = profile;
    m_saved = std::move(profile);
    m_undo.clear();
    m_redo.clear();
    return {};
}

DocumentResult EnvironmentDocument::Save() {
    if (!m_open) {
        return Fail(DocumentCode::CannotWrite, "There is no environment profile open.");
    }
    if (const std::string problem = ValidateEnvironmentProfile(m_profile); !problem.empty()) {
        return Fail(DocumentCode::InvalidSchema, "The profile is not valid, so it is not saved: " + problem);
    }
    if (!m_io.write || !m_io.write(PathToUtf8(m_path), kPoseEnvironmentKind, WriteEnvironmentProfileJson(m_profile))) {
        return Fail(DocumentCode::CannotWrite, "Could not write " + PathToUtf8(m_path.filename()) + ".");
    }
    m_saved = m_profile;
    return {};
}

std::string EnvironmentDocument::Apply(const std::function<std::string(EnvironmentProfile&)>& edit) {
    if (!m_open) {
        return "There is no environment profile open.";
    }
    EnvironmentProfile copy = m_profile;
    if (std::string problem = edit(copy); !problem.empty()) {
        return problem;
    }
    if (std::string problem = ValidateEnvironmentProfile(copy); !problem.empty()) {
        return problem;
    }
    if (copy == m_profile) {
        return {};
    }
    m_undo.push_back(std::move(m_profile));
    if (m_undo.size() > kMaximumUndoSteps) {
        m_undo.erase(m_undo.begin());
    }
    m_profile = std::move(copy);
    m_redo.clear();
    return {};
}

bool EnvironmentDocument::Undo() {
    if (m_undo.empty()) {
        return false;
    }
    m_redo.push_back(std::move(m_profile));
    m_profile = std::move(m_undo.back());
    m_undo.pop_back();
    return true;
}

bool EnvironmentDocument::Redo() {
    if (m_redo.empty()) {
        return false;
    }
    m_undo.push_back(std::move(m_profile));
    m_profile = std::move(m_redo.back());
    m_redo.pop_back();
    return true;
}

std::string EnvironmentDocument::SetId(const std::string& id) {
    return Apply([&](EnvironmentProfile& profile) -> std::string {
        profile.id = id;
        return {};
    });
}

std::string EnvironmentDocument::SetProbe(const ProbeSettings& probe) {
    return Apply([&](EnvironmentProfile& profile) -> std::string {
        profile.probe = probe;
        return {};
    });
}

std::string EnvironmentDocument::SetShape(const ShapeSettings& shape) {
    return Apply([&](EnvironmentProfile& profile) -> std::string {
        profile.shape = shape;
        return {};
    });
}

std::string EnvironmentDocument::AddBox(SceneBox box) {
    return Apply([&](EnvironmentProfile& profile) -> std::string {
        if (box.id.empty()) {
            box.id = UniqueBoxId(profile, "box");
        } else if (std::ranges::any_of(profile.scene, [&](const SceneBox& b) { return b.id == box.id; })) {
            return "the box \"" + box.id + "\" exists already";
        }
        profile.scene.push_back(box);
        return {};
    });
}

std::string EnvironmentDocument::UpdateBox(const std::size_t index, const SceneBox& box) {
    return Apply([&](EnvironmentProfile& profile) -> std::string {
        if (index >= profile.scene.size()) {
            return NoBox(index, profile.scene.size());
        }
        for (std::size_t other = 0U; other < profile.scene.size(); ++other) {
            if (other != index && profile.scene[other].id == box.id) {
                return "the box \"" + box.id + "\" exists already";
            }
        }
        profile.scene[index] = box;
        return {};
    });
}

std::string EnvironmentDocument::DuplicateBox(const std::size_t index) {
    return Apply([&](EnvironmentProfile& profile) -> std::string {
        if (index >= profile.scene.size()) {
            return NoBox(index, profile.scene.size());
        }
        SceneBox copy = profile.scene[index];
        copy.id = UniqueBoxId(profile, copy.id);
        profile.scene.insert(profile.scene.begin() + static_cast<std::ptrdiff_t>(index) + 1, std::move(copy));
        return {};
    });
}

std::string EnvironmentDocument::RemoveBox(const std::size_t index) {
    return Apply([&](EnvironmentProfile& profile) -> std::string {
        if (index >= profile.scene.size()) {
            return NoBox(index, profile.scene.size());
        }
        profile.scene.erase(profile.scene.begin() + static_cast<std::ptrdiff_t>(index));
        return {};
    });
}

std::vector<std::string> EnvironmentDocument::Problems() const {
    std::vector<std::string> problems;
    if (!m_open) {
        return problems;
    }
    if (const std::string invalid = ValidateEnvironmentProfile(m_profile); !invalid.empty()) {
        problems.push_back("The profile cannot be used: " + invalid);
        return problems;
    }
    if (m_profile.scene.empty()) {
        problems.push_back("The scene has no boxes, so the probes find nothing to measure; add some to try the distances.");
    } else {
        const SceneMeasurement atOrigin = MeasureScene(m_profile, Vector3{}, 0.0F);
        if (atOrigin.environment.groundHeight >= m_profile.probe.groundRange) {
            problems.push_back("There is no ground under the origin within the ground range (" + Number(m_profile.probe.groundRange) +
                               " m); a floor box under the character is needed to measure its surroundings.");
        }
    }
    if (m_profile.probe.wallRange < m_profile.shape.faceRange) {
        problems.push_back("The wall range (" + Number(m_profile.probe.wallRange) + " m) is shorter than the shape probes' face range (" +
                           Number(m_profile.shape.faceRange) + " m): env.wallDistance stops looking before the shape probes do.");
    }
    return problems;
}

SceneMeasurement EnvironmentDocument::Measure(const Math::Vector3& position, const float headingRadians) const {
    return MeasureScene(m_profile, position, headingRadians);
}

std::vector<MeasuredNumber> EnvironmentDocument::Numbers(const SceneMeasurement& measurement) {
    std::vector<MeasuredNumber> numbers;
    for (const std::string_view name : EnvironmentNames()) {
        double value = 0.0;
        if (EnvironmentValue(measurement.environment, name, value)) {
            numbers.push_back(MeasuredNumber{std::string(name), value});
        }
    }
    for (const std::string_view name : ShapeNames()) {
        double value = 0.0;
        if (ShapeValue(measurement.shape, name, value)) {
            numbers.push_back(MeasuredNumber{std::string(name), value});
        }
    }
    return numbers;
}

std::vector<ViewSegment> EnvironmentDocument::Segments(const Math::Vector3& position, const float headingRadians) const {
    std::vector<ViewSegment> segments;
    const Vector3 boxColor{0.55F, 0.58F, 0.62F};
    for (const SceneBox& box : m_profile.scene) {
        const float c = std::cos(box.yaw);
        const float s = std::sin(box.yaw);
        Vector3 corners[8];
        for (int i = 0; i < 8; ++i) {
            const float x = ((i & 1) != 0 ? 0.5F : -0.5F) * box.size.x;
            const float y = ((i & 2) != 0 ? 0.5F : -0.5F) * box.size.y;
            const float z = ((i & 4) != 0 ? 0.5F : -0.5F) * box.size.z;
            corners[i] = Vector3{box.center.x + x * c + z * s, box.center.y + y, box.center.z - x * s + z * c};
        }
        for (int i = 0; i < 8; ++i) {
            for (const int bit : {1, 2, 4}) {
                if ((i & bit) == 0) {
                    segments.push_back(ViewSegment{corners[i], corners[i | bit], boxColor});
                }
            }
        }
    }

    // The character: a line from its feet up, and an arrow along its heading.
    const float forwardX = std::sin(headingRadians);
    const float forwardZ = std::cos(headingRadians);
    const Vector3 character{0.25F, 0.55F, 0.95F};
    segments.push_back(ViewSegment{position, Vector3{position.x, position.y + kCharacterHeight, position.z}, character});
    const Vector3 chest{position.x, position.y + kCharacterHeight * 0.6F, position.z};
    segments.push_back(ViewSegment{chest, Vector3{chest.x + forwardX * 0.6F, chest.y, chest.z + forwardZ * 0.6F}, character});

    // The rays, to where they hit (green) or their full length (red).
    const ProbeRayFn cast = SceneRayCaster(m_profile.scene);
    const auto ray = [&](const Vector3& origin, const Vector3& direction, const float range, const Vector3& hitColor) {
        ProbeHit hit;
        const bool found = cast(origin, direction, range, hit);
        const float length = found ? hit.distance : range;
        segments.push_back(ViewSegment{origin, Vector3{origin.x + direction.x * length, origin.y + direction.y * length, origin.z + direction.z * length},
                                       found ? hitColor : Vector3{0.75F, 0.3F, 0.3F}});
    };
    const ProbeSettings& probe = m_profile.probe;
    const Vector3 forward{forwardX, 0.0F, forwardZ};
    const Vector3 right{forwardZ, 0.0F, -forwardX};
    const Vector3 left{-forwardZ, 0.0F, forwardX};
    const Vector3 environmentColor{0.3F, 0.75F, 0.4F};
    const auto at = [&position](const float x, const float y, const float z) { return Vector3{position.x + x, position.y + y, position.z + z}; };
    ray(at(0.0F, probe.stepUp, 0.0F), Vector3{0.0F, -1.0F, 0.0F}, probe.stepUp + probe.groundRange, environmentColor);
    ray(at(0.0F, probe.waistHeight, 0.0F), forward, probe.wallRange, environmentColor);
    ray(at(0.0F, 0.1F, 0.0F), Vector3{0.0F, 1.0F, 0.0F}, probe.ceilingRange, environmentColor);
    ray(at(forwardX * probe.ledgeDistance, probe.stepUp, forwardZ * probe.ledgeDistance), Vector3{0.0F, -1.0F, 0.0F},
        probe.stepUp + probe.ledgeRange, environmentColor);
    ray(at(0.0F, probe.waistHeight, 0.0F), left, probe.sideRange, environmentColor);
    ray(at(0.0F, probe.waistHeight, 0.0F), right, probe.sideRange, environmentColor);
    const Vector3 shapeColor{0.95F, 0.8F, 0.25F};
    for (const float height : m_profile.shape.faceHeights) {
        if (height < m_profile.shape.maxHeight) {
            ray(at(0.0F, height, 0.0F), forward, m_profile.shape.faceRange, shapeColor);
        }
    }
    return segments;
}

} // namespace AE::PoseDrive
