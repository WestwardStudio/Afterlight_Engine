// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_clip.h"
#include "posedrive_schema.h"

#include <cstdint>
#include <string>
#include <vector>

namespace AE::PoseDrive {

// What a clip says about time besides its pose: its markers (the engine's animation events) and its curves. The
// builder turns them into one value per sample for the time-to-marker and curve-value channels.

/// Seconds from `timeSeconds` to the first marker named `id` at or after it. A looping clip wraps past its end to the
/// markers of the next pass. Negative when there is none.
[[nodiscard]] double SecondsToMarker(const std::vector<ClipMarker>& markers, const std::string& id, double timeSeconds,
                                     bool looping, double duration) noexcept;

/// False with `problem` when the curve is empty, has a non-finite key or has keys that are not in strictly increasing
/// time order.
[[nodiscard]] bool ValidateCurve(const ClipCurve& curve, std::string& problem);

/// The curve's value at `timeSeconds`: linear between keys, held at the first and last key. A looping clip wraps the
/// time first. The curve must have passed `ValidateCurve`.
[[nodiscard]] float CurveValueAt(const ClipCurve& curve, double timeSeconds, bool looping, double duration) noexcept;

/// The per-sample series the schema's marker and curve blocks read: `count * compiled.signals.size()` values, the
/// series of one sample together. Sample `i` is at `i / sampleRate * speed` seconds in the clip. A time-to-marker value
/// is the clip's seconds to the marker divided by `speed` (a time-warped copy's own time), capped at the channel's
/// horizon and divided by it. False with `problem` when a curve the schema names is missing or invalid.
[[nodiscard]] bool ComputeSignals(const PoseClip& clip, const CompiledSchema& compiled, float sampleRate, bool looping,
                                  std::uint32_t count, double speed, std::vector<float>& out, std::string& problem);

} // namespace AE::PoseDrive
