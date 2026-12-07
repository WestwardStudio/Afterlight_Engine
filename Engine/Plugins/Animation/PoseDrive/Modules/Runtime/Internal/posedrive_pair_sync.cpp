// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_pair_sync.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace AE::PoseDrive {

PairSync::PairSync(std::shared_ptr<const PairGroup> group, const PairSyncOptions& options) : m_group(std::move(group)), m_options(options) {
    m_options.catchUpSeconds = std::max(m_options.catchUpSeconds, 0.01F);
    m_options.maxRateChange = std::clamp(m_options.maxRateChange, 0.0F, 0.9F);
    m_options.jumpLag = std::max(m_options.jumpLag, 0.0);
    m_options.exitBlend = std::max(m_options.exitBlend, 0.0F);
    m_options.breakDistance = std::max(m_options.breakDistance, 0.0F);
}

void PairSync::ReportClipTime(const std::string_view role, const double clipTime) {
    if (m_group->MemberOfRole(role) != nullptr && std::isfinite(clipTime)) {
        m_clipTimes[std::string(role)] = std::max(clipTime, 0.0);
    }
}

void PairSync::ReportPose(const std::string_view role, const PlanarPose& pose) {
    if (m_group->MemberOfRole(role) != nullptr && Math::IsFinite(pose.position) && std::isfinite(pose.yaw)) {
        m_poses[std::string(role)] = pose;
    }
}

void PairSync::ReportLost(const std::string_view role) {
    if (m_state == PairState::Running && m_group->MemberOfRole(role) != nullptr) {
        m_state = PairState::Interrupted;
        m_reason = "the character of the role \"" + std::string(role) + "\" is gone";
    }
}

void PairSync::Interrupt(std::string reason) {
    if (m_state == PairState::Running) {
        m_state = PairState::Interrupted;
        m_reason = reason.empty() ? "interrupted" : std::move(reason);
    }
}

std::vector<RoleDirective> PairSync::Release(const double now) const {
    std::vector<RoleDirective> directives;
    for (const GroupMember& member : m_group->Members()) {
        RoleDirective directive;
        directive.role = member.role;
        directive.character = member.character;
        const auto reported = m_clipTimes.find(member.role);
        directive.clipTime = reported != m_clipTimes.end() ? reported->second : std::min(m_group->Elapsed(now), member.duration);
        directive.release = true;
        directive.blend = m_state == PairState::Finished ? 0.0F : m_options.exitBlend;
        directive.placement = m_group->Placement(member.role, now);
        directives.push_back(std::move(directive));
    }
    return directives;
}

SyncStep PairSync::Step(const double now) {
    SyncStep step;
    if (m_state == PairState::Running && m_options.breakDistance > 0.0F) {
        for (const GroupMember& member : m_group->Members()) {
            const auto pose = m_poses.find(member.role);
            if (pose == m_poses.end()) {
                continue;
            }
            const PoseGap gap = Gap(pose->second, m_group->Placement(member.role, now));
            if (gap.ground > m_options.breakDistance) {
                m_state = PairState::Interrupted;
                m_reason = "the character of the role \"" + member.role + "\" was pushed " + std::to_string(gap.ground).substr(0, 4) + " m from its place";
                break;
            }
        }
    }
    if (m_state == PairState::Running && m_group->Finished(now)) {
        m_state = PairState::Finished;
    }
    step.state = m_state;
    step.reason = m_reason;
    if (m_state != PairState::Running) {
        if (!m_released) {
            m_released = true;
            step.roles = Release(now);
        }
        return step;
    }

    // The leader's clip is the clock; with no report from it, the pair's own.
    const GroupMember* const leader = m_group->MemberOfRole(LeaderOf(m_group->Set()).id);
    const auto leaderReported = m_clipTimes.find(leader->role);
    const double reference = leaderReported != m_clipTimes.end() ? leaderReported->second : m_group->Elapsed(now);
    for (const GroupMember& member : m_group->Members()) {
        RoleDirective directive;
        directive.role = member.role;
        directive.character = member.character;
        directive.placement = m_group->Placement(member.role, now);
        directive.clipTime = std::min(reference, member.duration);
        const auto reported = m_clipTimes.find(member.role);
        if (member.role != leader->role && reported != m_clipTimes.end()) {
            const double lag = directive.clipTime - reported->second;
            if (std::fabs(lag) > m_options.jumpLag) {
                directive.seek = true;
            } else {
                const double change = std::clamp(lag / m_options.catchUpSeconds, -static_cast<double>(m_options.maxRateChange),
                                                 static_cast<double>(m_options.maxRateChange));
                directive.rate = static_cast<float>(1.0 + change);
            }
        }
        step.roles.push_back(std::move(directive));
    }
    return step;
}

} // namespace AE::PoseDrive
