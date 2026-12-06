// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_shared_scaling.h"

#include <cmath>

namespace AE::PoseDrive {

SharedScaling ScalingOf(const PoseDatabase& database) {
    SharedScaling scaling;
    if (!database.IsLoaded()) {
        return scaling;
    }
    scaling.layoutHash = database.LayoutHash();
    const std::uint32_t dims = database.Dimensions();
    scaling.means.reserve(dims);
    scaling.stds.reserve(dims);
    for (std::uint32_t d = 0U; d < dims; ++d) {
        const DatabaseDimension dimension = database.Dimension(d);
        scaling.means.push_back(dimension.mean);
        scaling.stds.push_back(dimension.std);
    }
    return scaling;
}

bool ScalingFits(const SharedScaling& scaling, const CompiledSchema& compiled) noexcept {
    if (scaling.layoutHash != compiled.layoutHash || scaling.means.size() != compiled.dimensions ||
        scaling.stds.size() != compiled.dimensions) {
        return false;
    }
    for (std::size_t d = 0U; d < scaling.means.size(); ++d) {
        if (!std::isfinite(scaling.means[d]) || !std::isfinite(scaling.stds[d]) || scaling.stds[d] <= 0.0F) {
            return false;
        }
    }
    return true;
}

SharedScaling MakeSharedScaling(const PoseSchema& schema, const std::span<const BuildClip> clips,
                                const BuildOptions& options, std::string& problem) {
    problem.clear();
    BuildOptions own = options;
    own.scaling = nullptr;
    own.index = IndexChoice::Linear;
    own.control = nullptr;
    PoseDatabase pooled;
    const BuildResult built = BuildPoseDatabase(schema, clips, own, pooled);
    if (!built.IsOk()) {
        problem = built.message;
        return {};
    }
    return ScalingOf(pooled);
}

} // namespace AE::PoseDrive
