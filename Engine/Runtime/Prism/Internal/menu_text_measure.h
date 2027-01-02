// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include "prism/Font.h"

#include <array>
#include <string_view>

namespace prism::detail {

// Font::width sums glyph advances in UTF-8 order. Preserve that exactly,
// while avoiding an unordered glyph lookup for each repeated ASCII character
// in a large asset picker's thousands of similar paths.
class MenuTextMeasure {
public:
  explicit MenuTextMeasure(const Font& font) : m_font(font) {}
  float width(std::string_view text) {
    float result = 0.f;
    for (std::size_t i = 0; i < text.size();) {
      const auto c = static_cast<unsigned char>(text[i]);
      if (c < 128U) {
        if (!m_known[c]) {
          m_advances[c] = m_font.advance(c);
          m_known[c] = true;
        }
        result += m_advances[c];
        ++i;
      } else {
        result += m_font.advance(decodeUtf8(text, i));
      }
    }
    return result;
  }
private:
  const Font& m_font;
  std::array<float, 128> m_advances{};
  std::array<bool, 128> m_known{};
};

} // namespace prism::detail
