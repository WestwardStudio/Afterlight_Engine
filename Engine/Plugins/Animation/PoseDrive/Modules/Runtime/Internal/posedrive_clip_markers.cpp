// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_clip_markers.h"

#include <algorithm>
#include <cmath>

namespace AE::PoseDrive {

double SecondsToMarker(const std::vector<ClipMarker>& markers, const std::string& id, const double timeSeconds,
                       const bool looping, const double duration) noexcept {
    double best = -1.0;
    for (const ClipMarker& marker : markers) {
        if (marker.id != id || !std::isfinite(marker.timeSeconds)) {
            continue;
        }
        double ahead = marker.timeSeconds - timeSeconds;
        if (ahead < 0.0 && looping && duration > 0.0) {
            // The same marker on the next pass.
            ahead += duration * std::ceil(-ahead / duration);
            if (ahead >= duration) {
                ahead -= duration;
            }
        }
        if (ahead >= 0.0 && (best < 0.0 || ahead < best)) {
            best = ahead;
        }
    }
    return best;
}

bool ValidateCurve(const ClipCurve& curve, std::string& problem) {
    if (curve.keys.empty()) {
        problem = "The curve \"" + curve.name + "\" has no keys.";
        return false;
    }
    for (std::size_t i = 0U; i < curve.keys.size(); ++i) {
        const CurveKey& key = curve.keys[i];
        if (!std::isfinite(key.timeSeconds) || !std::isfinite(key.value)) {
            problem = "The curve \"" + curve.name + "\" has a key that is not finite.";
            return false;
        }
        if (i > 0U && key.timeSeconds <= curve.keys[i - 1U].timeSeconds) {
            problem = "The keys of the curve \"" + curve.name + "\" are not in increasing time order.";
            return false;
        }
    }
    problem.clear();
    return true;
}

float CurveValueAt(const ClipCurve& curve, double timeSeconds, const bool looping, const double duration) noexcept {
    if (looping && duration > 0.0) {
        timeSeconds = std::fmod(std::fmod(timeSeconds, duration) + duration, duration);
    }
    const std::vector<CurveKey>& keys = curve.keys;
    if (timeSeconds <= keys.front().timeSeconds) {
        return keys.front().value;
    }
    if (timeSeconds >= keys.back().timeSeconds) {
        return keys.back().value;
    }
    const auto upper = std::upper_bound(keys.begin(), keys.end(), timeSeconds,
                                        [](const double time, const CurveKey& key) { return time < key.timeSeconds; });
    const CurveKey& after = *upper;
    const CurveKey& before = *(upper - 1);
    const double fraction = (timeSeconds - before.timeSeconds) / (after.timeSeconds - before.timeSeconds);
    return static_cast<float>(static_cast<double>(before.value) + (static_cast<double>(after.value) - before.value) * fraction);
}

bool ComputeSignals(const PoseClip& clip, const CompiledSchema& compiled, const float sampleRate, const bool looping,
                    const std::uint32_t count, const double speed, std::vector<float>& out, std::string& problem) {
    out.clear();
    const std::size_t signalCount = compiled.signals.size();
    if (signalCount == 0U) {
        return true;
    }
    // Find and check each curve once.
    std::vector<const ClipCurve*> curves(signalCount, nullptr);
    for (std::size_t s = 0U; s < signalCount; ++s) {
        const SignalSpec& spec = compiled.signals[s];
        if (spec.kind != ChannelKind::CurveValue) {
            continue;
        }
        const auto found = std::find_if(clip.Curves().begin(), clip.Curves().end(),
                                        [&](const ClipCurve& curve) { return curve.name == spec.name; });
        if (found == clip.Curves().end()) {
            problem = "The clip has no curve named \"" + spec.name + "\".";
            return false;
        }
        if (!ValidateCurve(*found, problem)) {
            return false;
        }
        curves[s] = &*found;
    }
    const double duration = clip.Duration();
    out.reserve(static_cast<std::size_t>(count) * signalCount);
    for (std::uint32_t i = 0U; i < count; ++i) {
        const double time = static_cast<double>(i) / static_cast<double>(sampleRate) * speed;
        for (std::size_t s = 0U; s < signalCount; ++s) {
            const SignalSpec& spec = compiled.signals[s];
            if (spec.kind == ChannelKind::CurveValue) {
                out.push_back(CurveValueAt(*curves[s], time, looping, duration));
            } else {
                const double seconds = SecondsToMarker(clip.Markers(), spec.name, time, looping, duration);
                const double own = seconds / speed;
                out.push_back(seconds < 0.0 ? 1.0F : static_cast<float>(std::min(own, static_cast<double>(spec.horizon)) / spec.horizon));
            }
        }
    }
    return true;
}

} // namespace AE::PoseDrive
