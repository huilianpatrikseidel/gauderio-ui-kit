#include "guik/widgets/overlays/overlay_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/splash_card.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/core/window/window_components.hpp"
#include "overlays_internal.hpp"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

// 32. Dialog
Dialog::Dialog(std::string title, ApplicationContext* ctx) : Overlay(ctx), title_(std::move(title)) {
    animate_open_close_ = true;
    open_anim_ms_ = 180.0f;
    close_anim_ms_ = 145.0f;
    body_host_ = emplaceChild<Widget>(ctx);
    body_host_->style().direction = FlexDirection::Column;
    body_host_->style().gap = 8.0f;
    body_host_->style().position_absolute = true;
    body_host_->setClipChildren(true);
}

void Dialog::open() {
    if (open_) return;
    if (body_host_) body_host_->setVisible(true);
    Overlay::open();
}

void Dialog::close() {
    if (!open_) return;
    hovered_btn_ = -1;
    Overlay::close();
    if (!open_ && body_host_) body_host_->setVisible(false);
}

float Dialog::computeAutoHeight() const noexcept {
    const float max_w = bounds_.w > 40.0f ? std::max(120.0f, bounds_.w - 40.0f) : dialog_w_;
    const float dw = std::min(dialog_w_, max_w);
    const float avail_w = std::max(40.0f, dw - 36.0f);
    const bool has_btns = !confirm_label_.empty() || !cancel_label_.empty();

    float content_h = 0.0f;
    if (!body_.empty()) {
        const float font_sz = ctx_ ? ctx_->tokens().typography.size_sm : 13.0f;
        const auto lines = wrapTextLines(ctx_, body_, avail_w, true, FontFamilyKind::UiSans, font_sz, 400);
        for (const auto& ln : lines) {
            content_h += ln.empty() ? 10.0f : 19.0f;
        }
        content_h += 12.0f;
    }

    if (body_host_ && body_host_->visible()) {
        float host_h = 0.0f;
        size_t vis_children = 0;
        for (const auto& ch : body_host_->children()) {
            if (!ch || !ch->visible()) continue;
            float ch_h = ch->bounds().h;
            if (ch_h <= 0.0f && ch->style().height > 0.0f) ch_h = ch->style().height;
            host_h += std::max(0.0f, ch_h);
            ++vis_children;
        }
        if (vis_children > 1) {
            host_h += static_cast<float>(vis_children - 1) * body_host_->style().gap;
        }
        if (host_h > 0.0f) content_h = std::max(content_h, host_h + 12.0f);
    }

    const float footer_h = has_btns ? 64.0f : 18.0f;
    return std::max(132.0f, 46.0f + content_h + footer_h);
}

RectF Dialog::dialogRect() const noexcept {
    const float max_w = std::max(120.0f, bounds_.w - 40.0f);
    const float max_h = std::max(120.0f, bounds_.h - 40.0f);
    const float dw = std::min(dialog_w_, max_w);
    const float target_h = (dialog_h_ > 0.0f) ? dialog_h_ : computeAutoHeight();
    const float dh = std::min(target_h, max_h);
    const float y = clampModalYBelowTitleBar(this, bounds_, dh, bounds_.y + (bounds_.h - dh) * 0.5f);
    return {bounds_.x + (bounds_.w - dw) * 0.5f, y, dw, dh};
}

RectF Dialog::confirmButtonRect(RectF box) const noexcept {
    if (confirm_label_.empty()) return {};
    return {box.right() - 118.0f, box.bottom() - 44.0f, 100.0f, 30.0f};
}

RectF Dialog::cancelButtonRect(RectF box) const noexcept {
    if (cancel_label_.empty()) return {};
    const float right_x = confirm_label_.empty() ? (box.right() - 18.0f) : (box.right() - 126.0f);
    return {right_x - 100.0f, box.bottom() - 44.0f, 100.0f, 30.0f};
}

void Dialog::applyStyleToYoga() {
    if (body_host_) {
        const bool has_btns = !confirm_label_.empty() || !cancel_label_.empty();
        const float eff_dh = (dialog_h_ > 0.0f) ? dialog_h_ : std::max(220.0f, computeAutoHeight());
        const RectF box = !bounds_.empty() ? dialogRect() : RectF{0.0f, 0.0f, dialog_w_, eff_dh};
        const float body_w = std::max(60.0f, box.w - 36.0f);
        const float body_h = std::max(20.0f, box.h - 48.0f - (has_btns ? 62.0f : 18.0f));
        body_host_->style().position_absolute = true;
        body_host_->style().pos_left = 0.0f;
        body_host_->style().pos_top = 0.0f;
        body_host_->style().width = body_w;
        body_host_->style().height = body_h;
        body_host_->style().max_height = body_h;
        for (auto& c : body_host_->children()) {
            if (c) {
                c->style().min_height = 0.0f;
                c->style().max_height = body_h;
            }
        }
    }
    Overlay::applyStyleToYoga();
}

void Dialog::syncBoundsFromYoga(Vec2F parent_origin) {
    Overlay::syncBoundsFromYoga(parent_origin);
    if (!open_ || !body_host_) return;
    const RectF box = dialogRect();
    body_host_->syncBoundsFromYoga({box.x + 18.0f, box.y + 46.0f});
}

void Dialog::onKeyEvent(KeyEvent& ev) {
    if (!open_ || !ev.pressed) return;
    if (ev.scancode == SDL_SCANCODE_ESCAPE && close_on_backdrop_) {
        onConfirmed.emit(false);
        close();
        ev.consume();
    }
}

void Dialog::onPointerEvent(PointerEvent& ev) {
    if (!open_) return;
    const RectF box = dialogRect();
    const RectF ok_r = confirmButtonRect(box);
    const RectF can_r = cancelButtonRect(box);

    if (ev.kind == PointerEventKind::Move) {
        int h = -1;
        if (!ok_r.empty() && ok_r.contains(ev.pos)) h = 1;
        else if (!can_r.empty() && can_r.contains(ev.pos)) h = 0;
        if (hovered_btn_ != h) { hovered_btn_ = h; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_btn_ != -1) { hovered_btn_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (!ok_r.empty() && ok_r.contains(ev.pos)) {
            onConfirmed.emit(true);
            ev.consume();
            return;
        }
        if (!can_r.empty() && can_r.contains(ev.pos)) {
            onConfirmed.emit(false);
            close();
            ev.consume();
            return;
        }
        if (!box.contains(ev.pos) && ev.phase == EventPhase::Target) {
            if (close_on_backdrop_) close();
            ev.consume();
            return;
        }
        if (ev.phase == EventPhase::Target) {
            ev.consume(); // Block clicks from bleeding into widgets underneath the modal!
        }
    }
}

void Dialog::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_ && anim_progress_ <= 0.01f) return;
    const float p = effectiveOpacity();
    drawModalBackdrop(dl, theme, p);

    RectF box = dialogRect();
    if (!open_) {
        box.y += (1.0f - p) * 8.0f;
    }
    dl.drawShadow(box, CornerRadii::all(theme.radius.lg), theme.elevation.lg_blur,
                  {0.0f, theme.elevation.lg_offset_y * p},
                  theme.elevation.shadow_color.withAlpha(theme.elevation.shadow_color.a * p));
    dl.drawRoundedRect(box, theme.radius.lg,
                       theme.color.bg.surface_elevated.withAlpha(theme.color.bg.surface_elevated.a * p),
                       theme.color.border.accent_subtle.withAlpha(theme.color.border.accent_subtle.a * p), 1.0f);
    dl.drawText({box.x + 18.0f, box.y + 14.0f, box.w - 36.0f, 24.0f}, title_,
                theme.color.accent.text_on_surface.withAlpha(p), theme.typography.size_md, FontFamilyKind::UiSans, 600);
    if (!body_.empty()) {
        const float avail_w = std::max(40.0f, box.w - 36.0f);
        const auto lines = wrapTextLines(ctx_, body_, avail_w, true, FontFamilyKind::UiSans,
                                         theme.typography.size_sm, 400);
        float y = box.y + 46.0f;
        for (const auto& line : lines) {
            if (y > box.bottom() - 52.0f) break;
            if (!line.empty()) {
                dl.drawText({box.x + 18.0f, y, avail_w, 18.0f}, line,
                            theme.color.text.secondary.withAlpha(p), theme.typography.size_sm,
                            FontFamilyKind::UiSans, 400, TextAlignH::Left, TextAlignV::Top);
            }
            y += line.empty() ? 10.0f : 19.0f;
        }
    }
}

void Dialog::onRenderOverlay(DrawList& dl, const ThemeTokens& theme) {
    if (!open_ && anim_progress_ <= 0.01f) return;
    const float p = effectiveOpacity();
    RectF box = dialogRect();
    if (!open_) box.y += (1.0f - p) * 8.0f;

    const RectF can_r = cancelButtonRect(box);
    const RectF ok_r = confirmButtonRect(box);
    if (!can_r.empty() || !ok_r.empty()) {
        const float footer_h = 56.0f;
        const RectF footer{box.x + 1.0f, box.bottom() - footer_h, std::max(10.0f, box.w - 2.0f), footer_h - 1.0f};
        dl.drawRoundedRect(footer, CornerRadii::bottom(std::max(0.0f, theme.radius.lg - 1.0f)),
                           theme.color.bg.surface_elevated.withAlpha(p));
        dl.drawLine({footer.x, footer.y}, {footer.right(), footer.y},
                    1.0f, theme.color.border.subtle.withAlpha(theme.color.border.subtle.a * p));
    }

    drawModalActionButton(dl, theme, can_r, cancel_label_, false, hovered_btn_ == 0, p);
    drawModalActionButton(dl, theme, ok_r, confirm_label_, true, hovered_btn_ == 1, p);
}

} // namespace gauderio::ui
