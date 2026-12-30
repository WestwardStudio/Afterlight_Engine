// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "bone_attachment_pass.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include "camera_component.h"
#include "mesh_component.h"
#include "hierarchy_component.h"
#include "process_component.h"
#include "transform_component.h"
#include "world_transform_component.h"
#include "i_entity_manager.h"
#include "quaternion.h"
#include "bone_attachment_3d.h"
#include "skeleton_3d.h"
#include "i_scene_graph.h"
#include "scene_world_frame.h"

namespace AE::Scene {

namespace {

/// The process mode the scene graph resolved for `entity` on its last update, or the hierarchy
/// default for an entity it has not seen yet. Asking the graph rather than the entity's own
/// ProcessComponent is what lets an entity without one inherit its ancestors' answer.
[[nodiscard]] TickMode ResolvedTickMode(const ISceneGraph& sceneGraph, const Entity entity) {
    const std::optional<ResolvedObjectModes> modes = sceneGraph.TryGetResolvedObjectModes(entity);
    return modes.has_value() ? modes->process : TickMode::Running;
}

/// How many parents a chain may have before it is treated as malformed. The walks below are bounded
/// by this rather than trusting the hierarchy to be acyclic: a corrupted parent link must terminate
/// the pass, not hang the frame.
inline constexpr int kMaximumHierarchyDepth = 1024;

// Pitch is measured from the camera's -Z forward. Convert the horizontal
// right axis to each animated parent's space, including imported bone roll.
void BuildAimOffsets(Skeleton3DComponent& rig, const Math::Quaternion& model,
                     const Math::Quaternion& camera) {
    const auto forward = Math::RotateVector(camera, {0.F, 0.F, -1.F});
    auto right = Math::Cross(forward, {0.F, 1.F, 0.F});
    if (Math::LengthSquared(right) < 1e-10F) right = Math::RotateVector(camera, {1.F, 0.F, 0.F});
    if (!std::isfinite(rig.ragdollWeight)) return;
    const float pitch = std::asin(std::clamp(forward.y, -1.F, 1.F)) *
                        (1.F - std::clamp(rig.ragdollWeight, 0.F, 1.F));
    if (std::abs(pitch) < 1e-6F || rig.bones.empty() || rig.bones.size() > kMaximumSkeletonBones) return;
    const auto axis = Math::RotateVector(Math::Conjugate(model), Math::Normalize(right));
    const auto localName = [](std::string_view name) { return name.substr(name.rfind(':') + 1U); };
    const auto spine = [](std::string_view name) {
        return (name.size() == 8U && name.starts_with("spine_0") && name.back() >= '1' && name.back() <= '9') ||
               name == "Spine" || name == "Spine1" || name == "Spine2";
    };
    const auto count = std::count_if(rig.bones.begin(), rig.bones.end(),
        [&](const SkeletonBone& bone) { return spine(localName(bone.name)); });
    if (count == 0) return;

    // The Ready pose already holds the weapon. Rotate both shoulder branches
    // around their shared chest pivot so the two grips stay together.
    struct Frame { Math::Quaternion rotation; float share; };
    std::vector<Frame> frames(rig.bones.size());
    for (std::uint32_t i = 0; i < rig.bones.size(); ++i) {
        const auto& bone = rig.bones[i];
        const auto name = localName(bone.name);
        if (bone.parentIndex >= static_cast<std::int32_t>(i)) {
            rig.aimOffsets.clear();
            return;
        }
        const Frame parent = bone.parentIndex < 0 ? Frame{} : frames[bone.parentIndex];
        const bool shoulder = name == "clavicle_l" || name == "clavicle_r" ||
                              name == "LeftShoulder" || name == "RightShoulder";
        float share = parent.share;
        if (spine(name)) share += .16F / static_cast<float>(count);
        else if (shoulder) share = .78F;
        else if (name == "neck_01" || name == "Neck") share = .55F;
        else if (name == "head" || name == "Head") share = .75F;
        auto rotation = rig.pose.size() == rig.bones.size() ? rig.pose[i].rotation : bone.localRotation;
        if (share != parent.share) {
            Math::Quaternion offset;
            const auto localAxis = Math::RotateVector(Math::Conjugate(parent.rotation), axis);
            if (!Math::TryMakeAxisAngle(localAxis, pitch * (share - parent.share), offset)) {
                rig.aimOffsets.clear();
                return;
            }
            rig.aimOffsets.push_back({i, offset, shoulder});
            rotation = Math::Multiply(offset, rotation);
        }
        frames[i] = {Math::Multiply(parent.rotation, rotation), share};
    }
}

Entity ParentOf(IEntityManager& em, Entity e) {
    return em.IsAlive(e) && em.HasComponent<HierarchyComponent>(e)
        ? em.GetComponent<HierarchyComponent>(e).parent : kInvalidEntity;
}

// A body can have several material meshes. Evaluate its skeleton once,
// even on frames with no animation driver or no separate weapon entity.
void SyncBodyPitch(IEntityManager& em, std::unordered_set<Entity>& cameraAnchors) {
    struct Source { Entity mesh; Entity camera; };
    std::vector<Source> sources;
    em.ForEach<MeshComponent>([&](Entity mesh, const MeshComponent& part) {
        const Entity camera = part.firstPersonCamera;
        if (part.firstPersonPart == FirstPersonPart::Body && em.IsAlive(camera) &&
            em.HasComponent<CameraComponent>(camera) && em.HasComponent<TransformComponent>(camera)) {
            sources.push_back({mesh, camera});
        }
    });
    struct Binding { Entity entity; Entity parent; Skeleton3DComponent* rig; bool evaluated; };
    std::vector<Binding> rigs;
    em.ForEach<Skeleton3DComponent>([&](Entity e, Skeleton3DComponent& rig) {
        rig.aimOffsets.clear();
        if (!sources.empty() && rig.enabled) rigs.push_back({e, ParentOf(em, e), &rig, false});
    });
    if (rigs.empty()) return;
    for (const auto& [mesh, camera] : sources) {
        Binding* match = nullptr;
        Entity node = mesh;
        for (int depth = 0; depth < kMaximumHierarchyDepth && em.IsAlive(node); ++depth) {
            for (auto& candidate : rigs) {
                if (candidate.entity == node) {
                    match = &candidate;
                    break;
                }
                if (!match && candidate.parent == node) match = &candidate;
            }
            if (match) break;
            node = ParentOf(em, node);
        }
        if (!match || match->evaluated) continue;
        match->evaluated = true;
        // Do not feed a head attachment's presentation pitch back into its own view.
        node = camera;
        for (int depth = 0; depth < kMaximumHierarchyDepth && em.IsAlive(node); ++depth) {
            if (em.HasComponent<BoneAttachment3DComponent>(node)) cameraAnchors.insert(node);
            node = ParentOf(em, node);
        }
        Math::Quaternion world, view;
        if (Math::TryNormalize(ComposeSceneObjectWorldFrame(em, match->entity).rotation, world) &&
            Math::TryNormalize(ComposeSceneObjectWorldFrame(em, camera).rotation, view)) {
            BuildAimOffsets(*match->rig, world, view);
        }
    }
}

} // namespace

BoneAttachmentPassReport SyncBoneAttachment3DObjects(IEntityManager& entityManager,
                                                           const ISceneGraph& sceneGraph) {
    BoneAttachmentPassReport report{};
    std::unordered_set<Entity> cameraAnchors;
    SyncBodyPitch(entityManager, cameraAnchors);

    // Collected and ordered rather than iterated in place: two attachments can hang off one object,
    // and an author orders them the same way they order every other scene system - physicsPriority -
    // instead of archetype storage order deciding it. Ties keep that storage order (stable_sort).
    std::vector<std::pair<std::int32_t, Entity>> ordered;
    entityManager.ForEach<BoneAttachment3DComponent>(
        [&ordered, &sceneGraph, &entityManager](const Entity entity, BoneAttachment3DComponent&) {
            if (!IsTicking(ResolvedTickMode(sceneGraph, entity), /*simulationPaused=*/false)) {
                return;
            }
            const std::int32_t priority =
                entityManager.HasComponent<ProcessComponent>(entity)
                    ? entityManager.GetComponent<ProcessComponent>(entity).physicsPriority
                    : 0;
            ordered.emplace_back(priority, entity);
        });
    if (ordered.empty()) {
        return report;
    }
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const auto& left, const auto& right) { return left.first < right.first; });

    // The world frame of an entity as the scene graph will compose it, from the local transforms: see
    // ComposeSceneObjectWorldFrame(), which the IK pass composes by as well.
    const auto worldFrameOf = [&entityManager](Entity entity) {
        return ComposeSceneObjectWorldFrame(entityManager, entity);
    };
    const auto depthOf = [&entityManager](Entity entity) {
        int depth = 0;
        for (; depth < kMaximumHierarchyDepth && entity != kInvalidEntity && entityManager.IsAlive(entity);
             ++depth) {
            if (!entityManager.HasComponent<HierarchyComponent>(entity)) {
                break;
            }
            entity = entityManager.GetComponent<HierarchyComponent>(entity).parent;
        }
        return depth;
    };

    // Parents first: an attachment can ride another - a scope on a rifle that is itself in a hand -
    // and the inner one has to compose from the local transform the outer one wrote this pass.
    // Hierarchy depth is that order; the stable sort above keeps physicsPriority deciding between
    // attachments at the same depth.
    std::stable_sort(ordered.begin(), ordered.end(), [&depthOf](const auto& left, const auto& right) {
        return depthOf(left.second) < depthOf(right.second);
    });

    for (const auto& [priority, entity] : ordered) {
        static_cast<void>(priority);
        BoneAttachment3DComponent& attachment =
            entityManager.GetComponent<BoneAttachment3DComponent>(entity);
        ++report.considered;
        // Last frame's answer does not carry over: an attachment is on its bone this pass or it is
        // not, and `bound`/`resolvedBoneIndex` exist so an author can see which one it is.
        attachment.resolvedBoneIndex = kInvalidSkeletonBoneIndex;
        attachment.bound = false;
        if (!IsBoneAttachment3DObjectComponentResolvable(attachment) ||
            !entityManager.IsAlive(attachment.skeleton) ||
            !entityManager.HasComponent<Skeleton3DComponent>(attachment.skeleton) ||
            !entityManager.HasComponent<TransformComponent>(entity)) {
            ++report.unbound;
            continue;
        }
        const Skeleton3DComponent& skeleton =
            entityManager.GetComponent<Skeleton3DComponent>(attachment.skeleton);
        // A skeleton that is switched off is not posing anything, so nothing rides it.
        if (!skeleton.enabled) {
            ++report.unbound;
            continue;
        }
        // Index wins over name when it names a real bone - that is the pair's documented rule, and it
        // is what makes a renamed bone in a re-export observably lose a name-based attachment instead
        // of silently binding to whichever bone took the name.
        std::uint32_t boneIndex = kInvalidSkeletonBoneIndex;
        if (attachment.boneIndex != kInvalidSkeletonBoneIndex && attachment.boneIndex < skeleton.bones.size()) {
            boneIndex = attachment.boneIndex;
        } else if (!TryFindSkeletonBoneIndex(skeleton, attachment.boneName, boneIndex)) {
            ++report.unbound;
            continue;
        }

        const ObjectWorldFrame skeletonWorld = worldFrameOf(attachment.skeleton);
        ObjectWorldFrame boneWorld{};
        const auto resolve = cameraAnchors.contains(entity) ? TryResolveSkeletonBoneWorldFrame
                                                            : TryResolvePresentedBoneWorldFrame;
        if (!resolve(skeleton, boneIndex, skeletonWorld, boneWorld)) {
            ++report.unbound;
            continue;
        }
        const ObjectWorldFrame attachmentWorld =
            ComposeBoneAttachmentWorldFrame(boneWorld, attachment.localPosition, attachment.localRotation,
                                               attachment.localScale);

        TransformComponent& local = entityManager.GetComponent<TransformComponent>(entity);
        const Entity parent = entityManager.HasComponent<HierarchyComponent>(entity)
                                     ? entityManager.GetComponent<HierarchyComponent>(entity).parent
                                     : kInvalidEntity;
        // A top-level attachment ignores its parent's transform - its local values ARE its world
        // values - so it is written in world units deliberately, exactly as propagation reads them.
        const bool composesFromParent =
            parent != kInvalidEntity && !local.topLevel &&
            entityManager.HasComponent<TransformComponent>(parent);
        Math::Vector3 localPosition = attachmentWorld.position;
        Math::Quaternion localRotation = attachmentWorld.rotation;
        Math::Vector3 localScale = attachmentWorld.scale;
        if (composesFromParent &&
            !TryMakeBoneAttachmentLocalTransform(attachmentWorld, worldFrameOf(parent), localPosition,
                                                    localRotation, localScale)) {
            ++report.unbound;
            continue;
        }
        Math::Quaternion normalized{};
        if (!Math::TryNormalize(localRotation, normalized)) {
            ++report.unbound;
            continue;
        }

        local.localPosition = localPosition;
        local.localRotation = normalized;
        // The stored angles described the rotation the object had before this write. Refreshing them
        // the way the animation write path does keeps an Inspector in Euler mode showing the pose the
        // bone is in instead of snapping the attachment back on the next edit.
        Math::Vector3 euler{};
        if (Math::TryToEulerOrdered(normalized, local.eulerOrder, euler)) {
            local.localEulerRadians = euler;
        }
        local.localScale = localScale;
        if (entityManager.HasComponent<WorldTransformComponent>(entity)) {
            entityManager.GetComponent<WorldTransformComponent>(entity).dirty = true;
        }
        attachment.resolvedBoneIndex = boneIndex;
        attachment.bound = true;
        ++report.bound;
    }
    return report;
}


Entity ResolveAnimationDriverSkeleton(IEntityManager& em, ISceneGraph& graph, Entity driver, Entity target) {
    if (!em.IsAlive(target)) {
        target = em.HasComponent<HierarchyComponent>(driver)
            ? em.GetComponent<HierarchyComponent>(driver).parent : kInvalidEntity;
    }
    if (!em.IsAlive(target)) return kInvalidEntity;
    std::vector<Entity> queue{target};
    std::unordered_set<Entity> visited;
    for (std::size_t i = 0; i < queue.size() && i < 4096U; ++i) {
        const Entity current = queue[i];
        if (!em.IsAlive(current) || !visited.insert(current).second) continue;
        if (em.HasComponent<Skeleton3DComponent>(current)) return current;
        const auto children = graph.GetCachedChildren(em, current);
        queue.insert(queue.end(), children.begin(), children.end());
    }
    return kInvalidEntity;
}

} // namespace AE::Scene
