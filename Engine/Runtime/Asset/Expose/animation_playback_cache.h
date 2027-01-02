// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include "asset_handle.h"
#include "asset_resident_size.h"

#include <algorithm>
#include <unordered_map>
#include <vector>

namespace AE::Asset {

/// Main-thread playback pins. The manager owns all data, async jobs and budget accounting.
/// A frame includes every preceding physics substep. No release during graph evaluation.
class AnimationPlaybackCache final {
public:
    struct WarmPolicy final {
        std::size_t bytes = 16 * 1024 * 1024;
        std::size_t entries = 64;
        std::uint64_t frames = 30;
    };

    AnimationPlaybackCache() = default;
    explicit AnimationPlaybackCache(WarmPolicy policy) : m_policy(policy) {}
    void SetWarmPolicy(WarmPolicy policy) { m_policy = policy; }

    const AnimationClipAsset* Resolve(AssetGuid guid, IAssetManager& manager, IAssetDatabase& db) {
        if (guid == kInvalidAssetGuid) return nullptr;
        auto it = m_pins.find(guid.value);
        if (it == m_pins.end()) {
            it = m_pins.emplace(guid.value, Pin{manager.Load<AnimationClipAsset>(guid, db)}).first;
        }
        Pin& pin = it->second;
        pin.used = m_frame;
        const auto* value = pin.handle.TryGet();
        if (value) {
            pin.retry = 0;
            pin.reclaimBeforeRetry = false;
        } else if (m_frame >= pin.retry && pin.handle.HasFailed()) {
            // A finite global asset budget can reject a clip even though our warm
            // cache is below its own byte target. First give idle handles back to
            // the manager at this frame boundary, then retry asynchronously.
            if (pin.handle.GetFailureReason().starts_with("asset resident memory budget exceeded")) {
                if (!pin.reclaimBeforeRetry) {
                    m_pressure = true;
                    pin.reclaimBeforeRetry = true;
                    pin.retry = m_frame + 1;
                } else {
                    manager.Reload(guid, db);
                    pin.reclaimBeforeRetry = false;
                    pin.retry = m_frame + 30;
                }
            } else {
                pin.retry = m_frame + 120;
            }
        }
        return value;
    }

    void Keep(AssetGuid guid) {
        if (auto it = m_pins.find(guid.value); it != m_pins.end()) it->second.used = m_frame;
    }

    /// A referenced authored clip is a better *warm* candidate than an unrelated
    /// old clip. This never loads a clip, refreshes its age, or exempts it from
    /// the entry/byte/pressure limits. Only Resolve/Keep protects actual playback.
    void PreferWarm(AssetGuid guid) {
        if (auto it = m_pins.find(guid.value); it != m_pins.end())
            it->second.preferredFrame = m_frame;
    }

    void EndFrame() {
        // Required clips (including all physics samples and both sides of an
        // active blend) win over the soft warm target. Never erase them here.
        // Idle in-flight hints may stay warm, but consume an entry until ready.
        m_idle.clear();
        for (auto it = m_pins.begin(); it != m_pins.end();) {
            const auto& pin = it->second;
            if (pin.used == m_frame) { ++it; continue; }
            if (m_pressure || m_frame - pin.used > m_policy.frames || pin.handle.HasFailed()) {
                it = m_pins.erase(it);
                continue;
            }
            const auto* clip = pin.handle.TryGet();
            m_idle.push_back({it->first, pin.used, clip ? AssetResidentBytes(*clip) : 0,
                              pin.preferredFrame == m_frame});
            ++it;
        }
        // Prefer recently sampled authored references, then the newest likely return path, not unordered-map iteration
        // order. Stable GUID tie-breaking makes same-frame decisions reproducible.
        std::sort(m_idle.begin(), m_idle.end(), [](const IdlePin& a, const IdlePin& b) {
            if (a.preferred != b.preferred) return a.preferred;
            return a.used != b.used ? a.used > b.used : a.guid < b.guid;
        });
        std::size_t idleBytes = 0, idleEntries = 0;
        for (const auto& pin : m_idle) {
            if (idleEntries >= m_policy.entries || pin.bytes > m_policy.bytes - idleBytes) {
                m_pins.erase(pin.guid);
            } else {
                idleBytes += pin.bytes;
                ++idleEntries;
            }
        }
        m_pressure = false;
        ++m_frame;
    }

    void Clear() { m_pins.clear(); m_idle.clear(); m_pressure = false; }

private:
    struct Pin {
        AssetHandle<AnimationClipAsset> handle;
        std::uint64_t used = 0;
        std::uint64_t retry = 0;
        bool reclaimBeforeRetry = false;
        std::uint64_t preferredFrame = 0;
    };
    struct IdlePin { std::uint64_t guid, used; std::size_t bytes; bool preferred; };
    WarmPolicy m_policy{};
    std::unordered_map<std::uint64_t, Pin> m_pins;
    std::vector<IdlePin> m_idle;
    std::uint64_t m_frame = 1;
    bool m_pressure = false;
};

} // namespace AE::Asset
