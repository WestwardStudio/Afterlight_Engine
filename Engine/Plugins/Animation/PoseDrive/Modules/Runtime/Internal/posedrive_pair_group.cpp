// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_pair_group.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace AE::PoseDrive {

PlanarPose AnchorBetween(const PlanarPose& leader, const PlanarPose& partner) noexcept {
    PlanarPose anchor;
    anchor.position = Math::Vector3{(leader.position.x + partner.position.x) * 0.5F, (leader.position.y + partner.position.y) * 0.5F,
                                    (leader.position.z + partner.position.z) * 0.5F};
    const float dx = partner.position.x - leader.position.x;
    const float dz = partner.position.z - leader.position.z;
    anchor.yaw = (dx * dx + dz * dz) > 1.0e-12F ? std::atan2(dx, dz) : leader.yaw;
    return anchor;
}

PairGroup::Started PairGroup::Start(std::shared_ptr<const InteractionSet> set, std::vector<GroupMember> members,
                                    const PlanarPose& worldAnchor, const double startTime) {
    Started out;
    if (set == nullptr) {
        out.problem = "there is no interaction set";
        return out;
    }
    if (std::string problem = ValidateInteractionSet(*set); !problem.empty()) {
        out.problem = "the set cannot be used: " + problem;
        return out;
    }
    if (!Math::IsFinite(worldAnchor.position) || !std::isfinite(worldAnchor.yaw) || !std::isfinite(startTime)) {
        out.problem = "the anchor and the start time must be finite";
        return out;
    }
    for (std::size_t i = 0U; i < members.size(); ++i) {
        const GroupMember& member = members[i];
        if (FindRole(*set, member.role) == nullptr) {
            out.problem = "the set has no role \"" + member.role + "\"";
            return out;
        }
        if (member.character.empty()) {
            out.problem = "the role \"" + member.role + "\" has no character";
            return out;
        }
        if (!std::isfinite(member.duration) || member.duration <= 0.0) {
            out.problem = "the clip of the role \"" + member.role + "\" needs a duration above 0";
            return out;
        }
        for (std::size_t j = 0U; j < i; ++j) {
            if (members[j].role == member.role) {
                out.problem = "the role \"" + member.role + "\" is given twice";
                return out;
            }
            if (members[j].character == member.character) {
                out.problem = "the character \"" + member.character + "\" plays two roles";
                return out;
            }
        }
    }
    for (const InteractionRole& role : set->roles) {
        if (std::ranges::none_of(members, [&](const GroupMember& m) { return m.role == role.id; })) {
            out.problem = "the role \"" + role.id + "\" has no character";
            return out;
        }
    }

    auto group = std::shared_ptr<PairGroup>(new PairGroup());
    group->m_set = std::move(set);
    group->m_members = std::move(members);
    group->m_anchor = worldAnchor;
    group->m_start = startTime;
    const InteractionSet& data = *group->m_set;
    for (const GroupMember& member : group->m_members) {
        group->m_duration = std::max(group->m_duration, member.duration);
    }
    for (const InteractionRole& role : data.roles) {
        Slot slot;
        slot.role = role.id;
        slot.base = PlaceByAnchor(worldAnchor, role.anchor);
        group->m_slots.push_back(std::move(slot));
    }

    // The followers meet the leader: for each, the planar pose that carries its linked contacts best onto the leader's.
    const InteractionRole& leader = LeaderOf(data);
    const Slot* const leaderSlot = group->FindSlot(leader.id);
    for (Slot& slot : group->m_slots) {
        if (slot.role == leader.id) {
            continue;
        }
        const InteractionRole* const role = FindRole(data, slot.role);
        std::vector<ContactPair> pairs;
        for (const ContactLink& link : data.links) {
            const bool fromHere = link.fromRole == slot.role;
            const bool toHere = link.toRole == slot.role;
            if (!fromHere && !toHere) {
                continue;
            }
            const std::string& otherRole = fromHere ? link.toRole : link.fromRole;
            if (otherRole != leader.id) {
                if (!fromHere) {
                    continue; // said once, from the side the link starts on
                }
                group->m_uncorrected.push_back("the link " + link.fromRole + "." + link.fromContact + " to " + link.toRole + "." + link.toContact +
                                               " is between two followers; only links to the leader \"" + leader.id + "\" are brought together");
                continue;
            }
            const InteractionContact* const mine = FindContact(*role, fromHere ? link.fromContact : link.toContact);
            const InteractionContact* const theirs = FindContact(leader, fromHere ? link.toContact : link.fromContact);
            pairs.push_back(ContactPair{TransformPoint(slot.base, mine->position), TransformPoint(leaderSlot->base, theirs->position), link.weight});
        }
        if (pairs.empty()) {
            continue;
        }
        const ContactFit fit = FitContacts(pairs);
        if (!fit.ok) {
            continue;
        }
        slot.correction = CorrectionBetween(slot.base, Compose(fit.pose, slot.base));
        slot.residual = fit.residual;
    }
    out.group = std::move(group);
    return out;
}

const PairGroup::Slot* PairGroup::FindSlot(const std::string_view role) const noexcept {
    const auto found = std::ranges::find_if(m_slots, [&](const Slot& slot) { return slot.role == role; });
    return found == m_slots.end() ? nullptr : &*found;
}

const GroupMember* PairGroup::MemberOfRole(const std::string_view role) const noexcept {
    const auto found = std::ranges::find_if(m_members, [&](const GroupMember& m) { return m.role == role; });
    return found == m_members.end() ? nullptr : &*found;
}

const GroupMember* PairGroup::MemberOfCharacter(const std::string_view character) const noexcept {
    const auto found = std::ranges::find_if(m_members, [&](const GroupMember& m) { return m.character == character; });
    return found == m_members.end() ? nullptr : &*found;
}

double PairGroup::Elapsed(const double now) const noexcept {
    return std::isfinite(now) ? std::max(0.0, now - m_start) : 0.0;
}

float PairGroup::Progress(const std::string_view role, const double now) const noexcept {
    const GroupMember* const member = MemberOfRole(role);
    if (member == nullptr) {
        return 0.0F;
    }
    return static_cast<float>(std::clamp(Elapsed(now) / member->duration, 0.0, 1.0));
}

bool PairGroup::Finished(const double now) const noexcept {
    return std::isfinite(now) && Elapsed(now) >= m_duration;
}

PlanarPose PairGroup::BasePlacement(const std::string_view role) const noexcept {
    const Slot* const slot = FindSlot(role);
    return slot == nullptr ? PlanarPose{} : slot->base;
}

PlanarPose PairGroup::Placement(const std::string_view role, const double now) const noexcept {
    const Slot* const slot = FindSlot(role);
    if (slot == nullptr) {
        return PlanarPose{};
    }
    const float weight = CorrectionWeight(Progress(role, now), m_set->correction.from, m_set->correction.to);
    return ApplyCorrection(slot->base, slot->correction, weight);
}

float PairGroup::Residual(const std::string_view role) const noexcept {
    const Slot* const slot = FindSlot(role);
    return slot == nullptr ? 0.0F : slot->residual;
}

} // namespace AE::PoseDrive
