// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_pairing_check.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace AE::PoseDrive {

namespace {

using Math::Vector3;

[[nodiscard]] std::string Number(const double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.2f", value);
    return buffer;
}

[[nodiscard]] float Distance(const Vector3& a, const Vector3& b) noexcept {
    const float x = a.x - b.x;
    const float y = a.y - b.y;
    const float z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

/// The distance from `point` to the segment `a`-`b`.
[[nodiscard]] float SegmentDistance(const Vector3& point, const Vector3& a, const Vector3& b) noexcept {
    const Vector3 ab{b.x - a.x, b.y - a.y, b.z - a.z};
    const float lengthSquared = ab.x * ab.x + ab.y * ab.y + ab.z * ab.z;
    float t = 0.0F;
    if (lengthSquared > 0.0F) {
        t = ((point.x - a.x) * ab.x + (point.y - a.y) * ab.y + (point.z - a.z) * ab.z) / lengthSquared;
        t = std::clamp(t, 0.0F, 1.0F);
    }
    return Distance(point, Vector3{a.x + ab.x * t, a.y + ab.y * t, a.z + ab.z * t});
}

/// Every bone's place in the clip's root frame for the local transforms `locals` (parents come before children).
[[nodiscard]] bool ModelPositions(const std::vector<ClipBone>& bones, const std::vector<LocalTransform>& locals,
                                  std::vector<Vector3>& positions) {
    if (locals.size() != bones.size()) {
        return false;
    }
    positions.assign(bones.size(), Vector3{});
    std::vector<Math::Quaternion> rotations(bones.size());
    for (std::size_t i = 0U; i < bones.size(); ++i) {
        const std::int32_t parent = bones[i].parent;
        if (parent < 0) {
            positions[i] = locals[i].position;
            rotations[i] = locals[i].rotation;
        } else if (static_cast<std::size_t>(parent) < i) {
            const std::size_t p = static_cast<std::size_t>(parent);
            const Vector3 offset = Math::RotateVector(rotations[p], locals[i].position);
            positions[i] = Vector3{positions[p].x + offset.x, positions[p].y + offset.y, positions[p].z + offset.z};
            rotations[i] = Math::Multiply(rotations[p], locals[i].rotation);
        } else {
            return false;
        }
    }
    return true;
}

} // namespace

std::vector<PairingProblem> CheckPairing(const InteractionSet& set, const PairingClipFn& clips, const PairingOptions& options) {
    std::vector<PairingProblem> problems;
    const auto add = [&problems](const PairingProblem::Kind kind, const std::string& role, std::string text) {
        problems.push_back(PairingProblem{kind, role, std::move(text)});
    };
    const std::size_t samples = std::max<std::size_t>(options.samples, 2U);

    // The clips: found, animated, with a length.
    std::vector<const PoseClip*> found(set.roles.size(), nullptr);
    for (std::size_t r = 0U; r < set.roles.size(); ++r) {
        const InteractionRole& role = set.roles[r];
        const PoseClip* const clip = clips ? clips(role.clip) : nullptr;
        if (clip == nullptr) {
            add(PairingProblem::Kind::Clip, role.id, "Role " + role.id + ": there is no clip \"" + role.clip + "\".");
        } else if (!clip->Skeletal() || clip->Bones().empty()) {
            add(PairingProblem::Kind::Clip, role.id, "Role " + role.id + ": the clip \"" + role.clip + "\" does not animate a skeleton.");
        } else if (!(clip->Duration() > 0.0)) {
            add(PairingProblem::Kind::Clip, role.id, "Role " + role.id + ": the clip \"" + role.clip + "\" has no length.");
        } else {
            found[r] = clip;
        }
    }

    // The roles' clips last about as long as the leader's.
    const InteractionRole& leader = LeaderOf(set);
    const std::size_t leaderIndex = static_cast<std::size_t>(&leader - set.roles.data());
    if (found[leaderIndex] != nullptr) {
        const double reference = found[leaderIndex]->Duration();
        for (std::size_t r = 0U; r < set.roles.size(); ++r) {
            if (r == leaderIndex || found[r] == nullptr) {
                continue;
            }
            const double length = found[r]->Duration();
            if (std::fabs(length - reference) > options.durationTolerance) {
                add(PairingProblem::Kind::Duration, set.roles[r].id,
                    "Role " + set.roles[r].id + ": its clip lasts " + Number(length) + " s, the leader's (" + leader.id + ") lasts " +
                        Number(reference) + " s; they differ by more than " + Number(options.durationTolerance) + " s.");
            }
        }
    }

    // Each contact lies on the character: near a bone segment at some moment of the clip.
    for (std::size_t r = 0U; r < set.roles.size(); ++r) {
        const InteractionRole& role = set.roles[r];
        const PoseClip* const clip = found[r];
        if (clip == nullptr || role.contacts.empty()) {
            continue;
        }
        const std::vector<ClipBone>& bones = clip->Bones();
        std::vector<float> nearest(role.contacts.size(), std::numeric_limits<float>::max());
        std::vector<LocalTransform> locals;
        std::vector<Vector3> positions;
        bool sampled = false;
        for (std::size_t s = 0U; s < samples; ++s) {
            const double time = clip->Duration() * static_cast<double>(s) / static_cast<double>(samples - 1U);
            if (!clip->SampleLocal(time, false, locals) || !ModelPositions(bones, locals, positions)) {
                continue;
            }
            sampled = true;
            for (std::size_t c = 0U; c < role.contacts.size(); ++c) {
                const Vector3& point = role.contacts[c].position;
                for (std::size_t b = 0U; b < bones.size(); ++b) {
                    const float distance = bones[b].parent < 0
                                               ? Distance(point, positions[b])
                                               : SegmentDistance(point, positions[static_cast<std::size_t>(bones[b].parent)], positions[b]);
                    nearest[c] = std::min(nearest[c], distance);
                }
            }
        }
        if (!sampled) {
            add(PairingProblem::Kind::Clip, role.id, "Role " + role.id + ": the clip \"" + role.clip + "\" cannot be sampled.");
            continue;
        }
        for (std::size_t c = 0U; c < role.contacts.size(); ++c) {
            if (nearest[c] > options.contactReach) {
                add(PairingProblem::Kind::Contact, role.id,
                    "Role " + role.id + ": contact " + role.contacts[c].id + " is " + Number(nearest[c]) +
                        " m from the skeleton at its nearest moment, more than " + Number(options.contactReach) + " m.");
            }
        }
    }

    // Linked contacts can meet: with every anchor put on one place, they are not too far apart.
    const auto world = [&set](const std::string& roleId, const std::string& contactId, Vector3& out) {
        const InteractionRole* const role = FindRole(set, roleId);
        const InteractionContact* const contact = role != nullptr ? FindContact(*role, contactId) : nullptr;
        if (contact == nullptr) {
            return false;
        }
        const PlanarPose root = PlaceByAnchor(PlanarPose{}, role->anchor);
        out = TransformPoint(root, contact->position);
        return true;
    };
    for (const ContactLink& link : set.links) {
        Vector3 from;
        Vector3 to;
        if (!world(link.fromRole, link.fromContact, from) || !world(link.toRole, link.toContact, to)) {
            continue;
        }
        const float gap = Distance(from, to);
        if (gap > options.linkGap) {
            add(PairingProblem::Kind::Link, link.fromRole,
                "Link " + link.fromRole + "." + link.fromContact + " to " + link.toRole + "." + link.toContact + ": the contacts are " +
                    Number(gap) + " m apart when the anchors are put on one place, more than " + Number(options.linkGap) + " m.");
        }
    }
    return problems;
}

} // namespace AE::PoseDrive
