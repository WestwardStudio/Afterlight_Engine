// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include <gtest/gtest.h>

#include "editor_viewport_resize.h"

namespace AE::Editor {
namespace {

TEST(ViewportResizeTest, ThePictureIsAlwaysTheRectsExactSizeInPixels) {
    ViewportResizeInput in;
    in.rectWidth = 800.0F;
    in.rectHeight = 450.0F;
    in.pixelsPerUnit = 1.5F;
    in.lastWidth = 640.0F;
    in.lastHeight = 360.0F;
    const ViewportResizePlan plan = PlanViewportResize(in);
    EXPECT_EQ(plan.renderWidth, 1200.0F);
    EXPECT_EQ(plan.renderHeight, 675.0F);
    EXPECT_TRUE(plan.remake);
    EXPECT_EQ(plan.shownWidth, 800.0F);
    EXPECT_EQ(plan.shownHeight, 450.0F);
}

TEST(ViewportResizeTest, EveryChangeOfTheRectFollowsAtOnceWithTheAspectOfTheRect) {
    ViewportResizeInput in;
    in.pixelsPerUnit = 2.0F;
    in.lastWidth = 2400.0F;
    in.lastHeight = 1000.0F;
    // A divider dragged a little at a time: each step is the picture's size, never an older one.
    for (float width = 1000.0F; width > 700.0F; width -= 37.0F) {
        in.rectWidth = width;
        in.rectHeight = 500.0F;
        const ViewportResizePlan plan = PlanViewportResize(in);
        EXPECT_EQ(plan.renderWidth, std::floor(width * 2.0F));
        EXPECT_EQ(plan.renderHeight, 1000.0F);
        EXPECT_EQ(plan.shownWidth, width);
        EXPECT_EQ(plan.shownHeight, 500.0F);
        EXPECT_TRUE(plan.remake);
        in.lastWidth = plan.renderWidth;
        in.lastHeight = plan.renderHeight;
    }
}

TEST(ViewportResizeTest, ASizeThatDidNotChangeIsNotRemade) {
    ViewportResizeInput in;
    in.rectWidth = 640.0F;
    in.rectHeight = 360.0F;
    in.lastWidth = 640.0F;
    in.lastHeight = 360.0F;
    const ViewportResizePlan plan = PlanViewportResize(in);
    EXPECT_FALSE(plan.remake);
    EXPECT_EQ(plan.shownWidth, 640.0F);
}

TEST(ViewportResizeTest, ATinyRectIsNeverZero) {
    ViewportResizeInput in;
    in.rectWidth = 0.2F;
    in.rectHeight = 0.2F;
    const ViewportResizePlan plan = PlanViewportResize(in);
    EXPECT_GE(plan.renderWidth, 1.0F);
    EXPECT_GE(plan.renderHeight, 1.0F);
}

TEST(ViewportResizeTest, LowerResolutionTrialDoesNotReplaceProfileDefaults) {
    using Profile = Platform::RendererProfile;
    EXPECT_FLOAT_EQ(ViewportProfileScale(Profile::Compatibility, false), 0.85F);
    EXPECT_FLOAT_EQ(ViewportProfileScale(Profile::Compatibility, true), 0.82F);
    EXPECT_FLOAT_EQ(ViewportProfileScale(Profile::Mobile, false), 0.95F);
    EXPECT_FLOAT_EQ(ViewportProfileScale(Profile::Mobile, true), 0.92F);
    EXPECT_FLOAT_EQ(ViewportProfileScale(Profile::ForwardPlus, false), 1.0F);
    EXPECT_FLOAT_EQ(ViewportProfileScale(Profile::ForwardPlus, true), 1.0F);
}

TEST(ViewportResizeTest, FirstFrameAfterProfileSwitchMapsFarEdgeUsingRoundedTargetSize) {
    using Profile = Platform::RendererProfile;
    constexpr float dpi = 1.25F;
    constexpr Math::Vector2 origin{133.75F, 92.5F};
    ViewportResizeInput in{981.0F, 497.0F, 1.0F};
    for (const auto profile : {Profile::Compatibility, Profile::Mobile, Profile::ForwardPlus}) {
        for (const bool trial : {false, true}) {
            const Math::Vector2 extent{in.rectWidth * dpi, in.rectHeight * dpi};
            const float scale = ViewportProfileScale(profile, trial);
            in.pixelsPerUnit = dpi * scale;
            const auto plan = PlanViewportResize(in);
            EditorViewportInput input;
            input.dpiScale = dpi;
            input.imageOrigin = origin;
            input.mousePos = origin + extent * 0.999F;
            input.mouseDelta = {4.0F, 3.0F};
            input.pressPos[0] = input.mousePos - input.mouseDelta;
            input.dragDistance[0] = 5.0F;
            input.down[0] = true;
            MapViewportInputToRenderTarget(input, extent, plan, scale);
            EXPECT_NEAR(input.LocalMouse().x, plan.renderWidth * 0.999F, 0.001F);
            EXPECT_NEAR(input.LocalMouse().y, plan.renderHeight * 0.999F, 0.001F);
            const auto drag = input.DragDelta(EditorViewportInput::Button::Left);
            EXPECT_NEAR(drag.x, input.mouseDelta.x, 0.001F);
            EXPECT_NEAR(drag.y, input.mouseDelta.y, 0.001F);
            EXPECT_FLOAT_EQ(input.dragDistance[0], 5.0F * scale);
            EXPECT_FLOAT_EQ(input.dpiScale, dpi * scale);
            in.rectWidth -= 17.0F; // resize while switching profiles and trial settings
            in.lastWidth = plan.renderWidth;
            in.lastHeight = plan.renderHeight;
        }
    }
}

} // namespace
} // namespace AE::Editor
