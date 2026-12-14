#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "guik/core/theme_tokens.hpp"
#include "guik/core/types.hpp"

namespace gauderio::ui {

class ApplicationContext;
class DrawList;
class Widget;

/// Shared horizontal slot & spring-indicator helpers for TabBar, WorkspaceSwitcher, and SegmentedButton.
namespace slot_strip {

[[nodiscard]] int32_t hitSlotIndex(RectF bounds, size_t count, float x) noexcept;

void animateIndicator(Widget* owner,
                      ApplicationContext* ctx,
                      uint64_t& anim_id,
                      float& current_pos,
                      float target_pos,
                      bool animate);

void drawHoverUnderline(DrawList& dl,
                        const ThemeTokens& theme,
                        RectF slot_rect,
                        bool top_edge,
                        float pad_x);

void drawGlidingAccentIndicator(DrawList& dl,
                                const ThemeTokens& theme,
                                RectF bounds,
                                size_t count,
                                float indicator_pos,
                                bool top_edge,
                                float pad_x);

/// Computes measured horizontal rects for a list of menu labels starting at `start_x`.
[[nodiscard]] std::vector<RectF> computeMenuItemRects(ApplicationContext* ctx,
                                                      const std::vector<std::string>& labels,
                                                      float start_x,
                                                      float y,
                                                      float h,
                                                      float fixed_slot_w = 0.0f);

void drawMenuItemRects(DrawList& dl,
                       const ThemeTokens& theme,
                       const std::vector<std::string>& labels,
                       const std::vector<RectF>& rects,
                       int32_t hovered_idx,
                       int32_t active_idx);

} // namespace slot_strip

} // namespace gauderio::ui
