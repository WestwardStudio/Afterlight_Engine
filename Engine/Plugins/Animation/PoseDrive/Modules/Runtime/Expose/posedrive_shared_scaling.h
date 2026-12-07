// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_database_builder.h"

#include <cstdint>
#include <span>
#include <vector>

namespace AE::PoseDrive {

// Every database normalizes its rows with the mean and spread of its own clips, so the same pose lands on different
// numbers in two databases and a search cost from one is not comparable with a cost from the other. A shared scaling
// is one set of means and spreads (one per feature dimension) that several databases of the same layout are built
// with. Their rows then live in one space: the Pose Router can compare the best cost of two databases, and a pose
// searched in either measures the same distance.

struct SharedScaling final {
    /// The layout (channels, offsets, joints) the numbers belong to; a database of another layout refuses them.
    std::uint64_t layoutHash = 0U;
    std::vector<float> means;
    std::vector<float> stds;
};

/// The scaling a built database uses.
[[nodiscard]] SharedScaling ScalingOf(const PoseDatabase& database);

/// True when `scaling` can normalize a database of `compiled`: same layout, one finite mean and one finite positive
/// spread per dimension.
[[nodiscard]] bool ScalingFits(const SharedScaling& scaling, const CompiledSchema& compiled) noexcept;

/// The scaling of all `clips` taken together, as if they were one database: build once from the union, and give the
/// result to the builds of each database (`BuildOptions::scaling`). `problem` says what refused when the result is
/// null-sized (empty `means`).
[[nodiscard]] SharedScaling MakeSharedScaling(const PoseSchema& schema, std::span<const BuildClip> clips,
                                              const BuildOptions& options, std::string& problem);

} // namespace AE::PoseDrive
