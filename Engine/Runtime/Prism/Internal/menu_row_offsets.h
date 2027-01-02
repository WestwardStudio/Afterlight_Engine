// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

namespace prism::detail {

// Immutable row geometry between changes to the menu contents or UI density.
// Large asset pickers must not walk invisible rows on every pointer move or
// repaint. A prefix array handles mixed-height headings/separators exactly.
class MenuRowOffsets {
public:
  template<class Height> void rebuild(std::size_t count, Height height) {
    m_offsets.resize(count + 1);
    m_offsets[0] = 0.f;
    for (std::size_t i = 0; i < count; ++i) m_offsets[i + 1] = m_offsets[i] + height(i);
  }
  std::size_t count() const { return m_offsets.size() - 1; }
  float total() const { return m_offsets.back(); }
  float top(std::size_t i) const { return m_offsets[i]; }
  float height(std::size_t i) const { return m_offsets[i + 1] - m_offsets[i]; }
  int rowAt(float y) const {
    if (y < 0.f || y >= total()) return -1;
    return static_cast<int>(std::upper_bound(m_offsets.begin(), m_offsets.end(), y) - m_offsets.begin() - 1);
  }
  // Inclusive clipping matches the previous paint loop at exact row edges.
  std::pair<std::size_t, std::size_t> visible(float begin, float end) const {
    if (end < begin || end < 0.f || begin > total()) return {0, 0};
    const auto first = std::lower_bound(m_offsets.begin() + 1, m_offsets.end(), begin);
    const auto last = std::upper_bound(m_offsets.begin(), m_offsets.end(), end);
    return {static_cast<std::size_t>(first - m_offsets.begin() - 1),
            std::min(count(), static_cast<std::size_t>(last - m_offsets.begin()))};
  }
private:
  std::vector<float> m_offsets{0.f};
};

} // namespace prism::detail
