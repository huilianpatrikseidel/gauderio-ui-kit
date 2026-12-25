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

// 32b. AboutDialog (Tabbed Brand Modal with Procedural GPU Shader Header + Third-Party & Licenses)
namespace {

constexpr float kAboutTabBarHeight = 36.0f;
constexpr float kAboutFooterHeight = 52.0f;

float heroHeightForDesc(const AboutDialogDesc& desc) noexcept {
    if (!desc.subtitle.empty() && !desc.engine_tag.empty()) return 114.0f;
    if (!desc.subtitle.empty() || !desc.engine_tag.empty()) return 92.0f;
    return 72.0f;
}

float infoCardHeightForDesc(const AboutDialogDesc& desc) noexcept {
    const size_t rows = 3 + desc.extra_info_rows.size();
    return 20.0f + static_cast<float>(rows) * 29.0f;
}

std::vector<AboutThirdPartyEntry> collectAllThirdPartyCredits(const AboutDialogDesc& desc) {
    auto credits = AboutDialog::frameworkCredits();
    for (const auto& entry : desc.third_party) {
        if (!entry.name.empty()) credits.push_back(entry);
    }
    return credits;
}

std::string buildCombinedLicensesText(const AboutDialogDesc& desc) {
    std::string combined;
    if (!desc.app_license_body.empty()) {
        combined += desc.app_license_body + "\n\n";
    } else if (!desc.license_text.empty()) {
        combined += desc.license_text + "\n\n";
    }
    combined +=
        "Gauderio UI Kit — GNU Lesser General Public License (LGPL) v3\n"
        "Copyright (C) 2026 Huilian Patrik Seidel\n"
        "This library is free software; you can redistribute it and/or modify it under the terms of the "
        "GNU Lesser General Public License as published by the Free Software Foundation, version 3 of the "
        "License, or (at your option) any later version.\n\n"
        "Bundled Fonts & Dependencies\n"
        "Jost & Space Mono (SIL OFL 1.1) — Owen Earl (indestructible type*) / Colophon Foundry.\n"
        "SDL3 (zlib), Yoga Layout (MIT), FreeType (FTL / GPLv2), HarfBuzz (Old MIT), nlohmann/json (MIT).\n";
    if (!desc.third_party_notices.empty()) {
        combined += "\n" + desc.third_party_notices;
    }
    return combined;
}

struct ThirdPartyCardLayout {
    std::string header;
    float badge_w{0.0f};
    bool badge_next_row{false};
    std::vector<std::string> role_lines;
    std::vector<std::string> cr_lines;
    float row_h{0.0f};
};

ThirdPartyCardLayout layoutThirdPartyCard(ApplicationContext* ctx,
                                          const AboutThirdPartyEntry& c,
                                          float avail_w,
                                          const ThemeTokens& theme) {
    ThirdPartyCardLayout l;
    l.header = c.version.empty() ? c.name : (c.name + "  " + c.version);
    const float inner_w = std::max(80.0f, avail_w - 28.0f);
    if (!c.license.empty()) {
        const float header_w = measureLayoutTextWidth(
            ctx, l.header, FontFamilyKind::UiSans, 13.5f, theme.typography.weight_semibold);
        const float lic_w = measureLayoutTextWidth(
            ctx, c.license, FontFamilyKind::DisplayMono, 11.0f, theme.typography.weight_medium);
        l.badge_w = std::min(inner_w, lic_w + 20.0f);
        l.badge_next_row = (header_w + 16.0f + l.badge_w > inner_w);
    }
    l.role_lines = wrapTextLines(ctx, c.role, inner_w, true,
                                 FontFamilyKind::UiSans, 12.0f,
                                 theme.typography.weight_regular);
    l.cr_lines = wrapTextLines(ctx, c.copyright, inner_w, true,
                               FontFamilyKind::UiSans, 12.0f,
                               theme.typography.weight_regular);
    const float header_band = l.badge_next_row ? 64.0f : 38.0f;
    l.row_h = header_band + static_cast<float>(l.role_lines.size() + l.cr_lines.size()) * 17.5f + 12.0f;
    return l;
}

} // namespace

AboutDialog::AboutDialog(ApplicationContext* ctx) : Overlay(ctx) {
    animate_open_close_ = true;
    open_anim_ms_ = 185.0f;
    close_anim_ms_ = 145.0f;
}

AboutDialog::~AboutDialog() {
    if (tab_anim_id_ != 0 && ctx_) {
        ctx_->animations().cancel(tab_anim_id_);
        tab_anim_id_ = 0;
    }
    stopBackdropAnimation();
}

std::vector<AboutThirdPartyEntry> AboutDialog::frameworkCredits() {
    return {
        {"Gauderio UI Kit", "1.0.0", "GNU LGPL v3", "Copyright (C) 2026 Huilian Patrik Seidel",
         "UI framework, Yoga layout wrapper & window shell"},
        {"SDL3", "3.4.20", "zlib", "Copyright (c) 1997-2026 Sam Lantinga et al.",
         "Windowing, HiDPI, input & native file dialogs"},
        {"Yoga Layout", "3.2.1", "MIT", "Copyright (c) Meta Platforms, Inc. and affiliates",
         "Flexbox layout engine"},
        {"FreeType", "2.13.3", "FTL / GPLv2", "Copyright (c) The FreeType Project",
         "Glyph rasterization & font metrics"},
        {"HarfBuzz", "15.2.0", "Old MIT", "Copyright (c) The HarfBuzz Project",
         "OpenType text shaping, kerning & ligatures"},
        {"nlohmann/json", "3.12.0", "MIT", "Copyright (c) 2013-2026 Niels Lohmann",
         "JSON parser for themes, settings & localization"},
        {"Jost & Space Mono", "OFL 1.1", "SIL OFL 1.1",
         "Copyright (c) Owen Earl (indestructible type*) / Colophon Foundry",
         "Bundled UI and monospace font families"},
    };
}

void AboutDialog::setInfo(AboutDialogDesc desc) {
    desc.app_name = toLowerBrandUtf8(desc.app_name);
    desc_ = std::move(desc);
    scroll_y_ = 0.0f;
    content_h_cache_ = 0.0f;
    markVisualDirty();
}

void AboutDialog::setActiveTab(size_t tab_index, bool animate) {
    const size_t clamped = std::min<size_t>(tab_index, 2);
    if (active_tab_ == clamped) return;
    active_tab_ = clamped;
    scroll_y_ = 0.0f;
    content_h_cache_ = 0.0f;
    slot_strip::animateIndicator(this, ctx_, tab_anim_id_, tab_indicator_pos_,
                                 static_cast<float>(active_tab_), animate);
    markVisualDirty();
}

void AboutDialog::startBackdropAnimation() {
    stopBackdropAnimation();
    if (!ctx_ ||
        desc_.backdrop_pattern == SplashBackdropPattern::None ||
        desc_.backdrop_motion_speed <= 0.0f) {
        return;
    }
    auto weak = weakSelf();
    const float speed = std::max(0.05f, desc_.backdrop_motion_speed);
    const float start_t = shader_time_sec_;
    backdrop_anim_id_ = ctx_->animations().startTween(
        start_t, start_t + 3600.0f, (3600.0f / speed) * 1000.0f, Easing::Linear,
        [weak](float t) {
            if (auto* self = static_cast<AboutDialog*>(weak.get())) {
                self->shader_time_sec_ = t;
                self->markVisualDirty();
            }
        },
        [weak]() {
            if (auto* self = static_cast<AboutDialog*>(weak.get())) {
                self->backdrop_anim_id_ = 0;
                if (self->open_) self->startBackdropAnimation();
            }
        },
        /*decorative=*/true);
}

void AboutDialog::stopBackdropAnimation() {
    if (backdrop_anim_id_ != 0 && ctx_) {
        ctx_->animations().cancel(backdrop_anim_id_);
        backdrop_anim_id_ = 0;
    }
}

void AboutDialog::open() {
    if (open_) return;
    close_hovered_ = false;
    hovered_tab_ = -1;
    dragging_scroll_ = false;
    scroll_y_ = 0.0f;
    setActiveTab(0, false);
    startBackdropAnimation();
    Overlay::open();
}

void AboutDialog::close() {
    if (!open_) return;
    close_hovered_ = false;
    hovered_tab_ = -1;
    dragging_scroll_ = false;
    stopBackdropAnimation();
    Overlay::close();
}

RectF AboutDialog::cardRect() const noexcept {
    const float max_w = std::max(320.0f, bounds_.w - 40.0f);
    const float max_h = std::max(280.0f, bounds_.h - 40.0f);
    const float cw = std::min(624.0f, max_w);
    const float ch = std::min(436.0f, max_h);
    const float y = clampModalYBelowTitleBar(this, bounds_, ch, bounds_.y + (bounds_.h - ch) * 0.5f);
    return {bounds_.x + (bounds_.w - cw) * 0.5f, y, cw, ch};
}

RectF AboutDialog::tabBarRect(RectF card) const noexcept {
    return {card.x + 1.0f, card.y + heroHeightForDesc(desc_), std::max(10.0f, card.w - 2.0f), kAboutTabBarHeight};
}

RectF AboutDialog::bodyViewportRect(RectF card) const noexcept {
    const float top = card.y + heroHeightForDesc(desc_) + kAboutTabBarHeight;
    const float bot = card.bottom() - kAboutFooterHeight;
    return {card.x + 1.0f, top, std::max(10.0f, card.w - 2.0f), std::max(40.0f, bot - top)};
}

RectF AboutDialog::closeButtonRect(RectF card) const noexcept {
    return {card.right() - 116.0f, card.bottom() - 41.0f, 92.0f, 30.0f};
}

RectF AboutDialog::scrollbarThumbRect(RectF body_r, float content_h) const noexcept {
    if (content_h <= body_r.h + 1.0f || body_r.h <= 20.0f) return {};
    const float track_w = 5.0f;
    const float track_x = body_r.right() - track_w - 6.0f;
    const float ratio = body_r.h / content_h;
    const float thumb_h = std::max(24.0f, (body_r.h - 12.0f) * ratio);
    const float max_scroll = std::max(1.0f, content_h - body_r.h);
    const float clamped_y = std::clamp(scroll_y_, 0.0f, max_scroll);
    const float thumb_y = body_r.y + 6.0f + (clamped_y / max_scroll) * (body_r.h - 12.0f - thumb_h);
    return {track_x, thumb_y, track_w, thumb_h};
}

float AboutDialog::measureContentHeight(RectF body_r, const ThemeTokens& theme) const {
    const float pad_x = 24.0f;
    const float avail_w = std::max(120.0f, body_r.w - pad_x * 2.0f - 8.0f);
    if (active_tab_ == 0) {
        float h = 18.0f + infoCardHeightForDesc(desc_) + 12.0f;
        if (!desc_.app_summary.empty()) {
            const auto lines = wrapTextLines(ctx_, desc_.app_summary, avail_w, true,
                                             FontFamilyKind::UiSans, 13.0f,
                                             theme.typography.weight_regular);
            h += static_cast<float>(lines.size()) * 19.0f + 16.0f;
        }
        return h + 18.0f;
    }
    if (active_tab_ == 1) {
        const auto credits = collectAllThirdPartyCredits(desc_);
        float h = 16.0f;
        for (const auto& c : credits) {
            const auto l = layoutThirdPartyCard(ctx_, c, avail_w, theme);
            h += l.row_h + 10.0f;
        }
        return h + 12.0f;
    }

    const std::string combined = buildCombinedLicensesText(desc_);
    const auto lines = wrapTextLines(ctx_, combined, avail_w, true,
                                     FontFamilyKind::UiSans, 12.0f,
                                     theme.typography.weight_regular);
    return 24.0f + static_cast<float>(lines.size()) * 18.5f;
}

void AboutDialog::onKeyEvent(KeyEvent& ev) {
    if (!open_ || !ev.pressed) return;
    if (ev.scancode == SDL_SCANCODE_ESCAPE) {
        close();
        ev.consume();
        return;
    }
    if (ev.scancode == SDL_SCANCODE_LEFT && active_tab_ > 0) {
        setActiveTab(active_tab_ - 1, true);
        ev.consume();
        return;
    }
    if (ev.scancode == SDL_SCANCODE_RIGHT && active_tab_ < 2) {
        setActiveTab(active_tab_ + 1, true);
        ev.consume();
    }
}

void AboutDialog::onWheelEvent(WheelEvent& ev) {
    if (!open_) return;
    const RectF card = cardRect();
    const RectF body_r = bodyViewportRect(card);
    if (!body_r.contains(ev.pos)) {
        ev.consume();
        return;
    }
    const float max_scroll = std::max(0.0f, content_h_cache_ - body_r.h);
    if (max_scroll > 0.5f) {
        scroll_y_ = std::clamp(scroll_y_ - ev.scroll_delta.y * 36.0f, 0.0f, max_scroll);
        markVisualDirty();
    }
    ev.consume();
}

void AboutDialog::onPointerEvent(PointerEvent& ev) {
    if (!open_) return;
    const RectF card = cardRect();
    const RectF close_r = closeButtonRect(card);
    const RectF tab_r = tabBarRect(card);
    const RectF body_r = bodyViewportRect(card);
    const RectF thumb_r = scrollbarThumbRect(body_r, content_h_cache_);

    if (ev.kind == PointerEventKind::Move) {
        if (dragging_scroll_) {
            const float max_scroll = std::max(1.0f, content_h_cache_ - body_r.h);
            const float track_avail = std::max(1.0f, body_r.h - 12.0f - thumb_r.h);
            const float dy = ev.pos.y - drag_start_y_;
            scroll_y_ = std::clamp(drag_start_scroll_ + (dy / track_avail) * max_scroll, 0.0f, max_scroll);
            markVisualDirty();
            ev.consume();
            return;
        }
        const bool hov_close = close_r.contains(ev.pos);
        const int32_t hov_tab = tab_r.contains(ev.pos)
            ? slot_strip::hitSlotIndex(tab_r, 3, ev.pos.x)
            : -1;
        if (close_hovered_ != hov_close || hovered_tab_ != hov_tab) {
            close_hovered_ = hov_close;
            hovered_tab_ = hov_tab;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Leave) {
        if (close_hovered_ || hovered_tab_ != -1) {
            close_hovered_ = false;
            hovered_tab_ = -1;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left) {
        if (dragging_scroll_) {
            dragging_scroll_ = false;
            ev.consume();
            return;
        }
    }
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (close_r.contains(ev.pos) || (!card.contains(ev.pos) && close_on_backdrop_)) {
            close();
            ev.consume();
            return;
        }
        if (tab_r.contains(ev.pos)) {
            const int32_t idx = slot_strip::hitSlotIndex(tab_r, 3, ev.pos.x);
            if (idx >= 0) {
                setActiveTab(static_cast<size_t>(idx), true);
            }
            ev.consume();
            return;
        }
        if (!thumb_r.empty()) {
            const RectF hit_strip{body_r.right() - 14.0f, body_r.y, 14.0f, body_r.h};
            if (hit_strip.contains(ev.pos)) {
                dragging_scroll_ = true;
                drag_start_y_ = ev.pos.y;
                drag_start_scroll_ = scroll_y_;
                ev.consume();
                return;
            }
        }
        ev.consume();
    }
}

void AboutDialog::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_ && anim_progress_ <= 0.01f) return;
    const float p = effectiveOpacity();
    drawModalBackdrop(dl, theme, p);

    RectF card = cardRect();
    card.y += modalCardSlideOffsetY(open_, p);
    const CornerRadii radii = CornerRadii::all(theme.radius.card);
    const CornerRadii top_radii = CornerRadii::top(theme.radius.card);
    auto fade = [p](Color c) { return c.withAlpha(c.a * p); };

    dl.drawShadow(card, radii, theme.elevation.lg_blur, {0.0f, theme.elevation.lg_offset_y * p},
                  fade(theme.elevation.shadow_color));
    dl.drawRoundedRect(card, radii, fade(theme.color.bg.surface));

    // 1. Compact animated GPU procedural hero strip (plain version typography, no pill)
    const float hero_h = heroHeightForDesc(desc_);
    const RectF hero_r{card.x, card.y, card.w, hero_h};
    const Color hero_bg = theme.is_dark ? Color::fromRgba8(16, 17, 22, 255)
                                        : Color::fromRgba8(244, 247, 252, 255);
    dl.drawRoundedRect(hero_r, top_radii, fade(hero_bg));
    if (desc_.backdrop_pattern != SplashBackdropPattern::None) {
        dl.drawSplashBackdrop(hero_r, top_radii, fade(theme.color.accent.primary),
                              desc_.backdrop_pattern, shader_time_sec_, !theme.is_dark);
    }
    dl.drawRoundedRectWithAccentBar(card, radii, Color::transparent(),
                                    fade(theme.color.accent.primary.withAlpha(0.90f)), 0.0f, 2.0f);

    const float ver_w = desc_.version_text.empty() ? 0.0f : (
        measureLayoutTextWidth(ctx_, desc_.version_text, FontFamilyKind::DisplayMono,
                               12.5f, theme.typography.weight_semibold) + 4.0f);
    const float title_w = std::max(80.0f, hero_r.w - 48.0f - (ver_w > 0.0f ? ver_w + 16.0f : 0.0f));
    dl.drawText({hero_r.x + 24.0f, hero_r.y + 18.0f, title_w, 32.0f}, toLowerBrandUtf8(desc_.app_name),
                fade(theme.color.text.primary), 23.0f, FontFamilyKind::UiSans,
                theme.typography.weight_semibold, TextAlignH::Left, TextAlignV::Middle);
    if (!desc_.version_text.empty()) {
        dl.drawText({hero_r.right() - ver_w - 24.0f, hero_r.y + 18.0f, ver_w, 32.0f}, desc_.version_text,
                    fade(theme.color.text.secondary), 12.5f, FontFamilyKind::DisplayMono,
                    theme.typography.weight_semibold, TextAlignH::Right, TextAlignV::Middle);
    }
    if (!desc_.subtitle.empty()) {
        dl.drawText({hero_r.x + 24.0f, hero_r.y + 54.0f, hero_r.w - 48.0f, 20.0f}, desc_.subtitle,
                    fade(theme.color.text.secondary), 12.5f, FontFamilyKind::UiSans,
                    theme.typography.weight_regular, TextAlignH::Left, TextAlignV::Middle);
    }
    if (!desc_.engine_tag.empty()) {
        const float eng_y = desc_.subtitle.empty() ? (hero_r.y + 56.0f) : (hero_r.y + 80.0f);
        dl.drawText({hero_r.x + 24.0f, eng_y, hero_r.w - 48.0f, 20.0f}, desc_.engine_tag,
                    fade(theme.color.text.secondary), 11.5f, FontFamilyKind::DisplayMono,
                    theme.typography.weight_regular, TextAlignH::Left, TextAlignV::Middle);
    }
    dl.drawLine({card.x, hero_r.bottom()}, {card.right(), hero_r.bottom()},
                1.0f, fade(theme.color.border.subtle));

    // 2. Shared slot_strip tab bar (About · Third-Party · Licenses)
    const RectF tab_r = tabBarRect(card);
    dl.drawRoundedRect(tab_r, 0.0f, fade(theme.color.bg.surface_subtle));
    dl.drawLine({tab_r.x, tab_r.bottom() - 1.0f}, {tab_r.right(), tab_r.bottom() - 1.0f},
                1.0f, fade(theme.color.border.subtle));
    const std::string t0 = desc_.tab_about_label.empty() ? "About" : desc_.tab_about_label;
    const std::string t1 = desc_.tab_third_party_label.empty() ? "Third-Party" : desc_.tab_third_party_label;
    const std::string t2 = desc_.tab_licenses_label.empty() ? "Licenses" : desc_.tab_licenses_label;
    const std::array<std::string_view, 3> tab_labels{t0, t1, t2};
    const float slot_w = tab_r.w / 3.0f;
    for (size_t i = 0; i < 3; ++i) {
        const RectF sr{tab_r.x + static_cast<float>(i) * slot_w, tab_r.y, slot_w, tab_r.h};
        const bool active = (i == active_tab_);
        const bool hov = (!active && static_cast<int32_t>(i) == hovered_tab_);
        dl.drawText(sr, std::string(tab_labels[i]),
                    fade(active ? theme.color.text.primary
                                : (hov ? theme.color.text.secondary : theme.color.text.muted)),
                    theme.typography.size_sm, FontFamilyKind::UiSans,
                    active ? theme.typography.weight_semibold : theme.typography.weight_medium,
                    TextAlignH::Center, TextAlignV::Middle);
        if (hov) {
            dl.pushOpacity(p);
            slot_strip::drawHoverUnderline(dl, theme, sr, false, 24.0f);
            dl.popOpacity();
        }
    }
    dl.pushOpacity(p);
    slot_strip::drawGlidingAccentIndicator(dl, theme, tab_r, 3, tab_indicator_pos_, false, 24.0f);
    dl.popOpacity();

    // 3. Scrollable viewport
    const RectF body_r = bodyViewportRect(card);
    content_h_cache_ = measureContentHeight(body_r, theme);
    const float max_scroll = std::max(0.0f, content_h_cache_ - body_r.h);
    const float eff_scroll = std::clamp(scroll_y_, 0.0f, max_scroll);
    const float pad_x = 24.0f;
    const float avail_w = std::max(120.0f, body_r.w - pad_x * 2.0f - 8.0f);

    dl.pushClip(body_r);
    float y = body_r.y + 16.0f - eff_scroll;

    if (active_tab_ == 0) {
        const float info_card_h = infoCardHeightForDesc(desc_);
        const RectF info_card{body_r.x + pad_x, y, avail_w, info_card_h};
        dl.drawRoundedRect(info_card, theme.radius.sm, fade(theme.color.bg.surface_subtle),
                           fade(theme.color.border.subtle), 1.0f);
        auto drawKv = [&](float ry, std::string_view k, const std::string& v) {
            dl.drawText({info_card.x + 16.0f, ry, 106.0f, 22.0f}, std::string(k),
                        fade(theme.color.text.secondary), 12.5f,
                        FontFamilyKind::UiSans, theme.typography.weight_medium,
                        TextAlignH::Left, TextAlignV::Middle);
            dl.drawText({info_card.x + 126.0f, ry, info_card.w - 142.0f, 22.0f}, v,
                        fade(theme.color.text.primary), 12.5f,
                        FontFamilyKind::DisplayMono, theme.typography.weight_regular,
                        TextAlignH::Left, TextAlignV::Middle);
        };
        float row_y = info_card.y + 14.0f;
        drawKv(row_y, desc_.version_label.empty() ? std::string_view("Version") : std::string_view(desc_.version_label),
               desc_.version_text);
        row_y += 29.0f;
        drawKv(row_y, desc_.copyright_label.empty() ? std::string_view("Copyright") : std::string_view(desc_.copyright_label),
               desc_.copyright_text.empty() ? "—" : desc_.copyright_text);
        row_y += 29.0f;
        drawKv(row_y, desc_.license_label.empty() ? std::string_view("License") : std::string_view(desc_.license_label),
               desc_.license_text.empty() ? "—" : desc_.license_text);
        for (const auto& [k, v] : desc_.extra_info_rows) {
            row_y += 29.0f;
            drawKv(row_y, k, v.empty() ? "—" : v);
        }
        y += info_card_h + 16.0f;
        if (!desc_.app_summary.empty()) {
            const auto lines = wrapTextLines(ctx_, desc_.app_summary, avail_w, true,
                                             FontFamilyKind::UiSans, 13.0f,
                                             theme.typography.weight_regular);
            for (const auto& ln : lines) {
                dl.drawText({body_r.x + pad_x, y, avail_w, 19.0f}, ln,
                            fade(theme.color.text.primary), 13.0f,
                            FontFamilyKind::UiSans, theme.typography.weight_regular,
                            TextAlignH::Left, TextAlignV::Top);
                y += 19.0f;
            }
        }
    } else if (active_tab_ == 1) {
        const auto credits = collectAllThirdPartyCredits(desc_);
        for (const auto& c : credits) {
            const auto l = layoutThirdPartyCard(ctx_, c, avail_w, theme);
            if (y + l.row_h >= body_r.y - 4.0f && y <= body_r.bottom() + 4.0f) {
                const RectF box{body_r.x + pad_x, y, avail_w, l.row_h};
                dl.drawRoundedRect(box, theme.radius.sm, fade(theme.color.bg.surface_subtle),
                                   fade(theme.color.border.subtle), 1.0f);
                const float inner_w = std::max(80.0f, box.w - 28.0f);
                const float header_w = (!c.license.empty() && !l.badge_next_row)
                    ? std::max(60.0f, inner_w - l.badge_w - 14.0f)
                    : inner_w;
                dl.drawText({box.x + 14.0f, box.y + 9.0f, header_w, 20.0f}, l.header,
                            fade(theme.color.text.primary), 13.5f,
                            FontFamilyKind::UiSans, theme.typography.weight_semibold,
                            TextAlignH::Left, TextAlignV::Middle);
                if (!c.license.empty()) {
                    const RectF lpill = l.badge_next_row
                        ? RectF{box.x + 14.0f, box.y + 34.0f, l.badge_w, 22.0f}
                        : RectF{box.right() - 14.0f - l.badge_w, box.y + 8.0f, l.badge_w, 22.0f};
                    dl.drawRoundedRect(lpill, theme.radius.xs, fade(theme.color.bg.surface_elevated),
                                       fade(theme.color.border.def), 1.0f);
                    const std::string lic_fit = elideLayoutTextTail(
                        ctx_, c.license, std::max(20.0f, lpill.w - 14.0f),
                        FontFamilyKind::DisplayMono, 11.0f, theme.typography.weight_medium);
                    dl.drawText(lpill, lic_fit, fade(theme.color.text.primary),
                                11.0f, FontFamilyKind::DisplayMono, theme.typography.weight_medium,
                                TextAlignH::Center, TextAlignV::Middle);
                }
                float ty = box.y + (l.badge_next_row ? 64.0f : 38.0f);
                for (const auto& ln : l.role_lines) {
                    dl.drawText({box.x + 14.0f, ty, inner_w, 17.5f}, ln,
                                fade(theme.color.text.primary), 12.0f,
                                FontFamilyKind::UiSans, theme.typography.weight_regular,
                                TextAlignH::Left, TextAlignV::Top);
                    ty += 17.5f;
                }
                for (const auto& ln : l.cr_lines) {
                    dl.drawText({box.x + 14.0f, ty, inner_w, 17.5f}, ln,
                                fade(theme.color.text.secondary), 12.0f,
                                FontFamilyKind::UiSans, theme.typography.weight_regular,
                                TextAlignH::Left, TextAlignV::Top);
                    ty += 17.5f;
                }
            }
            y += l.row_h + 10.0f;
        }
    } else {
        const std::string combined = buildCombinedLicensesText(desc_);
        const auto lines = wrapTextLines(ctx_, combined, avail_w, true,
                                         FontFamilyKind::UiSans, 12.0f,
                                         theme.typography.weight_regular);
        for (const auto& ln : lines) {
            if (y + 18.5f >= body_r.y - 4.0f && y <= body_r.bottom() + 4.0f) {
                dl.drawText({body_r.x + pad_x, y, avail_w, 18.5f}, ln,
                            fade(theme.color.text.primary), 12.0f,
                            FontFamilyKind::UiSans, theme.typography.weight_regular,
                            TextAlignH::Left, TextAlignV::Top);
            }
            y += 18.5f;
        }
    }
    dl.popClip();

    const RectF thumb_r = scrollbarThumbRect(body_r, content_h_cache_);
    if (!thumb_r.empty()) {
        dl.drawRoundedRect(thumb_r, thumb_r.w * 0.5f,
                           fade(dragging_scroll_ ? theme.color.accent.primary
                                                 : theme.color.border.def.withAlpha(0.65f)));
    }

    // 4. Elevated Footer
    const RectF footer_r{card.x + 1.0f, card.bottom() - kAboutFooterHeight,
                         std::max(10.0f, card.w - 2.0f), kAboutFooterHeight - 1.0f};
    dl.drawRoundedRect(footer_r, CornerRadii::bottom(std::max(0.0f, theme.radius.card - 1.0f)),
                       fade(theme.color.bg.surface_elevated));
    dl.drawLine({footer_r.x, footer_r.y}, {footer_r.right(), footer_r.y},
                1.0f, fade(theme.color.border.subtle));
    if (!desc_.copyright_text.empty()) {
        dl.drawText({footer_r.x + 22.0f, footer_r.y, std::max(60.0f, footer_r.w - 154.0f), footer_r.h},
                    desc_.copyright_text, fade(theme.color.text.secondary), 12.0f,
                    FontFamilyKind::UiSans, theme.typography.weight_regular,
                    TextAlignH::Left, TextAlignV::Middle);
    }

    drawModalActionButton(dl, theme, closeButtonRect(card),
                          desc_.close_label.empty() ? std::string_view("Close") : std::string_view(desc_.close_label),
                          true, close_hovered_, p);

    dl.drawRoundedRect(card.inset(Insets::all(0.5f)), radii, Color::transparent(),
                       fade(theme.color.border.accent_subtle), 1.0f);
}

} // namespace gauderio::ui
