#include "guik/core/slot_strip.hpp"
#include "guik/core/application.hpp"
#include "guik/core/text_layout.hpp"

#include <algorithm>
#include <cmath>

namespace gauderio::ui::slot_strip {

int32_t hitSlotIndex(RectF bounds, size_t count, float x) noexcept {
    if (count == 0 || bounds.w <= 0.0f) return -1;
    const float slot_w = bounds.w / static_cast<float>(count);
    const int32_t idx = static_cast<int32_t>((x - bounds.x) / slot_w);
    return (idx >= 0 && idx < static_cast<int32_t>(count)) ? idx : -1;
}

void animateIndicator(Widget* owner,
                      ApplicationContext* ctx,
                      uint64_t& anim_id,
                      float& current_pos,
                      float target_pos,
                      bool animate) {
    if (animate && owner && ctx) {
        if (anim_id != 0) ctx->animations().cancel(anim_id);
        auto weak = owner->weakSelf();
        anim_id = ctx->animations().startSpring(
            current_pos, target_pos, ctx->tokens().motion.spring_snappy,
            [weak, &current_pos](float v) {
                if (auto* self = weak.get()) {
                    current_pos = v;
                    self->markVisualDirty();
                }
            });
    } else {
        if (anim_id != 0 && ctx) {
            ctx->animations().cancel(anim_id);
            anim_id = 0;
        }
        current_pos = target_pos;
    }
}

void drawHoverUnderline(DrawList& dl,
                        const ThemeTokens& theme,
                        RectF slot_rect,
                        bool top_edge,
                        float pad_x) {
    const float ly = top_edge ? slot_rect.y : (slot_rect.bottom() - 2.0f);
    dl.drawRoundedRect({slot_rect.x + pad_x, ly, std::max(8.0f, slot_rect.w - pad_x * 2.0f), 2.0f},
                       1.0f, theme.color.border.strong.withAlpha(0.55f));
}

void drawGlidingAccentIndicator(DrawList& dl,
                                const ThemeTokens& theme,
                                RectF bounds,
                                size_t count,
                                float indicator_pos,
                                bool top_edge,
                                float pad_x) {
    if (count == 0 || bounds.w <= 0.0f) return;
    const float slot_w = bounds.w / static_cast<float>(count);
    const float ly = top_edge ? bounds.y : (bounds.bottom() - 2.0f);
    const float lx = bounds.x + indicator_pos * slot_w + pad_x;
    dl.drawRoundedRect({lx, ly, std::max(8.0f, slot_w - pad_x * 2.0f), 2.0f},
                       1.0f, theme.color.accent.primary);
}

std::vector<RectF> computeMenuItemRects(ApplicationContext* ctx,
                                        const std::vector<std::string>& labels,
                                        float start_x,
                                        float y,
                                        float h,
                                        float fixed_slot_w) {
    std::vector<RectF> rects;
    rects.reserve(labels.size());
    float x = start_x;
    const float font_sz = ctx ? ctx->tokens().typography.size_sm : 12.0f;
    for (const auto& lbl : labels) {
        float slot_w = fixed_slot_w;
        if (slot_w <= 0.0f) {
            const float lw = measureLayoutTextWidth(ctx, lbl, FontFamilyKind::UiSans, font_sz, 500);
            slot_w = std::max(34.0f, std::ceil(lw) + 16.0f);
        }
        rects.push_back({x, y, slot_w, h});
        x += slot_w + 4.0f;
    }
    return rects;
}

void drawMenuItemRects(DrawList& dl,
                       const ThemeTokens& theme,
                       const std::vector<std::string>& labels,
                       const std::vector<RectF>& rects,
                       int32_t hovered_idx,
                       int32_t active_idx) {
    const size_t n = std::min(labels.size(), rects.size());
    for (size_t i = 0; i < n; ++i) {
        const bool active = (static_cast<int32_t>(i) == active_idx);
        const bool hov = (static_cast<int32_t>(i) == hovered_idx);
        if (active || hov) {
            dl.drawRoundedRect(rects[i], theme.radius.sm,
                               active ? theme.color.bg.surface_selected : theme.color.bg.surface_hover);
        }
        dl.drawText(rects[i], labels[i],
                    (active || hov) ? theme.color.text.primary : theme.color.text.secondary,
                    theme.typography.size_sm, FontFamilyKind::UiSans,
                    (active || hov) ? theme.typography.weight_medium : theme.typography.weight_regular,
                    TextAlignH::Center, TextAlignV::Middle);
    }
}

} // namespace gauderio::ui::slot_strip
