// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "texture_residency_planner.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <limits>

namespace AE::Render {

namespace {

[[nodiscard]] std::uint32_t ShrinkToMip(const std::uint32_t dimension, const std::uint32_t mipLevel) noexcept {
    // A mip chain halves each level and never goes below 1 texel per dimension.
    return mipLevel >= 32U ? 1U : std::max<std::uint32_t>(1U, dimension >> mipLevel);
}

[[nodiscard]] std::uint32_t ClampMip(const std::uint32_t mipLevel, const std::uint32_t mipLevels) noexcept {
    return std::min(mipLevel, mipLevels == 0U ? 0U : mipLevels - 1U);
}

[[nodiscard]] std::uint64_t SaturatingAdd(std::uint64_t lhs, std::uint64_t rhs) noexcept {
    return rhs > std::numeric_limits<std::uint64_t>::max() - lhs
               ? std::numeric_limits<std::uint64_t>::max() : lhs + rhs;
}

[[nodiscard]] float ValidPriority(float importance) noexcept {
    return std::isfinite(importance) ? std::max(0.0F, importance) : 0.0F;
}

} // namespace

std::uint64_t ResidentTexelCount(const std::uint32_t width, const std::uint32_t height,
                                 const std::uint32_t mipLevel) noexcept {
    return static_cast<std::uint64_t>(ShrinkToMip(width, mipLevel)) *
           static_cast<std::uint64_t>(ShrinkToMip(height, mipLevel));
}

std::uint64_t ResidentMipTailTexelCount(const std::uint32_t width, const std::uint32_t height,
                                        const std::uint32_t firstMip, const std::uint32_t mipLevels) noexcept {
    const auto levels = std::max(1U, mipLevels);
    const auto first = ClampMip(firstMip, levels);
    std::uint64_t sum = 0U;
    // At level 32 every uint32 dimension has reached one texel. Count the remainder in bulk.
    const auto end = std::min(levels, 32U);
    for (auto level = first; level < end; ++level) {
        sum = SaturatingAdd(sum, ResidentTexelCount(width, height, level));
    }
    return SaturatingAdd(sum, levels > std::max(first, end) ? levels - std::max(first, end) : 0U);
}

std::optional<float> EstimateProjectedBoundsPixels(
    const Math::Aabb& bounds, const Math::Matrix4x4& clip, const std::uint32_t viewportWidth,
    const std::uint32_t viewportHeight) noexcept {
    if (viewportWidth == 0U || viewportHeight == 0U ||
        !(bounds.min.x <= bounds.max.x && bounds.min.y <= bounds.max.y && bounds.min.z <= bounds.max.z)) {
        return std::nullopt;
    }
    double minX = std::numeric_limits<double>::infinity(), minY = minX;
    double maxX = -minX, maxY = -minX;
    for (unsigned corner = 0U; corner < 8U; ++corner) {
        const double x = corner & 1U ? bounds.max.x : bounds.min.x;
        const double y = corner & 2U ? bounds.max.y : bounds.min.y;
        const double z = corner & 4U ? bounds.max.z : bounds.min.z;
        const auto row = [&](unsigned index) {
            return clip.m[index][0] * x + clip.m[index][1] * y + clip.m[index][2] * z + clip.m[index][3];
        };
        const double w = row(3U), depth = row(2U);
        // Never downgrade a box intersecting the near plane, including an eye-inside box.
        if (!std::isfinite(w) || !std::isfinite(depth) || w <= 1.0e-6 || depth < 0.0) return std::nullopt;
        const double nx = row(0U) / w, ny = row(1U) / w;
        if (!std::isfinite(nx) || !std::isfinite(ny)) return std::nullopt;
        minX = std::min(minX, nx); maxX = std::max(maxX, nx);
        minY = std::min(minY, ny); maxY = std::max(maxY, ny);
    }
    // Preserve extent outside the viewport. Clamping each corner would underestimate a large
    // surface that fills the camera, where a tiny UV fraction can occupy the whole display.
    const double pixels = std::max((maxX - minX) * 0.5 * viewportWidth,
                                   (maxY - minY) * 0.5 * viewportHeight);
    if (!std::isfinite(pixels) || pixels > std::numeric_limits<float>::max()) return std::nullopt;
    return static_cast<float>(std::max(1.0, pixels));
}

std::vector<std::uint32_t> PlanTextureResidency(std::span<const TextureResidencyRequest> requests,
                                                const TextureResidencyConfig& config) {
    std::vector<std::uint32_t> planned(requests.size(), 0U);
    const float lodScale = std::exp2(std::isfinite(config.lodBias) ? std::clamp(config.lodBias, -32.0F, 32.0F) : 0.0F);

    for (std::size_t i = 0; i < requests.size(); ++i) {
        const TextureResidencyRequest& request = requests[i];
        const std::uint32_t mipLevels = std::clamp(request.mipLevels, 1U, 32U);
        const std::uint32_t current = ClampMip(request.currentResidentMip, mipLevels);
        const std::uint64_t baseExtent = std::max(request.width, request.height);

        if (baseExtent == 0U || !std::isfinite(request.screenSizePixels) || request.screenSizePixels <= 0.0F || ValidPriority(request.importance) <= 0.0F) {
            planned[i] = mipLevels - 1U; // invisible/invalid: keep only the smallest level
            continue;
        }

        // Positive lodBias makes the texture appear smaller on screen, so a coarser resident level
        // satisfies coverage (blurrier / less memory). Importance scales the opposite way.
        float effectiveScreen = request.screenSizePixels * request.importance / lodScale;
        if (effectiveScreen < 1.0F) {
            effectiveScreen = 1.0F;
        }

        const float sizeAtCurrent = static_cast<float>(ShrinkToMip(static_cast<std::uint32_t>(baseExtent), current));
        std::uint32_t desired = current;

        // Undersampled: the texture covers far more pixels than the current level provides.
        if (current > 0U && effectiveScreen >= sizeAtCurrent * (1.0F + std::max(0.0F, config.upgradeThreshold))) {
            desired = current - 1U;
        } else if (current + 1U < mipLevels &&
                   effectiveScreen <= sizeAtCurrent * 0.5F / (1.0F + std::max(0.0F, config.demoteThreshold))) {
            desired = current + 1U; // oversampled: a smaller level is enough
        }
        planned[i] = desired;
    }

    if (config.texelBudget == 0U || requests.empty()) {
        return planned;
    }

    auto totalTexels = [&]() {
        std::uint64_t sum = 0U;
        for (std::size_t i = 0; i < requests.size(); ++i) {
            sum = SaturatingAdd(sum, ResidentMipTailTexelCount(requests[i].width, requests[i].height, planned[i], std::clamp(requests[i].mipLevels, 1U, 32U)));
        }
        return sum;
    };

    std::uint64_t resident = totalTexels();
    if (resident <= config.texelBudget) {
        return planned;
    }

    // Demote the least-important textures first (ties: already-blurriest first) until within budget.
    std::vector<std::size_t> order(requests.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](const std::size_t lhs, const std::size_t rhs) {
        if (ValidPriority(requests[lhs].importance) != ValidPriority(requests[rhs].importance)) {
            return ValidPriority(requests[lhs].importance) < ValidPriority(requests[rhs].importance);
        }
        return planned[lhs] > planned[rhs];
    });

    bool demotedAny = true;
    while (resident > config.texelBudget && demotedAny) {
        demotedAny = false;
        for (const std::size_t index : order) {
            const std::uint32_t mipLevels = std::clamp(requests[index].mipLevels, 1U, 32U);
            if (planned[index] + 1U >= mipLevels) {
                continue;
            }
            const auto removed = ResidentTexelCount(requests[index].width, requests[index].height, planned[index]);
            ++planned[index];
            resident = resident == std::numeric_limits<std::uint64_t>::max()
                           ? totalTexels() : resident - removed;
            demotedAny = true;
            if (resident <= config.texelBudget) {
                break;
            }
        }
    }
    return planned;
}

} // namespace AE::Render
