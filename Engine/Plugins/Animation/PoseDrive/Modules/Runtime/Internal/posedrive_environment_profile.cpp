// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_environment_profile.h"

#include "posedrive_json.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace AE::PoseDrive {

namespace {

constexpr std::size_t kMaximumNameBytes = 64U;
constexpr double kReadLimit = 1.0e6;

[[nodiscard]] bool IsName(const std::string_view value) noexcept {
    if (value.empty() || value.size() > kMaximumNameBytes) {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](const char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
    });
}

[[nodiscard]] EnvironmentResult Fail(const EnvironmentCode code, std::string field, std::string message) {
    return EnvironmentResult{code, std::move(field), std::move(message)};
}

[[nodiscard]] EnvironmentResult FromJson(const Json::Status& status) {
    if (!status) {
        return EnvironmentResult{EnvironmentCode::Valid, {}, {}};
    }
    switch (status->kind) {
    case Json::ErrorKind::Missing:
        return Fail(EnvironmentCode::MissingField, status->field, status->message);
    case Json::ErrorKind::OutOfRange:
        return Fail(EnvironmentCode::OutOfRange, status->field, status->message);
    case Json::ErrorKind::Unknown:
        return Fail(EnvironmentCode::UnknownField, status->field, status->message);
    case Json::ErrorKind::WrongType:
        break;
    }
    return Fail(EnvironmentCode::WrongType, status->field, status->message);
}

struct ProbeField final {
    const char* name;
    float ProbeSettings::*member;
    float low;
    float high;
};

constexpr ProbeField kProbeFields[] = {
    {"stepUp", &ProbeSettings::stepUp, 0.0F, 2.0F},
    {"groundRange", &ProbeSettings::groundRange, 0.1F, 50.0F},
    {"waistHeight", &ProbeSettings::waistHeight, 0.05F, 3.0F},
    {"wallRange", &ProbeSettings::wallRange, 0.1F, 20.0F},
    {"maxObstacleHeight", &ProbeSettings::maxObstacleHeight, 0.1F, 10.0F},
    {"ceilingRange", &ProbeSettings::ceilingRange, 0.1F, 20.0F},
    {"ledgeDistance", &ProbeSettings::ledgeDistance, 0.05F, 5.0F},
    {"ledgeRange", &ProbeSettings::ledgeRange, 0.1F, 50.0F},
    {"sideRange", &ProbeSettings::sideRange, 0.1F, 20.0F},
};

struct ShapeField final {
    const char* name;
    float ShapeSettings::*member;
};

constexpr ShapeField kShapeFields[] = {
    {"faceRange", &ShapeSettings::faceRange},       {"maxHeight", &ShapeSettings::maxHeight},
    {"maxDepth", &ShapeSettings::maxDepth},         {"maxWidth", &ShapeSettings::maxWidth},
    {"step", &ShapeSettings::step},                 {"topTolerance", &ShapeSettings::topTolerance},
    {"landingRange", &ShapeSettings::landingRange}, {"levelTolerance", &ShapeSettings::levelTolerance},
    {"clearanceRange", &ShapeSettings::clearanceRange}, {"gapRange", &ShapeSettings::gapRange},
    {"gapDepthRange", &ShapeSettings::gapDepthRange},   {"gapMinimumDrop", &ShapeSettings::gapMinimumDrop},
    {"stepUp", &ShapeSettings::stepUp},
};

[[nodiscard]] Json::Status ReadFloat(const Json::Value& object, const std::string& path, const char* key, float& out) {
    double value = out;
    if (Json::Status status = Json::ReadNumber(object, path, key, false, -kReadLimit, true, kReadLimit, value); status) {
        return status;
    }
    out = static_cast<float>(value);
    return std::nullopt;
}

[[nodiscard]] Json::Status ReadVector(const Json::Value& object, const std::string& path, const char* key, Math::Vector3& out) {
    const Json::Value* array = nullptr;
    if (Json::Status status = Json::ReadArray(object, path, key, false, array); status || array == nullptr) {
        return status;
    }
    const std::string field = Json::Join(path, key);
    if (array->size() != 3U) {
        return Json::MakeError(Json::ErrorKind::WrongType, field, "Expected three numbers.");
    }
    float values[3] = {};
    for (std::size_t i = 0U; i < 3U; ++i) {
        const Json::Value& item = (*array)[i];
        if (!item.is_number() || !std::isfinite(item.get<double>()) || std::fabs(item.get<double>()) > kReadLimit) {
            return Json::MakeError(Json::ErrorKind::WrongType, field + "[" + std::to_string(i) + "]", "Expected a finite number.");
        }
        values[i] = item.get<float>();
    }
    out = Math::Vector3{values[0], values[1], values[2]};
    return std::nullopt;
}

[[nodiscard]] Json::Value VectorJson(const Math::Vector3& v) {
    return Json::Value::array({v.x, v.y, v.z});
}

} // namespace

std::string ValidateProbeSettings(const ProbeSettings& settings) {
    for (const ProbeField& field : kProbeFields) {
        const float value = settings.*(field.member);
        if (!std::isfinite(value) || value < field.low || value > field.high) {
            return std::string(field.name) + " must be from " + std::to_string(field.low) + " to " + std::to_string(field.high) + " metres";
        }
    }
    return {};
}

std::string ValidateEnvironmentProfile(const EnvironmentProfile& profile) {
    if (!IsName(profile.id)) {
        return "the id must be 1 to 64 letters, digits, '_', '-' or '.'";
    }
    if (std::string problem = ValidateProbeSettings(profile.probe); !problem.empty()) {
        return "probe: " + problem;
    }
    if (std::string problem = ValidateShapeSettings(profile.shape); !problem.empty()) {
        return "shape: " + problem;
    }
    if (profile.scene.size() > kMaximumSceneBoxes) {
        return "the scene has more than " + std::to_string(kMaximumSceneBoxes) + " boxes";
    }
    std::set<std::string> ids;
    for (const SceneBox& box : profile.scene) {
        if (!IsName(box.id)) {
            return "a scene box id must be 1 to 64 letters, digits, '_', '-' or '.'";
        }
        if (!ids.insert(box.id).second) {
            return "the scene box \"" + box.id + "\" is repeated";
        }
        if (!Math::IsFinite(box.center) || std::fabs(box.center.x) > kReadLimit || std::fabs(box.center.y) > kReadLimit ||
            std::fabs(box.center.z) > kReadLimit || !std::isfinite(box.yaw)) {
            return "the scene box \"" + box.id + "\" has a place or turn that is not a finite number";
        }
        if (!Math::IsFinite(box.size) || !(box.size.x > 0.0F) || !(box.size.y > 0.0F) || !(box.size.z > 0.0F) ||
            box.size.x > kReadLimit || box.size.y > kReadLimit || box.size.z > kReadLimit) {
            return "the scene box \"" + box.id + "\" needs a size above 0 on every axis";
        }
    }
    return {};
}

EnvironmentResult ParseEnvironmentProfile(const std::string_view jsonText, EnvironmentProfile& out) {
    if (jsonText.size() > kMaximumEnvironmentFileBytes) {
        return Fail(EnvironmentCode::FileTooLarge, {}, "The environment profile is larger than " + std::to_string(kMaximumEnvironmentFileBytes) + " bytes.");
    }
    const Json::Value root = Json::Value::parse(jsonText.begin(), jsonText.end(), nullptr, /*allow_exceptions=*/false);
    if (root.is_discarded()) {
        return Fail(EnvironmentCode::ParseError, {}, "The environment profile is not valid JSON.");
    }
    if (!root.is_object()) {
        return Fail(EnvironmentCode::WrongType, {}, "Expected a JSON object at the top level.");
    }
    EnvironmentResult result = FromJson(Json::RejectUnknownFields(root, {}, {"schemaVersion", "id", "probe", "shape", "scene"}));
    if (!result.IsValid()) {
        return result;
    }
    EnvironmentProfile profile;
    std::uint32_t version = 0U;
    result = FromJson(Json::ReadUnsigned32(root, {}, "schemaVersion", true, version));
    if (!result.IsValid()) {
        return result;
    }
    if (version != kEnvironmentSchemaVersion) {
        return Fail(EnvironmentCode::OutOfRange, "schemaVersion", "Only environment schema version 1 is supported.");
    }
    result = FromJson(Json::ReadString(root, {}, "id", true, profile.id));
    if (!result.IsValid()) {
        return result;
    }

    const Json::Value* probe = nullptr;
    result = FromJson(Json::ReadObject(root, {}, "probe", probe));
    if (result.IsValid() && probe != nullptr) {
        std::set<std::string_view> allowed;
        for (const ProbeField& field : kProbeFields) {
            allowed.insert(field.name);
        }
        for (auto it = probe->begin(); it != probe->end(); ++it) {
            if (!allowed.contains(std::string_view(it.key()))) {
                return Fail(EnvironmentCode::UnknownField, "probe." + it.key(), "Unknown field \"" + it.key() + "\".");
            }
        }
        for (const ProbeField& field : kProbeFields) {
            result = FromJson(ReadFloat(*probe, "probe", field.name, profile.probe.*(field.member)));
            if (!result.IsValid()) {
                return result;
            }
        }
    }
    if (!result.IsValid()) {
        return result;
    }

    const Json::Value* shape = nullptr;
    result = FromJson(Json::ReadObject(root, {}, "shape", shape));
    if (result.IsValid() && shape != nullptr) {
        std::set<std::string_view> allowed{"faceHeights"};
        for (const ShapeField& field : kShapeFields) {
            allowed.insert(field.name);
        }
        for (auto it = shape->begin(); it != shape->end(); ++it) {
            if (!allowed.contains(std::string_view(it.key()))) {
                return Fail(EnvironmentCode::UnknownField, "shape." + it.key(), "Unknown field \"" + it.key() + "\".");
            }
        }
        for (const ShapeField& field : kShapeFields) {
            result = FromJson(ReadFloat(*shape, "shape", field.name, profile.shape.*(field.member)));
            if (!result.IsValid()) {
                return result;
            }
        }
        const Json::Value* heights = nullptr;
        result = FromJson(Json::ReadArray(*shape, "shape", "faceHeights", false, heights));
        if (result.IsValid() && heights != nullptr) {
            if (heights->size() > 16U) {
                return Fail(EnvironmentCode::OutOfRange, "shape.faceHeights", "At most 16 heights.");
            }
            profile.shape.faceHeights.clear();
            for (std::size_t i = 0U; i < heights->size(); ++i) {
                const Json::Value& item = (*heights)[i];
                if (!item.is_number() || !std::isfinite(item.get<double>())) {
                    return Fail(EnvironmentCode::WrongType, "shape.faceHeights[" + std::to_string(i) + "]", "Expected a finite number.");
                }
                profile.shape.faceHeights.push_back(item.get<float>());
            }
        }
    }
    if (!result.IsValid()) {
        return result;
    }

    const Json::Value* scene = nullptr;
    result = FromJson(Json::ReadArray(root, {}, "scene", false, scene));
    if (!result.IsValid()) {
        return result;
    }
    if (scene != nullptr) {
        if (scene->size() > kMaximumSceneBoxes) {
            return Fail(EnvironmentCode::OutOfRange, "scene", "At most " + std::to_string(kMaximumSceneBoxes) + " boxes.");
        }
        for (std::size_t b = 0U; b < scene->size(); ++b) {
            const Json::Value& json = (*scene)[b];
            const std::string path = "scene[" + std::to_string(b) + "]";
            if (!json.is_object()) {
                return Fail(EnvironmentCode::WrongType, path, "Expected an object.");
            }
            result = FromJson(Json::RejectUnknownFields(json, path, {"id", "center", "size", "yaw"}));
            SceneBox box;
            if (result.IsValid()) {
                result = FromJson(Json::ReadString(json, path, "id", true, box.id));
            }
            if (result.IsValid()) {
                result = FromJson(ReadVector(json, path, "center", box.center));
            }
            if (result.IsValid()) {
                result = FromJson(ReadVector(json, path, "size", box.size));
            }
            if (result.IsValid()) {
                result = FromJson(ReadFloat(json, path, "yaw", box.yaw));
            }
            if (!result.IsValid()) {
                return result;
            }
            profile.scene.push_back(std::move(box));
        }
    }
    if (const std::string problem = ValidateEnvironmentProfile(profile); !problem.empty()) {
        return Fail(EnvironmentCode::Invalid, {}, problem);
    }
    out = std::move(profile);
    return EnvironmentResult{EnvironmentCode::Valid, {}, {}};
}

std::string EnvironmentLibrary::Set(const EnvironmentProfile& profile) {
    if (std::string problem = ValidateEnvironmentProfile(profile); !problem.empty()) {
        return problem;
    }
    auto shared = std::make_shared<const EnvironmentProfile>(profile);
    const std::scoped_lock lock(m_mutex);
    m_profiles[profile.id] = std::move(shared);
    return {};
}

bool EnvironmentLibrary::Remove(const std::string& id) {
    const std::scoped_lock lock(m_mutex);
    return m_profiles.erase(id) != 0U;
}

std::shared_ptr<const EnvironmentProfile> EnvironmentLibrary::Find(const std::string& id) const {
    const std::scoped_lock lock(m_mutex);
    const auto found = m_profiles.find(id);
    return found == m_profiles.end() ? nullptr : found->second;
}

std::size_t EnvironmentLibrary::Count() const {
    const std::scoped_lock lock(m_mutex);
    return m_profiles.size();
}

std::vector<std::string> EnvironmentLibrary::Ids() const {
    std::vector<std::string> ids;
    {
        const std::scoped_lock lock(m_mutex);
        ids.reserve(m_profiles.size());
        for (const auto& entry : m_profiles) {
            ids.push_back(entry.first);
        }
    }
    std::ranges::sort(ids);
    return ids;
}

std::string WriteEnvironmentProfileJson(const EnvironmentProfile& profile) {
    Json::Value root = Json::Value::object();
    root["schemaVersion"] = kEnvironmentSchemaVersion;
    root["id"] = profile.id;
    Json::Value probe = Json::Value::object();
    for (const ProbeField& field : kProbeFields) {
        probe[field.name] = profile.probe.*(field.member);
    }
    root["probe"] = std::move(probe);
    Json::Value shape = Json::Value::object();
    for (const ShapeField& field : kShapeFields) {
        shape[field.name] = profile.shape.*(field.member);
    }
    Json::Value heights = Json::Value::array();
    for (const float height : profile.shape.faceHeights) {
        heights.push_back(height);
    }
    shape["faceHeights"] = std::move(heights);
    root["shape"] = std::move(shape);
    Json::Value scene = Json::Value::array();
    for (const SceneBox& box : profile.scene) {
        Json::Value item = Json::Value::object();
        item["id"] = box.id;
        item["center"] = VectorJson(box.center);
        item["size"] = VectorJson(box.size);
        item["yaw"] = box.yaw;
        scene.push_back(std::move(item));
    }
    root["scene"] = std::move(scene);
    return root.dump(2);
}

} // namespace AE::PoseDrive
