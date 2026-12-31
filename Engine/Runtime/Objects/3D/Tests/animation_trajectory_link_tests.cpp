// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "animation_trajectory_link.h"

#include <algorithm>

#include <gtest/gtest.h>

namespace AE::Scene {
namespace {

using Kind = AnimationGraphNodeKind;
using ValueKind = AnimationExternalValueKind;

AnimationGraphComponent LinkedGraph() {
    AnimationGraphComponent graph;

    AnimationGraphNode output;
    output.id = 1U;
    output.kind = Kind::Output;
    output.name = "Output";
    output.inputs = {2U};

    AnimationGraphNode matching;
    matching.id = 2U;
    matching.kind = Kind::External;
    matching.externalType = kAnimationTrajectoryConsumerType;
    matching.name = "Motion Matching";
    matching.inputs = {3U};
    matching.externalParameters = {
        {"database", ValueKind::Text, 0.F, "Traversal"},
        {"trajectory", ValueKind::Text, 0.F, "Player Controller"},
        {"predict.velocity", ValueKind::Text, 0.F, "OldVelocity"},
        {"predict.halflife", ValueKind::Float, .75F, {}},
        {"blend", ValueKind::Float, .125F, {}},
    };

    AnimationGraphNode source;
    source.id = 3U;
    source.kind = Kind::External;
    source.externalType = kAnimationTrajectorySourceType;
    source.name = "Trajectory";
    source.externalParameters = {
        {"trajectory", ValueKind::Text, 0.F, "Graph Velocity"},
        {"predict.velocity", ValueKind::Text, 0.F, "DesiredVelocity"},
        {"predict.halflife", ValueKind::Float, .25F, {}},
        {"database", ValueKind::Text, 0.F, "UnrelatedSourceSetting"},
    };

    graph.nodes = {output, matching, source};
    return graph;
}

TEST(AnimationTrajectoryLinkTest, ControllerClockFollowsEffectiveTrajectorySource) {
    auto graph = LinkedGraph();
    EXPECT_FALSE(UsesControllerMotion(graph.nodes));
    graph.nodes[2].externalParameters.clear();
    EXPECT_TRUE(UsesControllerMotion(graph.nodes));
    auto& matching = graph.nodes[1];
    matching.inputs.clear();
    EXPECT_TRUE(UsesControllerMotion(graph.nodes));
    matching.externalParameters[1].text = "Graph Velocity";
    EXPECT_FALSE(UsesControllerMotion(graph.nodes));
    matching.externalType = "posedrive.pose_search";
    matching.externalParameters = {{"movement.input", ValueKind::Text, 0.F, "Manual"}};
    EXPECT_FALSE(UsesControllerMotion(graph.nodes));
    matching.externalParameters.front().text = "Auto (Player Controller)";
    EXPECT_TRUE(UsesControllerMotion(graph.nodes));
}

TEST(AnimationTrajectoryLinkTest, LinkedSourceOverridesOnlyTrajectorySettings) {
    const AnimationGraphComponent graph = LinkedGraph();
    ASSERT_EQ(DescribeAnimationGraphProblem(graph), "");
    const AnimationGraphNode& authored = graph.nodes[1];
    ASSERT_TRUE(HasAnimationTrajectoryWire(authored));

    const auto resolved = ResolveAnimationTrajectoryWire(authored, graph.nodes);
    ASSERT_TRUE(resolved);
    EXPECT_EQ(resolved->id, authored.id);
    EXPECT_EQ(resolved->externalType, authored.externalType);
    EXPECT_TRUE(resolved->inputs.empty()) << "The effective search node is evaluated as a playback leaf";
    EXPECT_EQ(authored.inputs, (std::vector<std::uint32_t>{3U})) << "The authored wire is not rewritten";
    EXPECT_EQ(resolved->externalParameters, (std::vector<AnimationExternalParameter>{
        {"database", ValueKind::Text, 0.F, "Traversal"},
        {"blend", ValueKind::Float, .125F, {}},
        {"trajectory", ValueKind::Text, 0.F, "Graph Velocity"},
        {"predict.velocity", ValueKind::Text, 0.F, "DesiredVelocity"},
        {"predict.halflife", ValueKind::Float, .25F, {}},
    }));
}

TEST(AnimationTrajectoryLinkTest, MissingWireLeavesLegacySettingsAlone) {
    AnimationGraphComponent graph = LinkedGraph();
    AnimationGraphNode& matching = graph.nodes[1];
    const auto legacySettings = matching.externalParameters;
    for (const auto& inputs : {std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{0U}}) {
        matching.inputs = inputs;
        EXPECT_FALSE(HasAnimationTrajectoryWire(matching));
        EXPECT_FALSE(ResolveAnimationTrajectoryWire(matching, graph.nodes));
        EXPECT_EQ(DescribeAnimationGraphProblem(graph), "");
        EXPECT_EQ(matching.externalParameters, legacySettings);
    }
}

TEST(AnimationTrajectoryLinkTest, AdvancedControllerWireOwnsSourceWithoutMutatingManualAuthoring) {
    auto graph=LinkedGraph();
    auto& search=graph.nodes[1];
    search.externalType=kAnimationTrajectoryPoseSearchType;
    search.externalParameters={
        {"database",ValueKind::Text,0.F,"Moves"},
        {"movement.input",ValueKind::Text,0.F,"Manual"},
        {"predict.velocity",ValueKind::Text,0.F,"SavedVelocity"},
        {"bind.foot",ValueKind::Text,0.F,"MyFoot"},
        {"minimumSwitch",ValueKind::Float,.4F,{}},
        {"history.position",ValueKind::Text,0.F,"ActualHistory"},
        {"motion.context",ValueKind::Bool,0.F,{}},
    };
    auto& source=graph.nodes[2];
    source.externalParameters={
        {"trajectory",ValueKind::Text,0.F,"Player Controller"},
        {"predict.velocity",ValueKind::Text,0.F,"HiddenOldVelocity"},
        {"predict.halflife",ValueKind::Float,.17F,{}},
        {"trajectory.swing",ValueKind::Bool,1.F,{}},
    };
    const auto saved=search.externalParameters;
    ASSERT_EQ(DescribeAnimationGraphProblem(graph),"");
    EXPECT_TRUE(UsesControllerMotion(graph.nodes));
    EXPECT_TRUE(IsAnimationTrajectoryOwnedSetting(search,"movement.input"));
    EXPECT_FALSE(IsAnimationTrajectoryOwnedSetting(search,"bind.foot"));
    const auto resolved=ResolveAnimationTrajectoryWire(search,graph.nodes);
    ASSERT_TRUE(resolved);
    EXPECT_TRUE(resolved->inputs.empty());
    EXPECT_EQ(resolved->externalParameters,(std::vector<AnimationExternalParameter>{
        {"database",ValueKind::Text,0.F,"Moves"},
        {"bind.foot",ValueKind::Text,0.F,"MyFoot"},
        {"minimumSwitch",ValueKind::Float,.4F,{}},
        {"history.position",ValueKind::Text,0.F,"ActualHistory"},
        {"motion.context",ValueKind::Bool,0.F,{}},
        {"predict.halflife",ValueKind::Float,.17F,{}},
        {"trajectory.swing",ValueKind::Bool,1.F,{}},
        {"movement.input",ValueKind::Text,0.F,"Auto (Player Controller)"},
    }));
    EXPECT_EQ(search.externalParameters,saved);
    search.inputs={0U};
    EXPECT_FALSE(UsesControllerMotion(graph.nodes));
    EXPECT_FALSE(ResolveAnimationTrajectoryWire(search,graph.nodes));
    EXPECT_EQ(search.externalParameters,saved);
    EXPECT_EQ(DescribeAnimationGraphProblem(graph),"");
    // Pre-Auto graphs without a movement.input field still use their authored query.
    std::erase_if(search.externalParameters,[](const auto& p){return p.name=="movement.input";});
    EXPECT_FALSE(UsesControllerMotion(graph.nodes));
}

TEST(AnimationTrajectoryLinkTest, AdvancedGraphVelocityWireOverridesSavedControllerClock) {
    auto graph=LinkedGraph();
    auto& search=graph.nodes[1];
    search.externalType=kAnimationTrajectoryPoseSearchType;
    search.externalParameters={
        {"database",ValueKind::Text,0.F,"Moves"},
        {"movement.input",ValueKind::Text,0.F,"Auto (Player Controller)"},
        {"history.controller",ValueKind::Bool,0.F,{}},
        {"bind.foot",ValueKind::Text,0.F,"MyFoot"},
    };
    auto& source=graph.nodes[2];
    ASSERT_EQ(DescribeAnimationGraphProblem(graph),"");
    EXPECT_FALSE(UsesControllerMotion(graph.nodes));
    const auto resolved=ResolveAnimationTrajectoryWire(search,graph.nodes);
    ASSERT_TRUE(resolved);
    EXPECT_EQ(resolved->externalParameters,(std::vector<AnimationExternalParameter>{
        {"database",ValueKind::Text,0.F,"Moves"},
        {"history.controller",ValueKind::Bool,0.F,{}},
        {"bind.foot",ValueKind::Text,0.F,"MyFoot"},
        {"predict.velocity",ValueKind::Text,0.F,"DesiredVelocity"},
        {"predict.halflife",ValueKind::Float,.25F,{}},
        {"movement.input",ValueKind::Text,0.F,"Manual"},
    }));
    source.externalParameters[1].text.clear();
    EXPECT_FALSE(ResolveAnimationTrajectoryWire(search,graph.nodes));
    EXPECT_FALSE(UsesControllerMotion(graph.nodes));
    source.externalParameters.clear(); // default Player Controller
    const auto controller=ResolveAnimationTrajectoryWire(search,graph.nodes);
    ASSERT_TRUE(controller);
    EXPECT_TRUE(UsesControllerMotion(graph.nodes));
    EXPECT_EQ(controller->externalParameters,(std::vector<AnimationExternalParameter>{
        {"database",ValueKind::Text,0.F,"Moves"},
        {"history.controller",ValueKind::Bool,0.F,{}},
        {"bind.foot",ValueKind::Text,0.F,"MyFoot"},
        {"movement.input",ValueKind::Text,0.F,"Auto (Player Controller)"},
        {"motion.context",ValueKind::Bool,1.F,{}},
    }));
    search.inputs.clear();
    EXPECT_TRUE(UsesControllerMotion(graph.nodes)); // saved Auto resumes on disconnect
    EXPECT_FALSE(ResolveAnimationTrajectoryWire(search,graph.nodes));
    search.inputs={99U};
    EXPECT_FALSE(UsesControllerMotion(graph.nodes));
    EXPECT_FALSE(ResolveAnimationTrajectoryWire(search,graph.nodes));
    EXPECT_NE(DescribeAnimationGraphProblem(graph).find("not connected"),std::string::npos);
}

TEST(AnimationTrajectoryLinkTest, PoseCannotDriveTrajectoryInput) {
    AnimationGraphComponent graph = LinkedGraph();
    graph.nodes[2] = AnimationGraphNode{};
    graph.nodes[2].id = 3U;
    graph.nodes[2].kind = Kind::Clip;
    graph.nodes[2].name = "Clip";
    EXPECT_FALSE(ResolveAnimationTrajectoryWire(graph.nodes[1], graph.nodes));
    EXPECT_NE(DescribeAnimationGraphProblem(graph).find("Motion Matching or Pose Search trajectory input"), std::string::npos);
}

TEST(AnimationTrajectoryLinkTest, TrajectoryCannotFeedPoseOutputOrTakeAClipInput) {
    AnimationGraphComponent graph = LinkedGraph();
    graph.nodes[0].inputs = {3U};
    graph.nodes[1].inputs.clear();
    EXPECT_NE(DescribeAnimationGraphProblem(graph).find("Motion Matching or Pose Search trajectory input"), std::string::npos);

    graph = LinkedGraph();
    graph.nodes[2].inputs = {1U};
    EXPECT_FALSE(ResolveAnimationTrajectoryWire(graph.nodes[1], graph.nodes));
    // A source has no input slot at all, including an empty placeholder.
    graph.nodes[2].inputs = {0U};
    EXPECT_NE(DescribeAnimationGraphProblem(graph).find("takes no pose input"), std::string::npos);
}

} // namespace
} // namespace AE::Scene
