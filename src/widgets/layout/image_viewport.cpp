#include "guik/widgets/layout/layout_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/render/offscreen_renderer.hpp"
#include "layout_internal.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

// 26. ImageViewport (Aspect-Preserving Fit + Smooth Zoom/Pan + Rule-of-Thirds + HUD)
ImageViewport::ImageViewport(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    show_grid_ = false;
    clip_children_ = true;
}

void ImageViewport::setImageTexture(TextureHandle tex, Vec2I image_px, std::string icc_profile) {
    texture_ = tex;
    image_size_ = image_px;
    icc_profile_ = std::move(icc_profile);
    markVisualDirty();
}

RectF ImageViewport::fittedImageRect() const noexcept {
    const RectF avail = bounds_.inset(Insets::all(18.0f));
    if (avail.w <= 4.0f || avail.h <= 4.0f) return avail;
    float w = avail.w;
    float h = avail.h;
    if (image_size_.x > 0 && image_size_.y > 0) {
        const float aspect = static_cast<float>(image_size_.x) / static_cast<float>(image_size_.y);
        const float box_aspect = avail.w / avail.h;
        if (aspect > box_aspect) {
            w = avail.w;
            h = avail.w / aspect;
        } else {
            h = avail.h;
            w = avail.h * aspect;
        }
    }
    w *= zoom_;
    h *= zoom_;
    const Vec2F ctr = avail.center();
    return {ctr.x - w * 0.5f + pan_offset_.x, ctr.y - h * 0.5f + pan_offset_.y, w, h};
}

void ImageViewport::onWheelEvent(WheelEvent& ev) {
    setZoom(zoom_ * (ev.scroll_delta.y > 0.0f ? 1.15f : 0.87f));
    if (zoom_ <= 1.01f) pan_offset_ = {0.0f, 0.0f};
    ev.consume();
}

void ImageViewport::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (ev.click_count >= 2) {
            resetView();
            ev.consume();
            return;
        }
        if (zoom_ > 1.01f) {
            dragging_ = true;
            drag_last_pos_ = ev.pos;
            ev.consume();
        }
    } else if (ev.kind == PointerEventKind::Move) {
        if (dragging_) {
            pan_offset_.x += (ev.pos.x - drag_last_pos_.x);
            pan_offset_.y += (ev.pos.y - drag_last_pos_.y);
            drag_last_pos_ = ev.pos;
            markVisualDirty();
            ev.consume();
        } else if (bounds_.contains(ev.pos) && image_size_.x > 0 && image_size_.y > 0) {
            const RectF r = fittedImageRect();
            const float u = std::clamp((ev.pos.x - r.x) / std::max(1.0f, r.w), 0.0f, 1.0f);
            const float v = std::clamp((ev.pos.y - r.y) / std::max(1.0f, r.h), 0.0f, 1.0f);
            onPixelHover.emit({static_cast<int32_t>(u * image_size_.x), static_cast<int32_t>(v * image_size_.y)});
        }
    } else if (ev.kind == PointerEventKind::Up && dragging_) {
        dragging_ = false;
        ev.consume();
    }
}

void ImageViewport::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.canvas, theme.color.border.subtle, 1.0f);
    dl.pushClip(bounds_);
    const RectF img_r = fittedImageRect();
    if (texture_ != 0) {
        dl.drawShadow(img_r, CornerRadii::all(theme.radius.xs), theme.elevation.md_blur, {0.0f, 6.0f},
                      theme.elevation.shadow_color);
        dl.drawImage(img_r, texture_, theme.radius.xs);
        dl.drawRoundedRect(img_r, theme.radius.xs, Color::transparent(), theme.color.border.subtle, 1.0f);
    } else {
        const RectF box = bounds_.inset(Insets::all(24.0f));
        dl.drawRoundedRect(box, theme.radius.sm, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
        if (!empty_message_.empty()) {
            dl.drawText(box.inset(Insets::all(16.0f)), empty_message_, theme.color.text.muted,
                        theme.typography.size_sm, FontFamilyKind::UiSans, 400,
                        TextAlignH::Center, TextAlignV::Middle);
        } else {
            dl.drawCircle({box.x + box.w * 0.72f, box.y + box.h * 0.30f}, 24.0f,
                          theme.color.accent.primary.withAlpha(0.28f));
            dl.drawLine({box.x, box.bottom() - 28.0f}, {box.x + box.w * 0.38f, box.y + box.h * 0.45f},
                        2.0f, theme.color.border.def);
            dl.drawLine({box.x + box.w * 0.38f, box.y + box.h * 0.45f}, {box.right(), box.bottom() - 28.0f},
                        2.0f, theme.color.border.def);
        }
    }
    if (show_rule_of_thirds_ && texture_ != 0) {
        for (int i = 1; i <= 2; ++i) {
            const float fx = img_r.x + img_r.w * (i / 3.0f);
            const float fy = img_r.y + img_r.h * (i / 3.0f);
            dl.drawLine({fx, img_r.y}, {fx, img_r.bottom()}, 1.0f, Color::white(0.22f));
            dl.drawLine({img_r.x, fy}, {img_r.right(), fy}, 1.0f, Color::white(0.22f));
        }
    }
    if (show_hud_ && (texture_ != 0 || !hud_override_.empty())) {
        std::string hud_str = hud_override_;
        if (hud_str.empty()) {
            std::ostringstream hud;
            hud << image_size_.x << "x" << image_size_.y << " • " << icc_profile_
                << " • " << static_cast<int>(std::round(zoom_ * 100.0f)) << "%";
            hud_str = hud.str();
        }
        const float pw = std::min(bounds_.w - 24.0f, std::max(220.0f, static_cast<float>(hud_str.size()) * 6.8f + 24.0f));
        const RectF pill{bounds_.x + 12.0f, bounds_.bottom() - 32.0f, pw, 22.0f};
        dl.drawRoundedRect(pill, theme.radius.xs, theme.color.bg.canvas.withAlpha(0.86f), theme.color.border.subtle, 1.0f);
        dl.drawText(pill, hud_str, theme.color.text.secondary, 10.5f, FontFamilyKind::DisplayMono,
                    400, TextAlignH::Center, TextAlignV::Middle);
    }
    dl.popClip();
}

} // namespace gauderio::ui
