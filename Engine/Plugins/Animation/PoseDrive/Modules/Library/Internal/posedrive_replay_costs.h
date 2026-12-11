// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include "posedrive_pose_search_node.h"

#include <cmath>
#include <optional>

namespace AE::PoseDrive {

[[nodiscard]] inline std::optional<float> CapturedReplayCost(const float cost) {
    return std::isfinite(cost) && cost >= 0.0F ? std::optional<float>{cost} : std::nullopt;
}

[[nodiscard]] inline bool SameCapturedReplayRow(const PoseSearchTraceRow& a, const PoseSearchTraceRow& b) {
    return a.row >= 0 && a.clip != 0U && a.row == b.row && a.clip == b.clip;
}

/// The trace only records two scored rows. Do not assign either score to a different selected pose.
[[nodiscard]] inline std::optional<float> SelectedReplayCost(const PoseSearchTraceFrame& frame) {
    const auto current = SameCapturedReplayRow(frame.selected, frame.continuing)
        ? CapturedReplayCost(frame.continuingCost) : std::nullopt;
    const auto candidate = SameCapturedReplayRow(frame.selected, frame.candidate)
        ? CapturedReplayCost(frame.candidateCost) : std::nullopt;
    if (current && candidate && *current != *candidate) return std::nullopt;
    return current ? current : candidate;
}

/// Best candidate minus the continuing pose. Negative favors the candidate; missing is not a zero cost.
[[nodiscard]] inline std::optional<float> ReplayCostDelta(const float best, const float current) {
    if (!CapturedReplayCost(best) || !CapturedReplayCost(current)) return std::nullopt;
    return best - current;
}

struct ReplayChannelGap final {
    std::size_t channelIndex;
    float delta;
};

[[nodiscard]] inline std::optional<ReplayChannelGap> LargestReplayChannelGap(const PoseSearchTraceFrame& frame) {
    std::optional<ReplayChannelGap> result;
    for (std::size_t i = 0U; i < frame.channelCosts.size(); ++i) {
        const auto& cost = frame.channelCosts[i];
        const auto delta = ReplayCostDelta(cost.candidate, cost.continuing);
        if (delta && *delta != 0.0F && (!result || std::abs(*delta) > std::abs(result->delta))) {
            result = ReplayChannelGap{i, *delta};
        }
    }
    return result;
}

} // namespace AE::PoseDrive
