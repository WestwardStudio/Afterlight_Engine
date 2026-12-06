// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <string_view>

#include "collider_component.h"
#include "mesh_asset.h"
#include "vector3.h"

namespace AE::Scene {

/// How a collider is made to match a mesh.
enum class ColliderFitMode : std::uint8_t {
    /// Picks the best of the others for this mesh (see FitColliderToMesh).
    Auto = 0,
    /// The mesh's bounding box.
    Box = 1,
    /// A convex hull of the mesh's extreme points: right for rocks, props, ramps and anything solid.
    ConvexHull = 2,
    /// The mesh's top surface sampled into a heightfield: right for floors, ground and hills, where
    /// something walks on the mesh and never underneath it.
    Surface = 3,
};

struct ColliderFitResult final {
    bool fitted = false;
    /// What was used (never Auto when `fitted`).
    ColliderFitMode mode = ColliderFitMode::Auto;
    /// Why nothing was fitted, or what to know about the fit; empty when it is exactly as asked.
    std::string_view note{};
};

/// Makes `collider` match `mesh` in the mesh's own space (the collider sits on the same entity as the
/// mesh, so the two share an origin). Only the shape and its payload change; layer, mask, friction,
/// restitution, density and the disabled flag stay as the author set them.
///
/// Auto reads the mesh: one whose every vertex sits on its bounding box (a cube, a slab, a plane) is a
/// Box; a wide, low mesh centred on its origin is a Surface; anything else is a ConvexHull.
///
/// Surface needs the mesh centred on its origin horizontally (a heightfield is centred on the entity);
/// asked for explicitly on an off-centre mesh it returns not fitted with a note saying so, and Auto goes
/// on to ConvexHull. A hull keeps at most `kMaximumColliderConvexPoints` points, chosen as the furthest
/// ones in an even spread of directions, so a dense mesh costs the same as a sparse one.
[[nodiscard]] ColliderFitResult FitColliderToMesh(const Asset::MeshAsset& mesh, ColliderFitMode mode,
                                                     ColliderComponent& collider);

} // namespace AE::Scene
