// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include "prism/Widget.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>

namespace AE::Editor {

/// The tile grid: tiles fill each row edge to edge and re-flow with the width. A narrow area still
/// fits at least kMinColumns tiles (they shrink, never below kMinTile); a wide one fits as
/// many of the chosen size as there is room for. List rows keep their height and fill columns.
class TileGrid final : public prism::Widget {
public:
    static constexpr int kMinColumns = 4;
    static constexpr float kMinTile = 56.0F;
    static constexpr float kGap = 6.0F;

    using Factory = std::function<prism::Ref<prism::Widget>(std::size_t)>;
    using Pinned = std::function<bool(const prism::Widget*)>;
    TileGrid(prism::Vec2 base, bool rows, std::size_t count, Factory factory, Pinned pinned)
        : m_base(base), m_rows(rows), m_count(count), m_factory(std::move(factory)), m_pinned(std::move(pinned)) {}

    /// Columns and tile width for a row `width` wide.
    [[nodiscard]] static std::pair<int, float> Fit(const float width, const float baseWidth, const bool rows) {
        const float gap = rows ? 2.0F : kGap;
        // Rounded, not floored: a few pixels less width must not drop a column and make every tile a quarter bigger.
        int columns = std::max(1, static_cast<int>(rows ? std::floor((width + gap) / (baseWidth + gap)) : std::round((width + gap) / (baseWidth + gap))));
        if (!rows) {
            columns = std::max(columns, kMinColumns);
            const int fitMin = std::max(1, static_cast<int>(std::floor((width + gap) / (kMinTile + gap))));
            columns = std::min(columns, std::max(1, fitMin));
        }
        const float tile = std::max(rows ? 120.0F : kMinTile, (width - gap * static_cast<float>(columns - 1)) /
                                                                       static_cast<float>(columns));
        return {columns, tile};
    }

    prism::Vec2 measure(const prism::Vec2 avail) override {
        const float width = std::max(avail.x, 1.0F);
        const auto [columns, tile] = Fit(width, m_base.x, m_rows);
        const float tileH = m_rows ? m_base.y : std::floor(tile * (m_base.y / m_base.x));
        const int count = static_cast<int>(m_count);
        const int lines = (count + columns - 1) / std::max(1, columns);
        const float gap = m_rows ? 1.0F : kGap;
        return m_desired = constrain(prism::Vec2(width, lines > 0 ? lines * tileH + (lines - 1) * gap : 0.0F));
    }
    void arrange(const prism::Rect r) override {
        m_rect = r;
        const auto [columns, tile] = Fit(r.w, m_base.x, m_rows);
        const float tileH = m_rows ? m_base.y : std::floor(tile * (m_base.y / m_base.x));
        const float gapX = m_rows ? 2.0F : kGap;
        const float gapY = m_rows ? 1.0F : kGap;
        const auto view = parent() ? parent()->rect() : r;
        const float stride = tileH + gapY;
        // One extra line at each edge absorbs fractional scroll offsets. Never
        // rebind an existing widget to another entry during a tap or drag.
        const int first = std::max(0, static_cast<int>(std::floor((view.y - r.y) / stride)) - 1);
        const int end = std::max(first, static_cast<int>(std::ceil((view.bottom() - r.y) / stride)) + 1);
        const auto beginIndex = std::min(m_count, static_cast<std::size_t>(first) * columns);
        const auto endIndex = std::min(m_count, static_cast<std::size_t>(end) * columns);
        bool changed = false;
        for (auto it = m_live.begin(); it != m_live.end();) {
            const auto* child = it->second.get();
            if ((it->first < beginIndex || it->first >= endIndex) && !child->focused() &&
                !(m_pinned && m_pinned(child))) {
                removeChild(child);
                it = m_live.erase(it);
                changed = true;
            } else ++it;
        }
        for (auto i = beginIndex; i < endIndex; ++i) {
            if (m_live.contains(i)) continue;
            auto child = m_factory(i);
            addChild(child);
            m_live.emplace(i, std::move(child));
            changed = true;
        }
        std::size_t order = 0;
        for (const auto& [i, child] : m_live) {
            if (changed) m_children[order++] = child; // preserve traversal order on reverse scroll
            const auto col = i % columns;
            const auto line = i / columns;
            child->measure({tile, tileH});
            child->arrange({std::floor(r.x + col * (tile + gapX)), std::floor(r.y + line * stride),
                            std::floor(tile), tileH});
        }
    }

private:
    prism::Vec2 m_base;
    bool m_rows;
    std::size_t m_count;
    Factory m_factory;
    Pinned m_pinned;
    std::map<std::size_t, prism::Ref<prism::Widget>> m_live;
};

} // namespace AE::Editor
