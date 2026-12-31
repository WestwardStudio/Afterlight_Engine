// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include "asset_handle.h"
#include "asset_resident_size.h"

#include <algorithm>
#include <unordered_map>

namespace AE::Asset {

/// Main-thread playback pins. The manager owns all data, async jobs and budget accounting.
/// A frame includes every preceding physics substep. No release during graph evaluation.
class AnimationPlaybackCache final {
public:
    const AnimationClipAsset* Resolve(AssetGuid guid, IAssetManager& manager, IAssetDatabase& db) {
        if (guid == kInvalidAssetGuid) return nullptr;
        auto it = m_pins.find(guid.value);
        if (it == m_pins.end()) {
            it = m_pins.emplace(guid.value, Pin{manager.Load<AnimationClipAsset>(guid, db)}).first;
        }
        Pin& pin = it->second;
        pin.used = m_frame;
        const auto* value = pin.handle.TryGet();
        if (!value && m_frame >= pin.retry && pin.handle.HasFailed()) {
            // Leave bad files to hot reload. Retry an admission failure only after idle
            // handles have had a chance to leave the manager.
            if (pin.handle.GetFailureReason().starts_with("asset resident memory budget exceeded")) {
                if (pin.retry != 0) manager.Reload(guid, db);
                pin.retry = m_frame + kIdleFrames + 1;
            } else {
                pin.retry = m_frame + 120;
            }
        }
        return value;
    }

    void Keep(AssetGuid guid) {
        if (auto it = m_pins.find(guid.value); it != m_pins.end()) it->second.used = m_frame;
    }

    void EndFrame() {
        // Bound the warm set independently of active clips. Never evict a sampled or
        // blending clip just to hit a cache target.
        std::size_t idleBytes = 0;
        std::erase_if(m_pins, [&](const auto& pair) {
            const auto& pin = pair.second;
            if (pin.used == m_frame) return false;
            if (m_frame - pin.used > kIdleFrames) return true;
            if (const auto* clip = pin.handle.TryGet()) {
                const auto bytes = AssetResidentBytes(*clip);
                if (bytes > kIdleBytes - idleBytes) return true;
                idleBytes += bytes;
            }
            return false;
        });
        ++m_frame;
    }

    void Clear() { m_pins.clear(); }

private:
    static constexpr std::size_t kIdleBytes = 16 * 1024 * 1024;
    static constexpr std::uint64_t kIdleFrames = 30;
    struct Pin {
        AssetHandle<AnimationClipAsset> handle;
        std::uint64_t used = 0;
        std::uint64_t retry = 0;
    };
    std::unordered_map<std::uint64_t, Pin> m_pins;
    std::uint64_t m_frame = 1;
};

} // namespace AE::Asset
