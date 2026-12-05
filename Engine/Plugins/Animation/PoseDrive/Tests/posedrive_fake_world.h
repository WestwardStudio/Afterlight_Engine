// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_environment.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace AE::PoseDrive::Testing {

/// A world of axis-aligned boxes that answers rays, for tests of the environment probes.
class FakeWorld final {
public:
    struct Box final {
        Math::Vector3 min;
        Math::Vector3 max;
    };

    void Add(const Math::Vector3& min, const Math::Vector3& max) {
        m_boxes.push_back(Box{min, max});
    }
    void Clear() {
        m_boxes.clear();
    }

    [[nodiscard]] bool Cast(const Math::Vector3& origin, const Math::Vector3& direction, const float maxDistance,
                            ProbeHit& hit) const {
        float best = maxDistance;
        bool found = false;
        for (const Box& box : m_boxes) {
            float enter = 0.0F;
            float leave = best;
            Math::Vector3 normal;
            bool miss = false;
            const float o[3] = {origin.x, origin.y, origin.z};
            const float d[3] = {direction.x, direction.y, direction.z};
            const float lo[3] = {box.min.x, box.min.y, box.min.z};
            const float hi[3] = {box.max.x, box.max.y, box.max.z};
            for (int axis = 0; axis < 3 && !miss; ++axis) {
                if (std::fabs(d[axis]) < 1.0e-8F) {
                    miss = o[axis] < lo[axis] || o[axis] > hi[axis];
                    continue;
                }
                const float t1 = (lo[axis] - o[axis]) / d[axis];
                const float t2 = (hi[axis] - o[axis]) / d[axis];
                const float near = std::min(t1, t2);
                const float far = std::max(t1, t2);
                if (near > enter) {
                    enter = near;
                    normal = Math::Vector3{};
                    (axis == 0 ? normal.x : axis == 1 ? normal.y : normal.z) = d[axis] > 0.0F ? -1.0F : 1.0F;
                }
                leave = std::min(leave, far);
                miss = enter > leave;
            }
            if (!miss && enter <= best) {
                best = enter;
                found = true;
                hit.distance = enter;
                hit.point = Math::Vector3{origin.x + direction.x * enter, origin.y + direction.y * enter, origin.z + direction.z * enter};
                hit.normal = normal;
            }
        }
        return found;
    }

private:
    std::vector<Box> m_boxes;
};

} // namespace AE::PoseDrive::Testing
