// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#include "engine_feature_registry.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <nlohmann/json.hpp>
#include <system_error>
#include <utility>

namespace AE::Core {
namespace {
constexpr std::uintmax_t kMaximumFeatureManifestBytes = 64U * 1024U;
[[nodiscard]] bool IsValidId(const std::string& id) {
    return !id.empty() && id.size() <= 128U &&
        std::all_of(id.begin(), id.end(), [](const unsigned char c) {
            return std::islower(c) != 0 || std::isdigit(c) != 0 || c == '.' || c == '-' || c == '_';
        });
}
[[nodiscard]] bool IsValidVersion(const std::string& version) {
    if (version.empty() || version.size() > 32U) return false;
    unsigned parts = 0U;
    std::size_t start = 0U;
    while (start < version.size()) {
        const std::size_t end = version.find('.', start);
        const std::string_view part(version.data() + start,
            (end == std::string::npos ? version.size() : end) - start);
        if (part.empty() || part.size() > 5U ||
            !std::all_of(part.begin(), part.end(), [](const unsigned char c) { return std::isdigit(c) != 0; })) return false;
        ++parts;
        if (end == std::string::npos) break;
        start = end + 1U;
    }
    return parts == 3U;
}
[[nodiscard]] bool ReadStringArray(const nlohmann::json& json, const char* key,
                                   std::vector<std::string>& out, const std::size_t maximum) {
    if (!json.contains(key)) return true;
    if (!json[key].is_array() || json[key].size() > maximum) return false;
    std::set<std::string> seen;
    for (const auto& value : json[key]) {
        if (!value.is_string()) return false;
        std::string item = value.get<std::string>();
        if (!IsValidId(item) || !seen.insert(item).second) return false;
        out.push_back(std::move(item));
    }
    return true;
}
} // namespace

void EngineFeatureRegistry::Discover(const std::filesystem::path& root, const std::string_view platform) {
    m_features.clear();
    std::error_code error;
    if (!std::filesystem::is_directory(root, error) || error) return;
    std::vector<std::filesystem::path> manifests;
    std::filesystem::recursive_directory_iterator it(
        root, std::filesystem::directory_options::skip_permission_denied, error);
    const std::filesystem::recursive_directory_iterator end;
    while (it != end) {
        std::error_code entryError;
        if (it->is_symlink(entryError) && !entryError) it.disable_recursion_pending();
        else if (!entryError && it->is_regular_file(entryError) && !entryError &&
                 it->path().extension() == ".feature") manifests.push_back(it->path());
        it.increment(error);
        if (error) error.clear();
    }
    std::sort(manifests.begin(), manifests.end());
    for (const auto& path : manifests) {
        const std::uintmax_t size = std::filesystem::file_size(path, error);
        if (error || size == 0U || size > kMaximumFeatureManifestBytes) { error.clear(); continue; }
        nlohmann::json json;
        try {
            std::ifstream stream(path);
            json = nlohmann::json::parse(stream);
        } catch (const std::exception&) { continue; }
        if (!json.is_object()) continue;
        if (json.contains("schemaVersion") &&
            (!json["schemaVersion"].is_number_integer() || json["schemaVersion"].get<int>() != 1)) continue;
        if (!json.contains("id") || !json["id"].is_string() ||
            !json.contains("displayName") || !json["displayName"].is_string() ||
            !json.contains("version") || !json["version"].is_string()) continue;
        EngineFeatureInfo info;
        info.id = json["id"].get<std::string>();
        info.displayName = json["displayName"].get<std::string>();
        info.version = json["version"].get<std::string>();
        if (!IsValidId(info.id) || info.displayName.empty() || info.displayName.size() > 128U ||
            !IsValidVersion(info.version) || Find(info.id) != nullptr) continue;
        info.manifestPath = path;
        if (json.contains("description") && json["description"].is_string())
            info.description = json["description"].get<std::string>().substr(0U, 512U);
        if (json.contains("enabledByDefault") && json["enabledByDefault"].is_boolean())
            info.enabledByDefault = json["enabledByDefault"].get<bool>();
        if (json.contains("experimental") && json["experimental"].is_boolean())
            info.experimental = json["experimental"].get<bool>();
        if (!ReadStringArray(json, "dependencies", info.dependencies, 64U) ||
            !ReadStringArray(json, "requiredPlugins", info.requiredPlugins, 64U) ||
            !ReadStringArray(json, "platforms", info.platforms, 16U)) continue;
        info.enabled = !m_disabledExplicitly.contains(info.id) &&
            (info.enabledByDefault || m_enabledExplicitly.contains(info.id));
        if (!info.platforms.empty() &&
            std::find(info.platforms.begin(), info.platforms.end(), std::string(platform)) == info.platforms.end()) {
            info.state = EngineFeatureState::Unsupported;
            info.reason = "This feature does not target " + std::string(platform) + ".";
        }
        m_features.push_back(std::move(info));
    }
}
void EngineFeatureRegistry::SetEnabledIds(std::set<std::string> enabledIds) {
    m_enabledExplicitly = std::move(enabledIds);
    for (auto& feature : m_features)
        feature.enabled = !m_disabledExplicitly.contains(feature.id) &&
            (feature.enabledByDefault || m_enabledExplicitly.contains(feature.id));
}
void EngineFeatureRegistry::SetDisabledIds(std::set<std::string> disabledIds) {
    m_disabledExplicitly = std::move(disabledIds);
    for (auto& feature : m_features)
        feature.enabled = !m_disabledExplicitly.contains(feature.id) &&
            (feature.enabledByDefault || m_enabledExplicitly.contains(feature.id));
}
bool EngineFeatureRegistry::SetEnabled(const std::string_view id, const bool enabled) {
    for (auto& feature : m_features) {
        if (feature.id != id) continue;
        if (feature.state != EngineFeatureState::Available) return false;
        feature.enabled = enabled;
        if (enabled) {
            m_disabledExplicitly.erase(feature.id);
            if (!feature.enabledByDefault) m_enabledExplicitly.insert(feature.id);
            else m_enabledExplicitly.erase(feature.id);
        } else {
            m_enabledExplicitly.erase(feature.id);
            m_disabledExplicitly.insert(feature.id);
        }
        return true;
    }
    return false;
}
std::vector<std::string> EngineFeatureRegistry::PlanEnable(const std::string_view id) const {
    std::vector<std::string> order;
    if (Find(id) == nullptr) return order;
    std::set<std::string> visiting;
    bool valid = true;
    const auto visit = [&](const auto& self, const std::string& current) -> void {
        if (!valid) return;
        if (!visiting.insert(current).second) { valid = false; return; }
        const EngineFeatureInfo* feature = Find(current);
        if (feature == nullptr || feature->state != EngineFeatureState::Available) { valid = false; return; }
        for (const auto& dependency : feature->dependencies) self(self, dependency);
        visiting.erase(current);
        if (!feature->enabled && std::find(order.begin(), order.end(), current) == order.end())
            order.push_back(current);
    };
    visit(visit, std::string(id));
    return valid ? order : std::vector<std::string>{};
}
std::vector<std::string> EngineFeatureRegistry::PlanDisable(const std::string_view id) const {
    std::vector<std::string> order;
    if (Find(id) == nullptr) return order;
    std::set<std::string> visiting;
    const auto visit = [&](const auto& self, const std::string& current) -> void {
        if (!visiting.insert(current).second) return;
        for (const auto& feature : m_features) {
            if (feature.enabled &&
                std::find(feature.dependencies.begin(), feature.dependencies.end(), current) != feature.dependencies.end())
                self(self, feature.id);
        }
        if (const EngineFeatureInfo* feature = Find(current); feature != nullptr && feature->enabled)
            order.push_back(current);
    };
    visit(visit, std::string(id));
    return order;
}
const EngineFeatureInfo* EngineFeatureRegistry::Find(const std::string_view id) const noexcept {
    for (const auto& feature : m_features)
        if (feature.id == id) return &feature;
    return nullptr;
}
} // namespace AE::Core
