// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_pair_math.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace AE::PoseDrive {

// What a takedown saw and did, call by call, so a bug seen in a game can be played again anywhere: every question the
// driver asked its world (where a character stands, where its clip is) with the answer it got, every order it gave
// (place, play, release, ragdoll) with the answer, and the frames between. Nothing of the engine is in it, so a recording
// replays with a fake world (`ReplayTakedown`) and finds the first call where today's code differs from the recorded run.

enum class RecordedCall : std::uint8_t {
    /// A frame of the sessions' clock: `time` is its length in seconds.
    Tick,
    PoseOf,
    Place,
    PlayClip,
    ReleaseClip,
    ClipTime,
    CanRagdoll,
    Ragdoll,
    /// The game interrupted: the reason is in `clip`.
    Interrupt,
};

[[nodiscard]] const char* RecordedCallName(RecordedCall call) noexcept;

struct RecordedEvent final {
    RecordedCall call = RecordedCall::Tick;
    std::string character;
    std::string clip;
    /// The pose answered (`PoseOf`) or ordered (`Place`).
    PlanarPose pose;
    /// The push of a `Ragdoll`.
    Math::Vector3 impulse;
    /// A `Tick`'s length, a `PlayClip`'s start time, a `ClipTime`'s answer, a `Ragdoll`'s blend.
    double time = 0.0;
    float rate = 1.0F;
    /// A fade of `PlayClip` and `ReleaseClip`.
    float fade = 0.0F;
    bool loop = false;
    /// What the world answered.
    bool result = false;
    [[nodiscard]] bool operator==(const RecordedEvent&) const noexcept = default;
};

/// What the host said of a clip's length when asked (`known` false: it did not know the clip).
struct RecordedDuration final {
    double seconds = 0.0;
    bool known = false;
    [[nodiscard]] bool operator==(const RecordedDuration&) const noexcept = default;
};

struct TakedownRecording final {
    static constexpr std::size_t kMaximumEvents = 8000U;
    static constexpr std::size_t kMaximumBytes = 900U * 1024U;

    std::string set;
    /// The row that played (the one the search chose, when the game named none).
    std::string row;
    std::string attacker;
    std::string victim;
    /// The sessions' clock when it started, so a replay times everything as the game did.
    double startClock = 0.0;
    std::map<std::string, RecordedDuration> durations;
    std::vector<RecordedEvent> events;
    /// The takedown made more calls than `kMaximumEvents`: the rest was not kept and the recording cannot be replayed.
    bool truncated = false;
    [[nodiscard]] bool operator==(const TakedownRecording&) const noexcept = default;
};

/// The recording as JSON text (arrays per event, to stay small). Numbers that are not finite are written as null, which
/// `ParseTakedownRecording` refuses.
[[nodiscard]] std::string WriteTakedownRecordingJson(const TakedownRecording& recording);

struct RecordingParse final {
    bool ok = false;
    std::string message;
};

/// Strict: unknown calls, wrong shapes, non-finite numbers, too many events or too large a text are errors; `out` is left
/// alone on an error.
[[nodiscard]] RecordingParse ParseTakedownRecording(std::string_view jsonText, TakedownRecording& out);

} // namespace AE::PoseDrive
