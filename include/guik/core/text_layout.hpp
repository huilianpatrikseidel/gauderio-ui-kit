#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "guik/core/irenderer.hpp"
#include "guik/core/theme_tokens.hpp"
#include "guik/core/types.hpp"

namespace gauderio::ui {

class ApplicationContext;
class DrawList;

[[nodiscard]] float measureLayoutTextWidth(ApplicationContext* ctx,
                                           std::string_view text,
                                           FontFamilyKind fam,
                                           float size_px,
                                           int weight = 400);

[[nodiscard]] size_t utf8PrevCharBoundary(std::string_view s, size_t pos) noexcept;
[[nodiscard]] size_t utf8NextCharBoundary(std::string_view s, size_t pos) noexcept;

/// Converts product/brand wordmarks to UTF-8 lowercase (ASCII A-Z plus Latin-1 accented capitals).
[[nodiscard]] std::string toLowerBrandUtf8(std::string_view text);

[[nodiscard]] std::string elideLayoutTextTail(ApplicationContext* ctx,
                                              std::string_view text,
                                              float max_w,
                                              FontFamilyKind fam,
                                              float size_px,
                                              int weight = 400);

[[nodiscard]] std::string elideLayoutTextMiddle(ApplicationContext* ctx,
                                                std::string_view text,
                                                float max_w,
                                                FontFamilyKind fam,
                                                float size_px,
                                                int weight = 400);

[[nodiscard]] std::vector<std::string> wrapTextLines(ApplicationContext* ctx,
                                                     std::string_view text,
                                                     float max_w,
                                                     bool word_wrap,
                                                     FontFamilyKind fam,
                                                     float size_px,
                                                     int weight = 400);

void drawTooltipBox(DrawList& dl,
                    const ThemeTokens& theme,
                    ApplicationContext* ctx,
                    const std::string& tip,
                    Vec2F anchor_pos,
                    RectF bounds);

} // namespace gauderio::ui
