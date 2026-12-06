// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_takedown_flow.h"

#include <memory>
#include <string>
#include <vector>

namespace AE::PoseDrive {

// Runs a `TakedownFlow` against the characters of a world: every frame it reads where the two characters stand and where
// their clips are, asks the flow what to do, and does it through the world: moves the attacker into place, plays each
// character's clip of the row and puts its root where the row says, and at the end lets the characters go the way the row
// says. The characters need no animation of their own for this: the clips come from the row. The world is an interface
// (the plugin implements it over `ae.character.v1`; tests with a fake), so the driver knows nothing of the engine.

/// What the driver asks of the world. A character is named as the caller named it to `Start`.
class CharacterWorld {
public:
    virtual ~CharacterWorld() = default;
    /// Where the character stands; false when it is gone.
    [[nodiscard]] virtual bool PoseOf(const std::string& character, PlanarPose& pose) = 0;
    /// Puts the character there (a teleport on the ground; its height is kept).
    virtual bool Place(const std::string& character, const PlanarPose& pose) = 0;
    /// Plays the clip the row names (by its id) from `time` at `rate`, mixed in over `fadeSeconds`; the same clip again is a
    /// seek. False when the clip cannot be played on the character.
    virtual bool PlayClip(const std::string& character, const std::string& clipId, double time, float rate, bool loop, float fadeSeconds) = 0;
    /// Fades the played clip out over `fadeSeconds`, back to what the character's graph shows.
    virtual bool ReleaseClip(const std::string& character, float fadeSeconds) = 0;
    /// Where in its played clip the character is now; false when none plays.
    [[nodiscard]] virtual bool ClipTime(const std::string& character, double& seconds) = 0;
    /// Whether the world can hand a character to a ragdoll.
    [[nodiscard]] virtual bool CanRagdoll() const noexcept = 0;
    /// Hands the character to the ragdoll with a push in the world (metres per second), blending over `blendSeconds`.
    virtual bool Ragdoll(const std::string& character, const Math::Vector3& worldImpulse, float blendSeconds) = 0;
};

struct TakedownDriverOptions final {
    TakedownFlowOptions flow;
    /// The mix-in time when a character's clip starts.
    float startFadeSeconds = 0.15F;
};

/// What one `Update` found.
struct DriverReport final {
    FlowState state = FlowState::Approaching;
    /// Why it ended early (empty while it runs or when every clip played).
    std::string reason;
    /// The takedown is over and both characters have been handed over.
    bool finished = false;
    /// Characters the row wanted ragdolled when the world cannot: they were released to their graph instead.
    std::vector<std::string> ragdollUnavailable;
    /// Things the world refused (a clip it could not play, a character it could not place), each once, for the log.
    std::vector<std::string> refused;
};

class TakedownDriver final {
public:
    struct Started;

    /// Starts the row `row` of `set` between two characters of the world. The problem is empty when it started.
    [[nodiscard]] static Started Start(std::shared_ptr<const TakedownSet> set, std::size_t row, const std::string& attacker, const std::string& victim,
                                       const ClipDurationFn& clipDuration, std::shared_ptr<CharacterWorld> world, double now,
                                       const TakedownDriverOptions& options = {});

    /// One frame: reads the world, asks the flow, acts. After the end it does nothing and reports the same.
    [[nodiscard]] DriverReport Update(double now);
    /// Ends the takedown now; the next `Update` hands the characters over as the row's `interrupted` says.
    void Interrupt(std::string reason);
    [[nodiscard]] bool Finished() const noexcept {
        return m_finished;
    }
    [[nodiscard]] FlowState State() const noexcept {
        return m_flow->State();
    }

private:
    TakedownDriver() = default;
    void Act(const CharacterDirective& directive, DriverReport& report);
    void Refuse(DriverReport& report, std::string what);

    std::shared_ptr<TakedownFlow> m_flow;
    std::shared_ptr<CharacterWorld> m_world;
    TakedownDriverOptions m_options;
    std::string m_attacker;
    std::string m_victim;
    /// The rate last given to each character's clip, so a change is sent once.
    float m_attackerRate = 1.0F;
    float m_victimRate = 1.0F;
    bool m_finished = false;
    DriverReport m_final;
    std::vector<std::string> m_refused;
};

struct TakedownDriver::Started final {
    std::shared_ptr<TakedownDriver> driver;
    std::string problem;
};

} // namespace AE::PoseDrive
