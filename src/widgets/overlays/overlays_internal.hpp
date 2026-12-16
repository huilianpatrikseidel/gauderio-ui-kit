#pragma once

#include "guik/core/application.hpp"
#include "guik/core/window/window_components.hpp"
#include "guik/widgets/overlays/overlay_widgets.hpp"

#include <algorithm>
#include <string>

namespace gauderio::ui::detail {

[[nodiscard]] inline const TitleBar* findSiblingTopTitleBar(const Widget* overlay,
                                                            RectF overlay_bounds) noexcept {
    if (!overlay || !overlay->parent()) return nullptr;
    for (const auto& sib : overlay->parent()->children()) {
        if (!sib || sib.get() == overlay || !sib->visible()) continue;
        if (const auto* tb = dynamic_cast<const TitleBar*>(sib.get())) {
            if (!tb->isCompactDialog() && tb->bounds().y <= overlay_bounds.y + 1.0f &&
                tb->bounds().h > 0.0f) {
                return tb;
            }
        }
    }
    return nullptr;
}

[[nodiscard]] inline RectF modalScrimRect(const Widget* overlay, RectF overlay_bounds) noexcept {
    if (const auto* tb = findSiblingTopTitleBar(overlay, overlay_bounds)) {
        const float top = std::clamp(tb->bounds().bottom(), overlay_bounds.y, overlay_bounds.bottom());
        return {overlay_bounds.x, top, overlay_bounds.w, std::max(0.0f, overlay_bounds.bottom() - top)};
    }
    return overlay_bounds;
}

[[nodiscard]] inline bool pointHitsWindowControls(const Widget* overlay,
                                                  RectF overlay_bounds,
                                                  Vec2F point) noexcept {
    if (const auto* tb = findSiblingTopTitleBar(overlay, overlay_bounds)) {
        if (const auto* wc = tb->windowControls()) {
            if (wc->visible() && wc->bounds().contains(point)) return true;
        }
    }
    return false;
}

[[nodiscard]] inline float clampModalYBelowTitleBar(const Widget* overlay,
                                                     RectF overlay_bounds,
                                                     float box_h,
                                                     float centered_y) noexcept {
    if (const auto* tb = findSiblingTopTitleBar(overlay, overlay_bounds)) {
        const float min_top = tb->bounds().bottom() + 4.0f;
        const float max_top = std::max(min_top, overlay_bounds.bottom() - box_h - 4.0f);
        if (overlay_bounds.h - tb->bounds().bottom() >= box_h + 8.0f) {
            return std::clamp(centered_y, min_top, max_top);
        }
    }
    return centered_y;
}

[[nodiscard]] constexpr float modalCardSlideOffsetY(bool open, float opacity) noexcept {
    return (1.0f - opacity) * (open ? 10.0f : 8.0f);
}

inline void animateOpenCloseTween(Widget* owner,
                                  ApplicationContext* ctx,
                                  AnimationId& anim_id,
                                  float& progress,
                                  bool opening,
                                  float open_ms,
                                  float close_ms) {
    if (ctx && (opening || progress > 0.01f)) {
        if (anim_id != 0) ctx->animations().cancel(anim_id);
        auto weak = owner->weakSelf();
        const float target = opening ? 1.0f : 0.0f;
        const float dur = opening ? open_ms : close_ms;
        const Easing easing = opening ? Easing::EaseOutCubic : Easing::EaseInOutCubic;
        anim_id = ctx->animations().startTween(
            progress, target, dur, easing,
            [weak, &progress](float v) {
                if (auto* self = weak.get()) {
                    progress = v;
                    self->markVisualDirty();
                }
            },
            [weak, opening, &anim_id, &progress]() {
                if (auto* self = static_cast<OverlayBase*>(weak.get())) {
                    anim_id = 0;
                    if (!opening && !self->isOpen()) {
                        progress = 0.0f;
                        self->setVisible(false);
                        self->markVisualDirty();
                    }
                }
            });
    } else {
        if (anim_id != 0 && ctx) {
            ctx->animations().cancel(anim_id);
            anim_id = 0;
        }
        progress = opening ? 1.0f : 0.0f;
        if (!opening) owner->setVisible(false);
    }
}

inline void drawModalActionButton(DrawList& dl,
                                  const ThemeTokens& theme,
                                  RectF rect,
                                  std::string_view label,
                                  bool primary,
                                  bool hovered,
                                  float alpha) {
    if (rect.empty()) return;
    if (primary) {
        const Color bg = hovered ? theme.color.accent.primary_hover : theme.color.accent.primary;
        dl.drawRoundedRect(rect, theme.radius.sm, bg.withAlpha(bg.a * alpha));
        dl.drawText(rect, std::string(label), theme.color.accent.on_primary.withAlpha(alpha),
                    theme.typography.size_sm, FontFamilyKind::UiSans,
                    theme.typography.weight_semibold, TextAlignH::Center, TextAlignV::Middle);
    } else {
        const Color bg = hovered ? theme.color.bg.surface_hover : theme.color.bg.surface;
        dl.drawRoundedRect(rect, theme.radius.sm, bg.withAlpha(bg.a * alpha),
                           theme.color.border.def.withAlpha(theme.color.border.def.a * alpha), 1.0f);
        dl.drawText(rect, std::string(label), theme.color.text.primary.withAlpha(alpha),
                    theme.typography.size_sm, FontFamilyKind::UiSans,
                    theme.typography.weight_medium, TextAlignH::Center, TextAlignV::Middle);
    }
}

} // namespace gauderio::ui::detail
