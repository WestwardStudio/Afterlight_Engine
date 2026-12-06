// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_role_player.h"

#include "posedrive_config.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace AE::PoseDrive {

namespace {

constexpr double kActiveThreshold = 0.5;
constexpr double kMinimumRate = 0.25;
constexpr double kMaximumRate = 4.0;
constexpr float kMaximumSeconds = 10.0F;

[[nodiscard]] bool GoodParameters(const std::string& name) noexcept {
    return !name.empty() && name.size() <= kMaximumIdentifierBytes &&
           std::ranges::none_of(name, [](const char c) { return static_cast<unsigned char>(c) < 0x20U; });
}

} // namespace

std::string ValidateRoleSettings(const RoleSettings& settings, const InteractionLibrary& library, const ClipByName& clipOf) {
    if (!GoodParameters(settings.parameters)) {
        return "the number names (parameters) must be 1 to 64 characters without control characters";
    }
    if (!(settings.driftSeconds > 0.0F) || settings.driftSeconds > kMaximumSeconds) {
        return "drift must be above 0 and at most 10 seconds";
    }
    if (!(settings.fadeSeconds >= 0.0F) || settings.fadeSeconds > kMaximumSeconds) {
        return "fade must be from 0 to 10 seconds";
    }
    if (settings.set.empty()) {
        return "no interaction set is named";
    }
    const std::shared_ptr<const InteractionSet> set = library.Find(settings.set);
    if (set == nullptr) {
        return "the interaction set \"" + settings.set + "\" is not in the project";
    }
    const InteractionRole* role = FindRole(*set, settings.role);
    if (role == nullptr) {
        return "the interaction set \"" + settings.set + "\" has no role \"" + settings.role + "\"";
    }
    if (!clipOf || clipOf(role->clip) == 0U) {
        return "the clip \"" + role->clip + "\" of the role \"" + settings.role + "\" is not in the animation library";
    }
    return {};
}

RolePlayer::RolePlayer(RoleSettings settings, const ClipGuid clip) : m_settings(std::move(settings)), m_clip(clip) {}

std::optional<Playback> RolePlayer::Step(const RoleInput& input) {
    const auto number = [&](const char* suffix, double& value) {
        return input.numberParameter && input.numberParameter(m_settings.parameters + "." + suffix, value) && std::isfinite(value);
    };
    double active = 0.0;
    if (!number("active", active)) {
        m_active = false;
        m_note = "the graph has no number " + m_settings.parameters + ".active";
        return std::nullopt;
    }
    if (active < kActiveThreshold) {
        m_active = false;
        m_note = "the pair is not on";
        return std::nullopt;
    }
    m_active = true;
    double time = 0.0;
    m_hasTime = number("time", time);
    m_lastTime = m_hasTime ? std::max(time, 0.0) : 0.0;
    double rate = 1.0;
    if (number("rate", rate)) {
        m_rate = std::clamp(rate, kMinimumRate, kMaximumRate);
    } else {
        m_rate = 1.0;
    }
    const auto speed = static_cast<float>(m_rate);
    if (!input.playing || input.playingClip != m_clip) {
        m_sentRate = m_rate;
        m_note = "starting the clip at " + std::to_string(m_lastTime) + " s";
        return Playback{m_clip, m_lastTime, speed, false, m_settings.fadeSeconds};
    }
    if (m_hasTime && std::abs(input.playingTimeSeconds - m_lastTime) > static_cast<double>(m_settings.driftSeconds)) {
        m_sentRate = m_rate;
        m_note = "the clip drifted " + std::to_string(input.playingTimeSeconds - m_lastTime) + " s, put back";
        return Playback{m_clip, m_lastTime, speed, false, 0.0F};
    }
    if (std::abs(m_rate - m_sentRate) > 1.0e-3) {
        m_sentRate = m_rate;
        m_note = "the rate is now " + std::to_string(m_rate);
        return Playback{m_clip, input.playingTimeSeconds, speed, false, 0.0F};
    }
    m_note = "in step";
    return std::nullopt;
}

std::string RolePlayer::Explain() const {
    std::string text = "role " + m_settings.role + " of " + m_settings.set + ": ";
    text += m_active ? "on" : "off";
    text += ", " + (m_note.empty() ? std::string("not stepped yet") : m_note);
    return text;
}

} // namespace AE::PoseDrive
