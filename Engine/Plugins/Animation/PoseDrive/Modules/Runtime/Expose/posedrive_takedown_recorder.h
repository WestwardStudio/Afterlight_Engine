// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_takedown_driver.h"
#include "posedrive_takedown_recording.h"

#include <memory>
#include <string>

namespace AE::PoseDrive {

// Writes a `TakedownRecording` while a takedown runs: it stands between the driver and the real world, passes every call
// through and notes the call with the answer. The recording is shared with the sessions, which add the frames and the
// interruptions and keep it with the session's result.

class RecordingWorld final : public CharacterWorld {
public:
    RecordingWorld(std::shared_ptr<CharacterWorld> inner, std::shared_ptr<TakedownRecording> recording);

    [[nodiscard]] bool PoseOf(const std::string& character, PlanarPose& pose) override;
    bool Place(const std::string& character, const PlanarPose& pose) override;
    bool PlayClip(const std::string& character, const std::string& clipId, double time, float rate, bool loop, float fadeSeconds) override;
    bool ReleaseClip(const std::string& character, float fadeSeconds) override;
    [[nodiscard]] bool ClipTime(const std::string& character, double& seconds) override;
    [[nodiscard]] bool CanRagdoll() const noexcept override;
    bool Ragdoll(const std::string& character, const Math::Vector3& worldImpulse, float blendSeconds) override;

    /// Adds an event the world did not see (a frame, an interruption); it is dropped once the recording is full.
    static void Note(TakedownRecording& recording, RecordedEvent event);

private:
    std::shared_ptr<CharacterWorld> m_inner;
    std::shared_ptr<TakedownRecording> m_recording;
};

/// A clip-length function that asks `inner` and keeps each answer in the recording.
[[nodiscard]] ClipDurationFn RecordClipDurations(ClipDurationFn inner, std::shared_ptr<TakedownRecording> recording);

} // namespace AE::PoseDrive
