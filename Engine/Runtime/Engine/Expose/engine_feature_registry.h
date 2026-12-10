// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace AE::Core {

enum class EngineFeatureState : unsigned char { Available = 0, Unsupported, Failed };

struct EngineFeatureInfo final {
    std::string id;
    std::string displayName;
    std::string description;
    std::string version;
    std::filesystem::path manifestPath;
    std::vector<std::string> dependencies;
    std::vector<std::string> requiredPlugins;
    std::vector<std::string> platforms;
    bool enabledByDefault = true;
    bool experimental = false;
    bool enabled = true;
    EngineFeatureState state = EngineFeatureState::Available;
    std::string reason;
};

/// Discovers versioned .feature manifests and resolves feature dependency order.
/// Feature manifests describe engine capability packs; native code remains in engine modules or .plugin packages.
class EngineFeatureRegistry final {
public:
    void Discover(const std::filesystem::path& root, std::string_view platform);
    void SetEnabledIds(std::set<std::string> enabledIds);
    void SetDisabledIds(std::set<std::string> disabledIds);
    [[nodiscard]] bool SetEnabled(std::string_view id, bool enabled);
    [[nodiscard]] std::vector<std::string> PlanEnable(std::string_view id) const;
    [[nodiscard]] std::vector<std::string> PlanDisable(std::string_view id) const;
    [[nodiscard]] const EngineFeatureInfo* Find(std::string_view id) const noexcept;
    [[nodiscard]] const std::vector<EngineFeatureInfo>& Features() const noexcept { return m_features; }

private:
    std::vector<EngineFeatureInfo> m_features;
    std::set<std::string> m_enabledExplicitly;
    std::set<std::string> m_disabledExplicitly;
};

} // namespace AE::Core
