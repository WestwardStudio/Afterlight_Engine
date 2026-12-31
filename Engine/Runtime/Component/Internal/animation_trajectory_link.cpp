// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#include "animation_trajectory_link.h"

#include <algorithm>

namespace AE::Scene {
namespace {
bool IsPoseSearch(const AnimationGraphNode& node) noexcept {
    return node.kind==AnimationGraphNodeKind::External && node.externalType==kAnimationTrajectoryPoseSearchType;
}
const AnimationExternalParameter* Field(const AnimationGraphNode& node,std::string_view name) noexcept {
    const auto field=std::ranges::find(node.externalParameters,name,&AnimationExternalParameter::name);
    return field==node.externalParameters.end() ? nullptr : &*field;
}
const AnimationGraphNode* WiredSource(const AnimationGraphNode& node,std::span<const AnimationGraphNode> nodes) noexcept {
    if (!HasAnimationTrajectoryWire(node)) return nullptr;
    const auto input=std::ranges::find(nodes,node.inputs.front(),&AnimationGraphNode::id);
    return input==nodes.end() || !IsAnimationTrajectorySource(*input) || !input->inputs.empty() ? nullptr : &*input;
}
bool ControllerSource(const AnimationGraphNode& node) noexcept {
    const auto* mode=Field(node,"trajectory");
    return !mode || (mode->kind==AnimationExternalValueKind::Text &&
        (mode->text.empty() || mode->text=="Player Controller"));
}
} // namespace
bool IsAnimationTrajectorySource(const AnimationGraphNode& node) noexcept {
    return node.kind==AnimationGraphNodeKind::External && node.externalType==kAnimationTrajectorySourceType;
}
bool IsAnimationTrajectoryConsumer(const AnimationGraphNode& node) noexcept {
    return IsPoseSearch(node) || (node.kind==AnimationGraphNodeKind::External && node.externalType==kAnimationTrajectoryConsumerType);
}
bool HasAnimationTrajectoryWire(const AnimationGraphNode& node) noexcept {
    return IsAnimationTrajectoryConsumer(node) && node.inputs.size()==1U && node.inputs.front()!=0U;
}
bool IsAnimationTrajectorySetting(std::string_view name) noexcept {
    return name=="trajectory" || name=="predict.velocity" || name=="predict.halflife" || name=="trajectory.swing";
}
bool IsAnimationTrajectoryOwnedSetting(const AnimationGraphNode& consumer,std::string_view name) noexcept {
    return IsAnimationTrajectorySetting(name) || (IsPoseSearch(consumer) && name=="movement.input");
}
bool UsesControllerMotion(std::span<const AnimationGraphNode> nodes) noexcept {
    for (const auto& node : nodes) {
        if (!IsAnimationTrajectoryConsumer(node)) continue;
        if (HasAnimationTrajectoryWire(node)) {
            // The wire is authoritative. Do not step twice when an advanced node's
            // saved Auto mode is temporarily driven by a Graph Velocity source.
            if (const auto* source=WiredSource(node,nodes);source && ControllerSource(*source)) return true;
        } else if (IsPoseSearch(node)) {
            // Legacy and explicitly Manual nodes do not require controller ticks.
            const auto* mode=Field(node,"movement.input");
            if (mode && mode->kind==AnimationExternalValueKind::Text && mode->text=="Auto (Player Controller)") return true;
        } else if (ControllerSource(node)) return true;
    }
    return false;
}

std::optional<AnimationGraphNode> ResolveAnimationTrajectoryWire(const AnimationGraphNode& consumer,
    std::span<const AnimationGraphNode> nodes) {
    const auto* source=WiredSource(consumer,nodes);
    if (!source) return {};
    const bool advanced=IsPoseSearch(consumer);
    const bool controller=ControllerSource(*source);
    if (advanced && !controller) {
        const auto* mode=Field(*source,"trajectory");
        const auto* velocity=Field(*source,"predict.velocity");
        if (!mode || mode->kind!=AnimationExternalValueKind::Text || mode->text!="Graph Velocity" ||
            !velocity || velocity->kind!=AnimationExternalValueKind::Text || velocity->text.empty()) return {};
    }
    AnimationGraphNode resolved=consumer;
    resolved.inputs.clear();
    std::erase_if(resolved.externalParameters,[&](const auto& p){return IsAnimationTrajectoryOwnedSetting(consumer,p.name);});
    for (const auto& field:source->externalParameters) {
        // The advanced runtime already consumes movement.input and predict.velocity.
        // Its setting parser does not recognise the compact Motion Matching "trajectory" choice.
        if (IsAnimationTrajectorySetting(field.name) &&
            (!advanced || (field.name!="trajectory" && (!controller || field.name!="predict.velocity"))))
            resolved.externalParameters.push_back(field);
    }
    if (advanced) {
        resolved.externalParameters.push_back({"movement.input",AnimationExternalValueKind::Text,0.F,
            controller ? "Auto (Player Controller)" : "Manual"});
        if (controller) {
            // Explicit settings remain authoritative; retain the authored graph history
            // parameter rather than activating a conflicting second history source.
            if (!Field(resolved,"motion.context"))
                resolved.externalParameters.push_back({"motion.context",AnimationExternalValueKind::Bool,1.F,{}});
            const auto* history=Field(resolved,"history.position");
            if (!Field(resolved,"history.controller") && (!history || history->text.empty()))
                resolved.externalParameters.push_back({"history.controller",AnimationExternalValueKind::Bool,1.F,{}});
        }
    }
    return resolved;
}

} // namespace AE::Scene
