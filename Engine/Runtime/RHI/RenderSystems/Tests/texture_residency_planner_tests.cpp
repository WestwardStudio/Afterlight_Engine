// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "texture_residency_planner.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <vector>

namespace AE::Render::Tests {
namespace {

TextureResidencyRequest MakeRequest(const std::uint32_t width, const std::uint32_t height,
                                    const std::uint32_t mipLevels, const float screenSizePixels,
                                    const float importance = 1.0F,
                                    const std::uint32_t currentResidentMip = 0U) {
    TextureResidencyRequest request;
    request.width = width;
    request.height = height;
    request.mipLevels = mipLevels;
    request.screenSizePixels = screenSizePixels;
    request.importance = importance;
    request.currentResidentMip = currentResidentMip;
    return request;
}

} // namespace

TEST(TextureResidencyPlannerTest, ResidentTexelCountHalvesPerLevelAndClampsToOneTexel) {
    EXPECT_EQ(ResidentTexelCount(1024U, 1024U, 0U), 1024U * 1024U);
    EXPECT_EQ(ResidentTexelCount(1024U, 1024U, 1U), 512U * 512U);
    EXPECT_EQ(ResidentTexelCount(1024U, 512U, 1U), 512U * 256U);
    EXPECT_EQ(ResidentTexelCount(1024U, 1024U, 20U), 1U); // clamped to 1x1
    EXPECT_EQ(ResidentTexelCount(1U, 1U, 0U), 1U);
    EXPECT_EQ(ResidentTexelCount(0U, 0U, 0U), 1U); // degenerate still yields a texel
}

TEST(TextureResidencyPlannerTest, InvisibleOrInvalidTextureKeepsSmallestMip) {
    const std::vector<TextureResidencyRequest> requests{
        MakeRequest(1024U, 1024U, 11U, 0.0F),         // not visible
        MakeRequest(0U, 0U, 11U, 512.0F),             // zero size
        MakeRequest(1024U, 1024U, 11U, 512.0F, 0.0F), // zero importance
    };
    const auto planned = PlanTextureResidency(requests, {});
    ASSERT_EQ(planned.size(), 3U);
    EXPECT_EQ(planned[0], 10U);
    EXPECT_EQ(planned[1], 10U);
    EXPECT_EQ(planned[2], 10U);
}

TEST(TextureResidencyPlannerTest, OneToOneCoverageKeepsCurrentLevel) {
    const std::vector<TextureResidencyRequest> requests{MakeRequest(1024U, 1024U, 11U, 1024.0F, 1.0F, 0U)};
    const auto planned = PlanTextureResidency(requests, {});
    EXPECT_EQ(planned[0], 0U);
}

TEST(TextureResidencyPlannerTest, UndersampledTexturePromotesOneLevel) {
    // 4096px on screen for a 1024 base: far more pixels than the current (mip 2 -> 256) level.
    const std::vector<TextureResidencyRequest> requests{MakeRequest(1024U, 1024U, 11U, 4096.0F, 1.0F, 2U)};
    const auto planned = PlanTextureResidency(requests, {});
    EXPECT_EQ(planned[0], 1U); // one step sharper, not a jump to 0
}

TEST(TextureResidencyPlannerTest, OversampledTextureDemotesOneLevel) {
    // 64px on screen for a 1024 base at full res: a much smaller level suffices.
    const std::vector<TextureResidencyRequest> requests{MakeRequest(1024U, 1024U, 11U, 64.0F, 1.0F, 0U)};
    const auto planned = PlanTextureResidency(requests, {});
    EXPECT_EQ(planned[0], 1U);
}

TEST(TextureResidencyPlannerTest, LevelsClampAtBothEnds) {
    const std::vector<TextureResidencyRequest> requests{
        MakeRequest(1024U, 1024U, 11U, 100000.0F, 1.0F, 0U), // wants sharper than 0 -> stays 0
        MakeRequest(1024U, 1024U, 11U, 1.0F, 1.0F, 10U),     // already smallest -> stays 10
    };
    const auto planned = PlanTextureResidency(requests, {});
    EXPECT_EQ(planned[0], 0U);
    EXPECT_EQ(planned[1], 10U);
}

TEST(TextureResidencyPlannerTest, PositiveLodBiasDemotesSooner) {
    TextureResidencyConfig config;
    config.lodBias = 3.0F; // 8x blurrier: the same on-screen size now accepts a coarser level
    const std::vector<TextureResidencyRequest> requests{MakeRequest(1024U, 1024U, 11U, 1024.0F, 1.0F, 0U)};
    const auto planned = PlanTextureResidency(requests, config);
    EXPECT_EQ(planned[0], 1U);
}

TEST(TextureResidencyPlannerTest, BudgetDemotesLeastImportantTexturesFirst) {
    // Two full-res 1024x1024 mip tails = 2,796,202 texels. Budget 1,900,000 forces exactly one
    // demotion, and the less important texture must be the one that yields.
    std::vector<TextureResidencyRequest> requests{
        MakeRequest(1024U, 1024U, 11U, 1024.0F, 1.0F, 0U), // importance 1 (low)
        MakeRequest(1024U, 1024U, 11U, 1024.0F, 5.0F, 0U), // importance 5 (high)
    };
    TextureResidencyConfig config;
    config.texelBudget = 1900000U;
    const auto planned = PlanTextureResidency(requests, config);
    ASSERT_EQ(planned.size(), 2U);
    EXPECT_EQ(planned[0], 1U) << "the low-importance texture is demoted";
    EXPECT_EQ(planned[1], 0U) << "the high-importance texture keeps full resolution";
}

TEST(TextureResidencyPlannerTest, UnlimitedBudgetNeverDemotes) {
    const std::vector<TextureResidencyRequest> requests{MakeRequest(1024U, 1024U, 11U, 1024.0F, 1.0F, 0U)};
    TextureResidencyConfig config;
    config.texelBudget = 0U;
    const auto planned = PlanTextureResidency(requests, config);
    EXPECT_EQ(planned[0], 0U);
}

TEST(TextureResidencyPlannerTest, UnreachableBudgetTerminatesAtSmallestLevels) {
    // A budget below even the smallest resident texels cannot be met; the planner must still
    // terminate and clamp every texture to its smallest level rather than loop forever.
    std::vector<TextureResidencyRequest> requests{
        MakeRequest(1024U, 1024U, 3U, 1024.0F, 1.0F, 0U),
        MakeRequest(1024U, 1024U, 3U, 1024.0F, 1.0F, 0U),
    };
    TextureResidencyConfig config;
    config.texelBudget = 1U;
    const auto planned = PlanTextureResidency(requests, config);
    EXPECT_EQ(planned[0], 2U);
    EXPECT_EQ(planned[1], 2U);
}

TEST(TextureResidencyPlannerTest, PlanningIsDeterministic) {
    const std::vector<TextureResidencyRequest> requests{
        MakeRequest(2048U, 1024U, 12U, 700.0F, 2.0F, 1U),
        MakeRequest(512U, 512U, 10U, 9000.0F, 1.0F, 3U),
        MakeRequest(256U, 256U, 9U, 0.0F, 1.0F, 0U),
    };
    TextureResidencyConfig config;
    config.texelBudget = 3'000'000U;
    const auto first = PlanTextureResidency(requests, config);
    const auto second = PlanTextureResidency(requests, config);
    EXPECT_EQ(first, second);
}

TEST(TextureResidencyPlannerTest, BudgetCountsEveryAllocatedMip) {
    EXPECT_EQ(ResidentMipTailTexelCount(1024U, 1024U, 0U, 11U), 1398101U);
    EXPECT_EQ(ResidentMipTailTexelCount(1024U, 1024U, 2U, 11U), 87381U);
    EXPECT_EQ(ResidentMipTailTexelCount(7U, 3U, 0U, 3U), 25U);
    TextureResidencyConfig config;
    config.texelBudget = 1100000U;
    auto planned = PlanTextureResidency(std::vector{MakeRequest(1024U, 1024U, 11U, 1024.0F)}, config);
    EXPECT_EQ(planned[0], 1U); // Base alone would fit, but the tail would not.
}

TEST(TextureResidencyPlannerTest, PromotionRespondsBeforeTwofoldUndersampling) {
    auto planned = PlanTextureResidency(std::vector{MakeRequest(1024U, 1024U, 11U, 350.0F, 1.0F, 2U)}, {});
    EXPECT_EQ(planned[0], 1U);
}

TEST(TextureResidencyPlannerTest, InvalidPriorityAndLargeDimensionsRemainBounded) {
    TextureResidencyConfig config;
    config.texelBudget = 1U;
    constexpr auto max = std::numeric_limits<std::uint32_t>::max();
    const auto requests = std::vector{
        MakeRequest(max, max, max, 1000.0F, 1.0F),
        MakeRequest(512U, 512U, 10U, 1000.0F, std::numeric_limits<float>::quiet_NaN())};
    auto planned = PlanTextureResidency(requests, config);
    EXPECT_EQ(planned[0], 31U);
    EXPECT_EQ(planned[1], 9U);
    EXPECT_EQ(ResidentMipTailTexelCount(max, max, 0U, max), std::numeric_limits<std::uint64_t>::max());
}

TEST(TextureResidencyPlannerTest, OrthographicProjectionPreservesActualPixelExtent) {
    const Math::Aabb box{{-0.25F, -0.5F, 0.2F}, {0.25F, 0.5F, 0.8F}};
    auto estimate = EstimateProjectedBoundsPixels(box, Math::Matrix4x4::Identity(), 1000, 500);
    ASSERT_TRUE(estimate);
    EXPECT_FLOAT_EQ(*estimate, 250.0F);
    const Math::Aabb huge{{-3.0F, -1.0F, 0.2F}, {3.0F, 1.0F, 0.8F}};
    estimate = EstimateProjectedBoundsPixels(huge, Math::Matrix4x4::Identity(), 1000, 500);
    ASSERT_TRUE(estimate);
    EXPECT_FLOAT_EQ(*estimate, 3000.0F);
}

TEST(TextureResidencyPlannerTest, PerspectiveDistanceAndNearPlaneAreConservative) {
    // Clip w = z, positive z is in front for this deliberately simple test projection.
    auto projection = Math::Matrix4x4::Identity();
    projection.m[3][2] = 1.0F;
    projection.m[3][3] = 0.0F;
    const Math::Aabb nearBox{{-1, -1, 2}, {1, 1, 3}};
    const Math::Aabb farBox{{-1, -1, 8}, {1, 1, 9}};
    const auto nearSize = EstimateProjectedBoundsPixels(nearBox, projection, 1000, 500);
    const auto farSize = EstimateProjectedBoundsPixels(farBox, projection, 1000, 500);
    ASSERT_TRUE(nearSize && farSize);
    EXPECT_FLOAT_EQ(*nearSize, 500.0F);
    EXPECT_FLOAT_EQ(*farSize, 125.0F);
    EXPECT_FALSE(EstimateProjectedBoundsPixels(Math::Aabb{{-1,-1,-1},{1,1,2}}, projection, 1000, 500));
    EXPECT_FALSE(EstimateProjectedBoundsPixels(farBox, projection, 0, 500));
    projection.m[0][0] = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(EstimateProjectedBoundsPixels(farBox, projection, 1000, 500));
}

} // namespace AE::Render::Tests
