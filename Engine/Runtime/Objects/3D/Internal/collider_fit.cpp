// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "collider_fit.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace AE::Scene {
namespace {

constexpr float kThinHalfExtent = 0.05F;

struct Bounds final {
    Math::Vector3 min{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                      std::numeric_limits<float>::max()};
    Math::Vector3 max{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
                      std::numeric_limits<float>::lowest()};
    [[nodiscard]] Math::Vector3 Center() const { return (min + max) * 0.5F; }
    [[nodiscard]] Math::Vector3 Half() const { return (max - min) * 0.5F; }
};

[[nodiscard]] Bounds MeasureMesh(const Asset::MeshAsset& mesh) {
    Bounds b;
    for (const Asset::MeshVertex& v : mesh.vertices) {
        const Math::Vector3& p = v.position;
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) {
            continue;
        }
        b.min = {std::min(b.min.x, p.x), std::min(b.min.y, p.y), std::min(b.min.z, p.z)};
        b.max = {std::max(b.max.x, p.x), std::max(b.max.y, p.y), std::max(b.max.z, p.z)};
    }
    return b;
}

/// True when every vertex has each coordinate at the bounding box's minimum or maximum: the mesh can
/// only be a box (a cube, a slab, a plane), however many vertices it repeats its corners in.
[[nodiscard]] bool IsBoxShaped(const Asset::MeshAsset& mesh, const Bounds& b) {
    const Math::Vector3 half = b.Half();
    const float tolerance = 1.0e-3F * std::max({half.x, half.y, half.z, 1.0e-3F});
    const auto atEdge = [tolerance](const float value, const float lo, const float hi) {
        return std::fabs(value - lo) <= tolerance || std::fabs(value - hi) <= tolerance;
    };
    for (const Asset::MeshVertex& v : mesh.vertices) {
        if (!atEdge(v.position.x, b.min.x, b.max.x) || !atEdge(v.position.y, b.min.y, b.max.y) ||
            !atEdge(v.position.z, b.min.z, b.max.z)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool FitBox(const Bounds& b, ColliderComponent& collider) {
    Math::Vector3 half = b.Half();
    Math::Vector3 center = b.Center();
    // A slab thinner than the collider can be is given thickness downwards, so its top - the face
    // something stands on - stays exactly where the mesh's is.
    if (half.y < kThinHalfExtent) {
        center.y -= kThinHalfExtent - half.y;
    }
    half.x = std::max(half.x, kThinHalfExtent);
    half.y = std::max(half.y, kThinHalfExtent);
    half.z = std::max(half.z, kThinHalfExtent);
    collider.convexPoints.clear();
    collider.compoundChildren.clear();
    const float offCentre = std::max({std::fabs(center.x), std::fabs(center.y), std::fabs(center.z)});
    if (offCentre <= 1.0e-4F) {
        collider.shapeType = ColliderShapeType::Box;
        collider.halfExtents = half;
        return true;
    }
    // A box has no offset of its own; a compound of one child is a box somewhere else.
    CompoundChildCollider child{};
    child.shapeType = ColliderShapeType::Box;
    child.localPosition = center;
    child.halfExtents = half;
    collider.shapeType = ColliderShapeType::Compound;
    collider.compoundChildren.push_back(child);
    collider.halfExtents = GetColliderLocalHalfExtents(collider);
    return true;
}

[[nodiscard]] bool FitHull(const Asset::MeshAsset& mesh, ColliderComponent& collider) {
    // An even spread of directions on a sphere (a Fibonacci spiral), plus the six axes so the box
    // corners of a boxy mesh are never missed. Each direction keeps the vertex furthest along it.
    constexpr std::size_t kDirections = 192U;
    std::vector<Math::Vector3> directions;
    directions.reserve(kDirections + 6U);
    directions.push_back({1.0F, 0.0F, 0.0F});
    directions.push_back({-1.0F, 0.0F, 0.0F});
    directions.push_back({0.0F, 1.0F, 0.0F});
    directions.push_back({0.0F, -1.0F, 0.0F});
    directions.push_back({0.0F, 0.0F, 1.0F});
    directions.push_back({0.0F, 0.0F, -1.0F});
    constexpr float kGolden = 2.39996323F;
    for (std::size_t i = 0U; i < kDirections; ++i) {
        const float y = 1.0F - 2.0F * (static_cast<float>(i) + 0.5F) / static_cast<float>(kDirections);
        const float r = std::sqrt(std::max(0.0F, 1.0F - y * y));
        const float a = kGolden * static_cast<float>(i);
        directions.push_back({r * std::cos(a), y, r * std::sin(a)});
    }
    std::vector<std::size_t> chosen;
    chosen.reserve(directions.size());
    for (const Math::Vector3& d : directions) {
        float best = std::numeric_limits<float>::lowest();
        std::size_t bestIndex = mesh.vertices.size();
        for (std::size_t i = 0U; i < mesh.vertices.size(); ++i) {
            const Math::Vector3& p = mesh.vertices[i].position;
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) {
                continue;
            }
            const float along = p.x * d.x + p.y * d.y + p.z * d.z;
            if (along > best) {
                best = along;
                bestIndex = i;
            }
        }
        if (bestIndex < mesh.vertices.size()) {
            chosen.push_back(bestIndex);
        }
    }
    std::sort(chosen.begin(), chosen.end());
    chosen.erase(std::unique(chosen.begin(), chosen.end()), chosen.end());
    if (chosen.size() < 4U) {
        return false;
    }
    collider.shapeType = ColliderShapeType::ConvexHull;
    collider.convexPoints.clear();
    collider.compoundChildren.clear();
    for (const std::size_t index : chosen) {
        collider.convexPoints.push_back(mesh.vertices[index].position);
    }
    collider.halfExtents = GetColliderLocalHalfExtents(collider);
    return IsColliderComponentValid(collider);
}

[[nodiscard]] bool IsCentred(const Bounds& b) {
    const Math::Vector3 half = b.Half();
    const Math::Vector3 center = b.Center();
    return std::fabs(center.x) <= 0.02F * std::max(half.x, 1.0e-3F) + 1.0e-4F &&
           std::fabs(center.z) <= 0.02F * std::max(half.z, 1.0e-3F) + 1.0e-4F;
}

[[nodiscard]] bool FitSurface(const Asset::MeshAsset& mesh, const Bounds& b, ColliderComponent& collider) {
    if (mesh.indices.size() < 3U) {
        return false;
    }
    const float halfX = std::max(std::max(std::fabs(b.min.x), std::fabs(b.max.x)), 1.0e-3F);
    const float halfZ = std::max(std::max(std::fabs(b.min.z), std::fabs(b.max.z)), 1.0e-3F);
    // Enough samples to follow the mesh's own detail, never past the collider limit.
    const std::size_t triangles = mesh.indices.size() / 3U;
    const auto samples = static_cast<std::uint32_t>(std::clamp<std::size_t>(
        static_cast<std::size_t>(std::sqrt(static_cast<double>(triangles))) * 2U + 1U, 17U,
        kMaximumColliderHeightfieldDimension));
    const float cellX = 2.0F * halfX / static_cast<float>(samples - 1U);
    const float cellZ = 2.0F * halfZ / static_cast<float>(samples - 1U);
    std::vector<float> heights(static_cast<std::size_t>(samples) * samples, std::numeric_limits<float>::lowest());
    const auto toGrid = [&](const float x, const float z, float& gx, float& gz) {
        gx = (x + halfX) / cellX;
        gz = (z + halfZ) / cellZ;
    };
    for (std::size_t t = 0U; t + 2U < mesh.indices.size(); t += 3U) {
        const Math::Vector3& a = mesh.vertices[mesh.indices[t]].position;
        const Math::Vector3& bb = mesh.vertices[mesh.indices[t + 1U]].position;
        const Math::Vector3& c = mesh.vertices[mesh.indices[t + 2U]].position;
        float ax, az, bx, bz, cx, cz;
        toGrid(a.x, a.z, ax, az);
        toGrid(bb.x, bb.z, bx, bz);
        toGrid(c.x, c.z, cx, cz);
        const float denom = (bz - cz) * (ax - cx) + (cx - bx) * (az - cz);
        if (std::fabs(denom) < 1.0e-12F) {
            continue; // edge-on: covers no area from above
        }
        const int minCol = std::max(0, static_cast<int>(std::floor(std::min({ax, bx, cx}))));
        const int maxCol = std::min(static_cast<int>(samples) - 1, static_cast<int>(std::ceil(std::max({ax, bx, cx}))));
        const int minRow = std::max(0, static_cast<int>(std::floor(std::min({az, bz, cz}))));
        const int maxRow = std::min(static_cast<int>(samples) - 1, static_cast<int>(std::ceil(std::max({az, bz, cz}))));
        for (int row = minRow; row <= maxRow; ++row) {
            for (int col = minCol; col <= maxCol; ++col) {
                const float px = static_cast<float>(col);
                const float pz = static_cast<float>(row);
                const float w0 = ((bz - cz) * (px - cx) + (cx - bx) * (pz - cz)) / denom;
                const float w1 = ((cz - az) * (px - cx) + (ax - cx) * (pz - cz)) / denom;
                const float w2 = 1.0F - w0 - w1;
                constexpr float kEdge = -1.0e-4F;
                if (w0 < kEdge || w1 < kEdge || w2 < kEdge) {
                    continue;
                }
                const float y = w0 * a.y + w1 * bb.y + w2 * c.y;
                float& cell = heights[static_cast<std::size_t>(row) * samples + static_cast<std::size_t>(col)];
                cell = std::max(cell, y);
            }
        }
    }
    // Where the mesh has no surface (a hole, an edge the grid just misses) the ground is the mesh's
    // lowest point, so nothing floats and nothing is a pit.
    for (float& h : heights) {
        if (h == std::numeric_limits<float>::lowest()) {
            h = b.min.y;
        }
    }
    collider.shapeType = ColliderShapeType::Heightfield;
    collider.convexPoints.clear();
    collider.compoundChildren.clear();
    collider.heightfield.columns = samples;
    collider.heightfield.rows = samples;
    collider.heightfield.cellSizeX = cellX;
    collider.heightfield.cellSizeZ = cellZ;
    collider.heightfield.heights = std::move(heights);
    collider.halfExtents = GetColliderLocalHalfExtents(collider);
    return IsColliderComponentValid(collider);
}

} // namespace

ColliderFitResult FitColliderToMesh(const Asset::MeshAsset& mesh, ColliderFitMode mode,
                                       ColliderComponent& collider) {
    ColliderFitResult result{};
    if (mesh.vertices.empty() || mesh.indices.size() < 3U) {
        result.note = "The mesh has no triangles to fit.";
        return result;
    }
    const Bounds b = MeasureMesh(mesh);
    if (b.min.x > b.max.x) {
        result.note = "The mesh has no usable vertices.";
        return result;
    }
    const Math::Vector3 half = b.Half();
    ColliderComponent fitted = collider;
    const auto finish = [&](const ColliderFitMode used, const bool ok) {
        if (ok && IsColliderComponentValid(fitted)) {
            collider = std::move(fitted);
            result.fitted = true;
            result.mode = used;
        }
        return result;
    };
    if (mode == ColliderFitMode::Auto) {
        const float span = std::max(half.x, half.z);
        if (IsBoxShaped(mesh, b)) {
            mode = ColliderFitMode::Box;
        } else if (half.y < 0.35F * span && IsCentred(b)) {
            mode = ColliderFitMode::Surface;
        } else {
            mode = ColliderFitMode::ConvexHull;
        }
    }
    switch (mode) {
    case ColliderFitMode::Box:
        return finish(ColliderFitMode::Box, FitBox(b, fitted));
    case ColliderFitMode::Surface:
        if (!IsCentred(b)) {
            result.note = "The mesh is not centred on its origin, so a surface cannot follow it. Move the mesh's "
                          "pivot to its middle, or use Convex Hull.";
            return result;
        }
        return finish(ColliderFitMode::Surface, FitSurface(mesh, b, fitted));
    case ColliderFitMode::ConvexHull:
    case ColliderFitMode::Auto:
    default:
        return finish(ColliderFitMode::ConvexHull, FitHull(mesh, fitted));
    }
}

} // namespace AE::Scene
