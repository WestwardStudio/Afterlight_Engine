// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_takedown_driver.h"
#include "posedrive_takedown_recording.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace AE::PoseDrive {

// The takedowns that are running. The game starts one by naming a set, optionally a row, and the two characters; the
// sessions find the row (the best that fits where the characters stand, when none is named), run it through a
// `TakedownDriver` every frame, and keep what became of it for the game to ask. A character is in one takedown at a time.
// It knows nothing of the engine: the world, the sets and the clip lengths come in through `SessionDependencies`.

struct SessionDependencies final {
    /// A takedown set by id, or none.
    std::function<std::shared_ptr<const TakedownSet>(const std::string& setId)> findSet;
    ClipDurationFn clipDuration;
    std::shared_ptr<CharacterWorld> world;
    TakedownDriverOptions driver;
    /// Keep a `TakedownRecording` of every takedown (the last `kMaximumKept` stay with their results).
    bool record = true;
};

struct StartRequest final {
    std::string set;
    /// The row to play; empty: the best row that fits where the two characters stand now.
    std::string row;
    std::string attacker;
    std::string victim;
};

struct SessionStart final {
    /// 0 when it did not start.
    std::uint64_t id = 0U;
    std::string problem;
    /// The row that plays.
    std::string row;
};

struct SessionInfo final {
    std::uint64_t id = 0U;
    std::string set;
    std::string row;
    std::string attacker;
    std::string victim;
    FlowState state = FlowState::Approaching;
    std::string reason;
    bool finished = false;
    /// Characters the row wanted ragdolled that the world could not (see `DriverReport`).
    std::vector<std::string> ragdollUnavailable;
};

[[nodiscard]] const char* FlowStateName(FlowState state) noexcept;

class TakedownSessions final {
public:
    static constexpr std::size_t kMaximumActive = 16U;
    static constexpr std::size_t kMaximumKept = 32U;

    explicit TakedownSessions(SessionDependencies dependencies);

    [[nodiscard]] SessionStart Start(const StartRequest& request);
    /// False when no running takedown has that id.
    bool Interrupt(std::uint64_t id, const std::string& reason);
    /// A running takedown or one that ended (the last `kMaximumKept` are kept).
    [[nodiscard]] std::optional<SessionInfo> Info(std::uint64_t id) const;
    /// Advances every running takedown by `deltaSeconds`.
    void Update(double deltaSeconds);
    /// What a takedown saw and did, for replaying it (`ReplayTakedown`) or reading it (`ExplainTakedown`); none when recording
    /// is off or the takedown is gone.
    [[nodiscard]] std::shared_ptr<const TakedownRecording> Recording(std::uint64_t id) const;
    [[nodiscard]] std::size_t Active() const noexcept {
        return m_running.size();
    }
    /// Messages for the log that came up while updating (a refused clip, a ragdoll the world lacks), taken once.
    [[nodiscard]] std::vector<std::string> TakeNotices();

private:
    struct Running final {
        SessionInfo info;
        std::shared_ptr<TakedownDriver> driver;
        std::shared_ptr<TakedownRecording> recording;
    };
    void Keep(SessionInfo info);
    [[nodiscard]] bool InUse(const std::string& character) const;

    SessionDependencies m_deps;
    double m_now = 0.0;
    std::uint64_t m_next = 1U;
    std::map<std::uint64_t, Running> m_running;
    std::map<std::uint64_t, SessionInfo> m_kept;
    std::map<std::uint64_t, std::shared_ptr<const TakedownRecording>> m_recordings;
    std::vector<std::string> m_notices;
};

} // namespace AE::PoseDrive
