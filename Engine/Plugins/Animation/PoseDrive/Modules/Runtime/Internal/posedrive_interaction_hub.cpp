// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_interaction_hub.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace AE::PoseDrive {

namespace {

[[nodiscard]] float Straight(const PlanarPose& a, const PlanarPose& b) noexcept {
    const float dx = a.position.x - b.position.x;
    const float dy = a.position.y - b.position.y;
    const float dz = a.position.z - b.position.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

} // namespace

InteractionHub::InteractionHub(std::shared_ptr<const InteractionLibrary> library, ClipDurationFn clipDuration, const HubOptions& options)
    : m_library(std::move(library)), m_clipDuration(std::move(clipDuration)), m_options(options) {
    m_options.searchRadius = std::max(m_options.searchRadius, 0.0F);
    m_options.cooldownSeconds = std::max(m_options.cooldownSeconds, 0.0);
}

void InteractionHub::SetCharacter(const std::string& id, const PlanarPose& pose) {
    if (id.empty() || !Math::IsFinite(pose.position) || !std::isfinite(pose.yaw)) {
        return;
    }
    Character& character = m_characters[id];
    character.pose = pose;
    if (!character.pair.empty()) {
        for (Pair& pair : m_pairs) {
            if (pair.id == character.pair) {
                if (const GroupMember* const member = pair.sync->Group().MemberOfCharacter(id)) {
                    pair.sync->ReportPose(member->role, pose);
                }
            }
        }
    }
}

void InteractionHub::RemoveCharacter(const std::string& id) {
    const auto found = m_characters.find(id);
    if (found == m_characters.end()) {
        return;
    }
    for (Pair& pair : m_pairs) {
        if (pair.id == found->second.pair) {
            if (const GroupMember* const member = pair.sync->Group().MemberOfCharacter(id)) {
                pair.sync->ReportLost(member->role);
            }
        }
    }
    // It stays known, without a place, until the pair that holds it has ended; a free character goes at once.
    if (found->second.pair.empty()) {
        m_characters.erase(found);
    } else {
        found->second.cooldownUntil = std::numeric_limits<double>::infinity();
    }
}

bool InteractionHub::HasCharacter(const std::string_view id) const noexcept {
    const auto found = m_characters.find(id);
    return found != m_characters.end() && found->second.cooldownUntil != std::numeric_limits<double>::infinity();
}

bool InteractionHub::Free(const Character& character, const double now) const noexcept {
    return character.pair.empty() && now >= character.cooldownUntil;
}

std::string InteractionHub::PairOf(const std::string_view character) const {
    const auto found = m_characters.find(character);
    return found == m_characters.end() ? std::string() : found->second.pair;
}

HubStart InteractionHub::StartPair(const std::shared_ptr<const InteractionSet>& set, const std::string& leader, const std::string& partner,
                                   const std::string& leaderRole, const std::string& partnerRole, const double now) {
    HubStart out;
    std::vector<GroupMember> members;
    for (const auto& [character, role] : {std::pair{leader, leaderRole}, std::pair{partner, partnerRole}}) {
        const InteractionRole* const data = FindRole(*set, role);
        double seconds = 0.0;
        if (data == nullptr || !m_clipDuration || !m_clipDuration(data->clip, seconds)) {
            out.problem = "the clip \"" + (data != nullptr ? data->clip : role) + "\" of the set \"" + set->id + "\" is not known";
            return out;
        }
        members.push_back(GroupMember{role, character, seconds});
    }
    const PlanarPose anchor = AnchorBetween(m_characters.at(leader).pose, m_characters.at(partner).pose);
    PairGroup::Started started = PairGroup::Start(set, std::move(members), anchor, now);
    if (started.group == nullptr) {
        out.problem = started.problem;
        return out;
    }
    Pair pair;
    pair.id = "pair-" + std::to_string(++m_counter);
    pair.sync = std::make_shared<PairSync>(started.group, m_options.sync);
    for (const std::string& character : {leader, partner}) {
        Character& entry = m_characters.at(character);
        entry.pair = pair.id;
        pair.sync->ReportPose(started.group->MemberOfCharacter(character)->role, entry.pose);
    }
    out.pairId = pair.id;
    out.group = started.group;
    m_pairs.push_back(std::move(pair));
    return out;
}

HubStart InteractionHub::Request(const std::string& requester, const double now, const CharacterNumberFn& graphNumbers) {
    HubStart out;
    const auto self = m_characters.find(requester);
    if (self == m_characters.end() || self->second.cooldownUntil == std::numeric_limits<double>::infinity()) {
        out.problem = "the character \"" + requester + "\" is not known";
        return out;
    }
    if (!Free(self->second, now)) {
        out.problem = "the character \"" + requester + "\" is " + (self->second.pair.empty() ? "resting after a pair" : "already in a pair");
        return out;
    }
    const std::vector<std::shared_ptr<const InteractionSet>> sets = m_library->All();
    if (sets.empty()) {
        out.problem = "the project has no interaction sets";
        return out;
    }

    // Every free partner in reach, nearest first, and what fits with each.
    struct Option final {
        std::string partner;
        float distance = 0.0F;
        PairCandidate candidate;
    };
    std::vector<Option> options;
    for (const auto& [id, other] : m_characters) {
        if (id == requester || !Free(other, now) || Straight(self->second.pose, other.pose) > m_options.searchRadius) {
            continue;
        }
        const std::string partnerId = id;
        const PairSearch search = SearchPair(sets, self->second.pose, other.pose, m_options.eitherLeads,
                                             [&](const std::string& name, double& value) {
                                                 return graphNumbers && graphNumbers(requester, name, value);
                                             });
        for (const PairCandidate& candidate : search.candidates) {
            options.push_back(Option{partnerId, Straight(self->second.pose, other.pose), candidate});
        }
    }
    if (options.empty()) {
        out.problem = "no free character in reach fits a set";
        return out;
    }
    std::ranges::stable_sort(options, [](const Option& a, const Option& b) {
        if (a.candidate.margin != b.candidate.margin) {
            return a.candidate.margin > b.candidate.margin;
        }
        if (a.distance != b.distance) {
            return a.distance < b.distance;
        }
        if (a.partner != b.partner) {
            return a.partner < b.partner;
        }
        return a.candidate.set->id < b.candidate.set->id;
    });
    for (const Option& option : options) {
        const bool requesterLeads = option.candidate.firstLeads;
        const std::string& leader = requesterLeads ? requester : option.partner;
        const std::string& follower = requesterLeads ? option.partner : requester;
        HubStart tried = StartPair(option.candidate.set, leader, follower, option.candidate.leaderRole, option.candidate.partnerRole, now);
        if (tried.Started()) {
            tried.notes = std::move(out.notes);
            return tried;
        }
        out.notes.push_back("\"" + option.candidate.set->id + "\" with \"" + option.partner + "\": " + tried.problem);
    }
    out.problem = "every set that fits was refused";
    return out;
}

HubStart InteractionHub::Begin(const std::string& setId, const std::string& leader, const std::string& partner, const double now) {
    HubStart out;
    const std::shared_ptr<const InteractionSet> set = m_library->Find(setId);
    if (set == nullptr) {
        out.problem = "the set \"" + setId + "\" is not in the project";
        return out;
    }
    if (set->roles.size() != 2U) {
        out.problem = "the set \"" + setId + "\" has " + std::to_string(set->roles.size()) + " roles; a pair is two";
        return out;
    }
    if (leader == partner) {
        out.problem = "a character cannot be its own partner";
        return out;
    }
    for (const std::string& id : {leader, partner}) {
        const auto found = m_characters.find(id);
        if (found == m_characters.end() || found->second.cooldownUntil == std::numeric_limits<double>::infinity()) {
            out.problem = "the character \"" + id + "\" is not known";
            return out;
        }
        if (!Free(found->second, now)) {
            out.problem = "the character \"" + id + "\" is not free";
            return out;
        }
    }
    const InteractionRole& leaderRole = LeaderOf(*set);
    const InteractionRole& partnerRole = set->roles[0].id == leaderRole.id ? set->roles[1] : set->roles[0];
    return StartPair(set, leader, partner, leaderRole.id, partnerRole.id, now);
}

void InteractionHub::ReportClipTime(const std::string& character, const double clipTime) {
    const auto found = m_characters.find(character);
    if (found == m_characters.end() || found->second.pair.empty()) {
        return;
    }
    for (Pair& pair : m_pairs) {
        if (pair.id == found->second.pair) {
            if (const GroupMember* const member = pair.sync->Group().MemberOfCharacter(character)) {
                pair.sync->ReportClipTime(member->role, clipTime);
            }
        }
    }
}

void InteractionHub::Cancel(const std::string& character, const std::string& reason) {
    const auto found = m_characters.find(character);
    if (found == m_characters.end()) {
        return;
    }
    for (Pair& pair : m_pairs) {
        if (pair.id == found->second.pair) {
            pair.sync->Interrupt(reason);
        }
    }
}

std::vector<PairFrame> InteractionHub::Update(const double now) {
    std::vector<PairFrame> frames;
    for (auto it = m_pairs.begin(); it != m_pairs.end();) {
        SyncStep step = it->sync->Step(now);
        PairFrame frame;
        frame.pairId = it->id;
        frame.state = step.state;
        frame.reason = std::move(step.reason);
        frame.roles = std::move(step.roles);
        if (step.state == PairState::Running) {
            frames.push_back(std::move(frame));
            ++it;
            continue;
        }
        for (const GroupMember& member : it->sync->Group().Members()) {
            const auto found = m_characters.find(member.character);
            if (found == m_characters.end()) {
                continue;
            }
            if (found->second.cooldownUntil == std::numeric_limits<double>::infinity()) {
                m_characters.erase(found); // it was removed while the pair ran
            } else {
                found->second.pair.clear();
                found->second.cooldownUntil = now + m_options.cooldownSeconds;
            }
        }
        frames.push_back(std::move(frame));
        it = m_pairs.erase(it);
    }
    return frames;
}

} // namespace AE::PoseDrive
