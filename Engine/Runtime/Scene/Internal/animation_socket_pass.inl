// Copyright (c) 2026 Westward Studio. All Rights Reserved.
// Included in the attachment pass, after aim evaluation and before child attachments.

bool RouteSocketTrack(const AnimationSocket3DComponent& socket, std::string_view name,
                      Skeleton3DComponent& host, Skeleton3DComponent& prop,
                      Skeleton3DComponent*& target, std::uint32_t& index) {
    std::string_view rules = socket.remap;
    while (!rules.empty()) {
        const auto end = rules.find(';');
        const auto rule = rules.substr(0, end);
        const auto eq = rule.find('=');
        if (eq != rule.npos && rule.substr(0, eq) == name) {
            const auto dest = rule.substr(eq + 1);
            if (dest.starts_with("host:")) target = &host;
            else if (dest.starts_with("prop:")) target = &prop;
            else return false;
            return TryFindSkeletonBoneIndex(*target, dest.substr(5), index);
        }
        if (end == rules.npos) break;
        rules.remove_prefix(end + 1);
    }
    if (!socket.autoMatch) return false;
    std::uint32_t other{};
    const bool h = TryFindSkeletonBoneIndex(host, name, index);
    const bool p = TryFindSkeletonBoneIndex(prop, name, other);
    if (h == p) return false;
    target = h ? &host : &prop;
    if (p) index = other;
    return true;
}

bool SampleSocket(AnimationSocket3DComponent& s, Skeleton3DComponent& host, Skeleton3DComponent& prop,
                  const TurnClipResolver& clips, float dt) {
    if (s.clip == Asset::kInvalidAssetGuid) return true;
    const auto* clip = clips ? clips(s.clip) : nullptr;
    if (!clip || !(clip->durationSeconds > 0)) return false;
    if (s.activeHost != s.skeleton || s.activeProp != s.prop || s.activeClip != s.clip) {
        s.activeHost = s.skeleton;
        s.activeProp = s.prop;
        s.activeClip = s.clip;
        s.elapsed = 0;
    }
    if (s.autoplay && std::isfinite(dt) && dt > 0) s.elapsed += double(dt) * s.speed;
    const double duration = clip->durationSeconds;
    const double clock = s.startSeconds + s.elapsed;
    if (!s.loop && s.detachAtEnd && clock >= duration) return false;
    const double time = s.loop ? std::fmod(clock, duration) : std::min(clock, duration);
    double fade = s.blendIn > 0 ? std::min(1., s.elapsed / s.blendIn) : 1.;
    if (!s.loop && s.blendOut > 0) fade = std::min(fade, (duration - time) / s.blendOut);
    const float weight = s.weight * static_cast<float>(fade);
    host.socketPose = GetSkeletonCurrentPose(host);
    prop.socketPose = GetSkeletonCurrentPose(prop);
    for (const auto& track : clip->bones) {
        Skeleton3DComponent* target{};
        std::uint32_t index{};
        if (track.samples.empty() || !RouteSocketTrack(s, track.bone, host, prop, target, index) ||
            index >= target->socketPose.size()) {
            ++s.missingTracks;
            continue;
        }
        const auto sample = SampleAnimationTrack(track.samples, time);
        auto& pose = target->socketPose[index];
        Math::Quaternion rotation;
        if (!Math::TrySlerp(pose.rotation, sample.rotation, weight, rotation)) return false;
        pose.rotation = rotation;
        pose.position = pose.position + (sample.position - pose.position) * weight;
        pose.scale = pose.scale + (sample.scale - pose.scale) * weight;
    }
    return !s.strict || s.missingTracks == 0;
}

bool AlignSocket(IEntityManager& em, const AnimationSocket3DComponent& s, const Skeleton3DComponent& host,
                 std::uint32_t tag, const ObjectWorldFrame& bind) {
    ObjectWorldFrame anchor;
    Math::Quaternion adjust;
    if (!TryResolvePresentedBoneWorldFrame(host, tag, ComposeSceneObjectWorldFrame(em, s.skeleton), anchor) ||
        !Math::TryMakeEuler(s.degrees * (std::numbers::pi_v<float> / 180.F), adjust) ||
        std::abs(bind.scale.x) < 1e-6F || std::abs(bind.scale.y) < 1e-6F || std::abs(bind.scale.z) < 1e-6F)
        return false;
    const auto goal = ComposeBoneAttachmentWorldFrame(anchor, s.offset, adjust, s.scale);
    auto world = ComposeSceneObjectWorldFrame(em, s.prop);
    // Cancel only the bind frame. Animated root motion must survive exactly once.
    if (s.inheritRotation) world.rotation = Math::Multiply(goal.rotation, Math::Conjugate(bind.rotation));
    if (s.inheritScale) world.scale = {goal.scale.x / bind.scale.x, goal.scale.y / bind.scale.y,
                                       goal.scale.z / bind.scale.z};
    if (s.inheritPosition) {
        const Math::Vector3 scaled{bind.position.x * world.scale.x, bind.position.y * world.scale.y,
                                   bind.position.z * world.scale.z};
        world.position = goal.position - Math::RotateVector(world.rotation, scaled);
    }
    auto& local = em.GetComponent<TransformComponent>(s.prop);
    const Entity parent = ParentOf(em, s.prop);
    ObjectWorldFrame result = world;
    if (!local.topLevel && em.IsAlive(parent) && em.HasComponent<TransformComponent>(parent) &&
        !TryMakeBoneAttachmentLocalTransform(world, ComposeSceneObjectWorldFrame(em, parent),
                                             result.position, result.rotation, result.scale)) return false;
    Math::Quaternion q;
    if (!Math::TryNormalize(result.rotation, q) || !Math::IsFinite(result.position) ||
        !Math::IsFinite(result.scale)) return false;
    local.localPosition = result.position;
    local.localRotation = q;
    local.localScale = result.scale;
    static_cast<void>(Math::TryToEulerOrdered(q, local.eulerOrder, local.localEulerRadians));
    if (em.HasComponent<WorldTransformComponent>(s.prop))
        em.GetComponent<WorldTransformComponent>(s.prop).dirty = true;
    return true;
}

void SyncAnimationSockets(BoneAttachmentPassReport& report, IEntityManager& em, const ISceneGraph& graph, float dt, const TurnClipResolver& clips) {
    std::unordered_set<Entity> busy;
    em.ForEach<AnimationSocket3DComponent>([&](Entity e, AnimationSocket3DComponent& s) {
        s.bound = false;
        s.missingTracks = 0;
        if (!s.enabled || s.clip == Asset::kInvalidAssetGuid) s.activeHost = kInvalidEntity;
        if (!IsTicking(ResolvedTickMode(graph, e), false)) return;
        ++report.considered;
        ++report.unbound;
        if (!s.enabled || !IsAnimationSocket3DValid(s) ||
            !em.IsAlive(s.skeleton) || !em.IsAlive(s.prop) || s.skeleton == s.prop ||
            busy.contains(s.skeleton) || busy.contains(s.prop) ||
            !em.HasComponent<Skeleton3DComponent>(s.skeleton) || !em.HasComponent<Skeleton3DComponent>(s.prop) ||
            !em.HasComponent<TransformComponent>(s.prop)) return;
        Entity ancestor = s.skeleton;
        for (int i = 0; i < kMaximumHierarchyDepth && em.IsAlive(ancestor); ++i) {
            if (ancestor == s.prop) return;
            ancestor = ParentOf(em, ancestor);
        }
        if (em.IsAlive(ancestor)) return;
        auto& host = em.GetComponent<Skeleton3DComponent>(s.skeleton);
        auto& prop = em.GetComponent<Skeleton3DComponent>(s.prop);
        std::uint32_t h{}, p{};
        ObjectWorldFrame bind;
        if (!host.enabled || !prop.enabled || !TryFindSkeletonBoneIndex(host, s.hostBone, h) ||
            !TryFindSkeletonBoneIndex(prop, s.propBone.empty() ? s.hostBone : s.propBone, p) ||
            !TryResolveSkeletonBoneRestWorldFrame(prop, p, {}, bind)) return;
        if (!SampleSocket(s, host, prop, clips, dt) || !AlignSocket(em, s, host, h, bind)) {
            host.socketPose.clear();
            prop.socketPose.clear();
            return;
        }
        busy.insert(s.skeleton);
        busy.insert(s.prop);
        s.bound = true;
        --report.unbound;
        ++report.bound;
    });
}
