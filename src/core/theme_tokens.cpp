#include "guik/core/theme_tokens.hpp"

#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>

namespace gauderio::ui {

SplashBackdropPattern resolveSplashPatternForAccent(Color accent_srgb) noexcept {
    const float h = accent_srgb.toOklch().h_deg; // [0..360)
    if (h >= 36.0f && h < 75.0f)   return SplashBackdropPattern::SilkRibbons;    // Orange / Terracotta
    if (h >= 75.0f && h < 120.0f)  return SplashBackdropPattern::SolarCaustics;  // Gold / Amber
    if (h >= 120.0f && h < 215.0f) return SplashBackdropPattern::HarmonicWaves;  // Green / Teal
    if (h >= 215.0f && h < 275.0f) return SplashBackdropPattern::AuroraFlow;     // Blue / Indigo
    if (h >= 275.0f && h < 335.0f) return SplashBackdropPattern::NebulaContours; // Violet / Magenta
    return SplashBackdropPattern::AcousticRings;                                 // Red / Crimson (335..36)
}

SplashHarmonicPalette deriveSplashPalette(Color accent_srgb,
                                          SplashBackdropPattern override_pattern,
                                          bool is_light_theme) noexcept {
    const auto base = accent_srgb.toOklch();
    const auto pat = (override_pattern == SplashBackdropPattern::AutoByAccentHue)
                         ? resolveSplashPatternForAccent(accent_srgb)
                         : override_pattern;
    auto wrapHue = [](float h) noexcept {
        h = std::fmod(h, 360.0f);
        return (h < 0.0f) ? (h + 360.0f) : h;
    };

    const float lum_shift = is_light_theme ? 0.05f : 0.0f;
    const Color harm_a = Color::fromOklch({
        std::clamp(base.L - 0.06f + lum_shift, 0.35f, 0.85f),
        std::clamp(base.C * 1.05f, 0.06f, 0.26f),
        wrapHue(base.h_deg + 32.0f),
        1.0f,
    });
    const Color harm_b = Color::fromOklch({
        std::clamp(base.L + 0.08f, 0.45f, 0.90f),
        std::clamp(base.C * 0.92f, 0.05f, 0.24f),
        wrapHue(base.h_deg - 28.0f),
        1.0f,
    });

    return SplashHarmonicPalette{
        .primary = accent_srgb.toLinear(),
        .harmonic_a = harm_a.toLinear(),
        .harmonic_b = harm_b.toLinear(),
        .pattern = pat,
    };
}

void ThemeManager::applyAccentOklch(ThemeTokens& t, Color new_accent) {
    // Normalize alpha on input so transparent/low-alpha colors never leak into opaque accent tokens
    Color adjusted = new_accent.withAlpha(1.0f);
    const auto lch = adjusted.toOklch();
    const float min_contrast = t.is_high_contrast ? 7.0f : 4.5f;

    // Ensure the chosen accent achieves WCAG contrast with either white or dark ink
    Color ink = Color::accessibleInkFor(adjusted);
    if (Color::contrastRatio(ink, adjusted) < min_contrast) {
        // Nudge lightness in OKLCH to guarantee WCAG compliance on primary buttons/badges
        const bool prefer_darker = (Color::contrastRatio(Color::white(), adjusted) >=
                                    Color::contrastRatio(Color::fromHex("#0D0E11"), adjusted));
        float L = lch.L;
        for (int i = 0; i < 24; ++i) {
            L = prefer_darker ? std::max(0.25f, L - 0.025f) : std::min(0.88f, L + 0.025f);
            adjusted = Color::fromOklch({L, lch.C, lch.h_deg, 1.0f});
            ink = Color::accessibleInkFor(adjusted);
            if (Color::contrastRatio(ink, adjusted) >= min_contrast) break;
        }
    }

    const auto adj_lch = adjusted.toOklch();
    const float hover_delta = t.is_dark ? 0.06f : -0.06f;
    const float active_delta = t.is_dark ? -0.06f : -0.11f;

    t.color.accent.primary = adjusted;
    t.color.accent.on_primary = Color::accessibleInkFor(adjusted);
    t.color.accent.primary_hover = Color::fromOklch({
        std::clamp(adj_lch.L + hover_delta, 0.20f, 0.92f), adj_lch.C, adj_lch.h_deg, 1.0f});
    t.color.accent.primary_active = Color::fromOklch({
        std::clamp(adj_lch.L + active_delta, 0.16f, 0.86f), adj_lch.C, adj_lch.h_deg, 1.0f});
    t.color.accent.primary_subtle = adjusted.withAlpha(t.is_dark ? 0.22f : 0.14f);

    // Derive matching focus border, card accent outlines, and music curve/knob fills
    t.color.border.accent = adjusted;
    t.color.border.accent_subtle = adjusted.withAlpha(t.is_dark ? 0.62f : 0.48f);
    t.color.border.focus = t.is_dark
        ? Color::fromOklch({std::clamp(adj_lch.L + 0.12f, 0.60f, 0.88f), adj_lch.C * 0.9f, adj_lch.h_deg, 1.0f})
        : Color::fromOklch({std::clamp(adj_lch.L - 0.08f, 0.25f, 0.55f), adj_lch.C, adj_lch.h_deg, 1.0f});
    t.color.bg.surface_selected = Color::compositeOver(
        adjusted.withAlpha(t.is_dark ? 0.22f : 0.16f), t.color.bg.surface);

    t.color.music.knob_arc_fill = adjusted;
    t.color.music.fader_unity_mark = adjusted;
    t.color.music.curve_primary = adjusted;
    t.color.music.curve_fill = adjusted.withAlpha(0.18f);
    t.color.music.transport_loop = adjusted;
    t.color.music.midi_note_selected = adjusted;
    t.color.window.dirty_indicator = adjusted;
    t.color.music.curve_band_palette[0] = adjusted;
}

ThemeTokens ThemeManager::buildPreset(ThemePreset preset) {
    ThemeTokens t{};
    t.preset = preset;
    t.radius.recompute();

    auto setCommonMusic = [&](bool dark) {
        t.color.music.lcd_bg = dark ? Color::fromHex("#0E0F12") : Color::fromHex("#13161D");
        t.color.music.lcd_fg = Color::fromHex("#F2F4F8");
        t.color.music.lcd_dim = Color::fromHex("#7D828E");
        t.color.music.lcd_border = dark ? Color::fromHex("#2E313A") : Color::fromHex("#3B4252");
        t.color.music.meter_low = Color::fromHex("#22C55E");
        t.color.music.meter_mid = Color::fromHex("#84CC16");
        t.color.music.meter_warning = Color::fromHex("#EAB308");
        t.color.music.meter_clip = Color::fromHex("#E53935");
        t.color.music.meter_off = dark ? Color::fromHex("#1C1E24") : Color::fromHex("#252A35");
        // WCAG-verified channel states (M/S/R):
        t.color.music.mute_active = Color::fromHex("#F26B1D");
        t.color.music.on_mute = Color::fromHex("#0D0E11");     // ~6.4:1 contrast!
        t.color.music.mute_implicit = Color::fromHex("#F26B1D");
        t.color.music.solo_active = Color::fromHex("#EAB308");
        t.color.music.on_solo = Color::fromHex("#161102");     // ~9.7:1 contrast!
        t.color.music.rec_arm_active = Color::fromHex("#D12F2F");
        t.color.music.on_rec_arm = Color::fromHex("#FFFFFF");  // ~5.1:1 contrast!
        t.color.music.transport_play = Color::fromHex("#22C55E");
        t.color.music.transport_record = Color::fromHex("#D12F2F");
        t.color.music.transport_metro = Color::fromHex("#38BDF8");
        t.color.music.knob_arc_track = dark ? Color::fromHex("#26282E") : Color::fromHex("#CBD4E1");
        t.color.music.knob_pointer = dark ? Color::fromHex("#F2F4F8") : Color::fromHex("#111622");
        t.color.music.fader_track = dark ? Color::fromHex("#22242B") : Color::fromHex("#D8DFEB");
        t.color.music.fader_cap = dark ? Color::fromHex("#1E2026") : Color::fromHex("#FFFFFF");
        t.color.music.key_white = Color::fromHex("#E8EBF0");
        t.color.music.key_white_pressed = Color::fromHex("#C8CDD6");
        t.color.music.key_black = Color::fromHex("#181A1F");
        t.color.music.key_black_pressed = Color::fromHex("#101216");
        t.color.music.key_scale_highlight = Color::fromHex("#7D828E");
        t.color.music.grid_bar = dark ? Color::fromHex("#2E313A") : Color::fromHex("#CBD4E1");
        t.color.music.grid_beat = dark ? Color::fromHex("#1E2026") : Color::fromHex("#E2E8F0");
        t.color.music.curve_band_palette = {
            Color::fromHex("#F26B1D"), Color::fromHex("#38BDF8"), Color::fromHex("#22C55E"),
            Color::fromHex("#A78BFA"), Color::fromHex("#F43F5E"), Color::fromHex("#EAB308"),
        };
    };

    switch (preset) {
        case ThemePreset::DarkStudio: {
            t.name = "Dark Studio";
            t.is_dark = true;
            t.is_high_contrast = false;
            t.color.bg = {
                .canvas = Color::fromHex("#0B0C0E"),
                .surface = Color::fromHex("#16171B"),
                .surface_subtle = Color::fromHex("#121316"),
                .surface_elevated = Color::fromHex("#1E2026"),
                .surface_hover = Color::fromHex("#242730"),
                .surface_selected = Color::fromHex("#2D1D14"),
                .input = Color::fromHex("#101114"),
                .input_disabled = Color::fromHex("#141519"),
                .tooltip = Color::fromHex("#242832"),
                .scrim = Color::fromRgba8(0, 0, 0, 148),
                .glass_tint = Color::fromRgba8(18, 19, 23, 218),
                .glass_fallback = Color::fromHex("#14151A"),
            };
            t.color.text = {
                .primary = Color::fromHex("#F2F4F8"),   // > 15:1 on surface
                .secondary = Color::fromHex("#C4C9D4"), // > 10:1 on surface
                .muted = Color::fromHex("#969DA9"),     // > 5.8:1 on surface (passes AA 4.5:1!)
                .disabled = Color::fromHex("#5C616E"),
                .inverse = Color::fromHex("#0D0E11"),
            };
            t.color.border = {
                .subtle = Color::fromHex("#26282E"),
                .def = Color::fromHex("#666D7D"),       // >= 3.4:1 on surface (passes WCAG 1.4.11!)
                .strong = Color::fromHex("#8891A5"),
                .focus = Color::fromHex("#FF8A42"),
                .accent = Color::fromHex("#F26B1D"),
                .accent_subtle = Color::fromHex("#F26B1D").withAlpha(0.62f),
            };
            t.color.status = {
                .success = Color::fromHex("#22C55E"),
                .on_success = Color::fromHex("#09140D"), // ~8.8:1
                .warning = Color::fromHex("#F59E0B"),
                .on_warning = Color::fromHex("#140D02"), // ~8.4:1
                .danger = Color::fromHex("#D12F2F"),
                .on_danger = Color::fromHex("#FFFFFF"),  // ~5.1:1
                .info = Color::fromHex("#38BDF8"),
                .on_info = Color::fromHex("#08121A"),    // ~9.4:1
            };
            t.color.window = {
                .titlebar_bg = Color::fromHex("#141518"),
                .border_active = Color::fromHex("#454954"),
                .border_inactive = Color::fromHex("#26282E"),
                .control_hover = Color::fromHex("#262932"),
                .control_active = Color::fromHex("#323642"),
                .close_hover = Color::fromHex("#D12F2F"),
                .close_active = Color::fromHex("#A92020"),
                .dirty_indicator = Color::fromHex("#F26B1D"),
            };
            t.color.accent.secondary = Color::fromHex("#38BDF8");
            setCommonMusic(true);
            applyAccentOklch(t, Color::fromHex("#F26B1D")); // Signature Studio Orange!
            break;
        }

        case ThemePreset::LightDaylight: {
            t.name = "Light Daylight";
            t.is_dark = false;
            t.is_high_contrast = false;
            t.color.bg = {
                .canvas = Color::fromHex("#E9EDF5"),
                .surface = Color::fromHex("#FFFFFF"),
                .surface_subtle = Color::fromHex("#F4F6FA"),
                .surface_elevated = Color::fromHex("#FFFFFF"),
                .surface_hover = Color::fromHex("#EDF2FA"),
                .surface_selected = Color::fromHex("#DCE8FF"),
                .input = Color::fromHex("#FFFFFF"),
                .input_disabled = Color::fromHex("#EEF2F7"),
                .tooltip = Color::fromHex("#1A202C"),
                .scrim = Color::fromRgba8(15, 23, 42, 110),
                .glass_tint = Color::fromRgba8(250, 252, 255, 224),
                .glass_fallback = Color::fromHex("#F7F9FC"),
            };
            t.color.text = {
                .primary = Color::fromHex("#111622"),   // > 17:1 on white
                .secondary = Color::fromHex("#3B465C"), // > 9.2:1 on white
                .muted = Color::fromHex("#556075"),     // > 6.1:1 on white (passes AA!)
                .disabled = Color::fromHex("#8E99AD"),
                .inverse = Color::fromHex("#FFFFFF"),
            };
            t.color.border = {
                .subtle = Color::fromHex("#D8DFEB"),
                .def = Color::fromHex("#737F96"),       // >= 3.9:1 on white (passes WCAG 1.4.11!)
                .strong = Color::fromHex("#4B5569"),
                .focus = Color::fromHex("#1D4ED8"),
                .accent = Color::fromHex("#2254D8"),
                .accent_subtle = Color::fromHex("#2254D8").withAlpha(0.48f),
            };
            t.color.status = {
                .success = Color::fromHex("#15803D"),
                .on_success = Color::fromHex("#FFFFFF"), // ~5.1:1
                .warning = Color::fromHex("#F59E0B"),
                .on_warning = Color::fromHex("#140D02"), // ~8.4:1
                .danger = Color::fromHex("#C62828"),
                .on_danger = Color::fromHex("#FFFFFF"),  // ~5.6:1
                .info = Color::fromHex("#0369A1"),
                .on_info = Color::fromHex("#FFFFFF"),    // ~5.9:1
            };
            t.color.window = {
                .titlebar_bg = Color::fromHex("#F4F6FA"),
                .border_active = Color::fromHex("#94A3B8"),
                .border_inactive = Color::fromHex("#CBD4E1"),
                .control_hover = Color::fromHex("#E2E8F0"),
                .control_active = Color::fromHex("#CBD5E1"),
                .close_hover = Color::fromHex("#C62828"),
                .close_active = Color::fromHex("#991B1B"),
                .dirty_indicator = Color::fromHex("#2254D8"),
            };
            t.color.accent.secondary = Color::fromHex("#0284C7");
            t.elevation.shadow_color = Color::fromRgba8(15, 23, 42, 46);
            setCommonMusic(false);
            applyAccentOklch(t, Color::fromHex("#2254D8")); // Crisp Studio Cobalt Blue!
            break;
        }

        case ThemePreset::SoftNeumorphic: {
            t = buildPreset(ThemePreset::DarkStudio);
            t.name = "Soft Neumorphic";
            t.preset = ThemePreset::SoftNeumorphic;
            t.color.bg.canvas = Color::fromHex("#1B1E26");
            t.color.bg.surface = Color::fromHex("#222630");
            t.color.bg.surface_subtle = Color::fromHex("#1D2029");
            t.color.bg.surface_elevated = Color::fromHex("#272C38");
            t.color.bg.input = Color::fromHex("#181B22");
            t.color.text.muted = Color::fromHex("#A8B1C2");     // >= 5.5:1 on #222630
            t.color.border.def = Color::fromHex("#7A8499");     // >= 3.6:1 on #222630
            t.neu.enabled = true;
            t.neu.extrude_depth = 4.0f;
            t.neu.inset_depth = 3.0f;
            t.neu.blur_radius = 8.0f;
            t.neu.highlight = Color::fromRgba8(255, 255, 255, 20);
            t.neu.shadow = Color::fromRgba8(0, 0, 0, 145);
            applyAccentOklch(t, Color::fromHex("#38BDF8"));
            break;
        }

        case ThemePreset::HighContrastDark: {
            t = buildPreset(ThemePreset::DarkStudio);
            t.name = "High Contrast Dark";
            t.preset = ThemePreset::HighContrastDark;
            t.is_dark = true;
            t.is_high_contrast = true;
            t.color.bg.canvas = Color::fromHex("#000000");
            t.color.bg.surface = Color::fromHex("#08090C");
            t.color.bg.surface_subtle = Color::fromHex("#000000");
            t.color.bg.surface_elevated = Color::fromHex("#101218");
            t.color.bg.input = Color::fromHex("#000000");
            t.color.text.primary = Color::fromHex("#FFFFFF");
            t.color.text.secondary = Color::fromHex("#E6ECF8");
            t.color.text.muted = Color::fromHex("#C2CCDF"); // > 11:1 AAA!
            t.color.border.subtle = Color::fromHex("#8A94A8");
            t.color.border.def = Color::fromHex("#B8C4DA"); // > 10:1 AAA!
            t.color.border.strong = Color::fromHex("#FFFFFF");
            t.color.status.success = Color::fromHex("#4ADE80");
            t.color.status.on_success = Color::fromHex("#000000");
            t.color.status.warning = Color::fromHex("#FACC15");
            t.color.status.on_warning = Color::fromHex("#000000");
            t.color.status.danger = Color::fromHex("#FF8080");
            t.color.status.on_danger = Color::fromHex("#000000");
            t.color.status.info = Color::fromHex("#7DD3FC");
            t.color.status.on_info = Color::fromHex("#000000");
            t.color.music.mute_active = Color::fromHex("#FF9E5E");
            t.color.music.on_mute = Color::fromHex("#000000");
            t.color.music.solo_active = Color::fromHex("#FACC15");
            t.color.music.on_solo = Color::fromHex("#000000");
            t.color.music.rec_arm_active = Color::fromHex("#FF8080");
            t.color.music.on_rec_arm = Color::fromHex("#000000");
            applyAccentOklch(t, Color::fromHex("#FF9E5E")); // >= 8:1 AAA with #0D0E11!
            break;
        }

        case ThemePreset::HighContrastLight: {
            t = buildPreset(ThemePreset::LightDaylight);
            t.name = "High Contrast Light";
            t.preset = ThemePreset::HighContrastLight;
            t.is_dark = false;
            t.is_high_contrast = true;
            t.color.bg.canvas = Color::fromHex("#FFFFFF");
            t.color.bg.surface = Color::fromHex("#FFFFFF");
            t.color.bg.surface_subtle = Color::fromHex("#F5F7FA");
            t.color.bg.input = Color::fromHex("#FFFFFF");
            t.color.text.primary = Color::fromHex("#000000");
            t.color.text.secondary = Color::fromHex("#111622");
            t.color.text.muted = Color::fromHex("#374151"); // > 10:1 AAA!
            t.color.border.subtle = Color::fromHex("#4B5563");
            t.color.border.def = Color::fromHex("#1F2937"); // > 14:1 AAA!
            t.color.border.strong = Color::fromHex("#000000");
            t.color.status.success = Color::fromHex("#14532D");
            t.color.status.on_success = Color::fromHex("#FFFFFF");
            t.color.status.warning = Color::fromHex("#FACC15");
            t.color.status.on_warning = Color::fromHex("#000000");
            t.color.status.danger = Color::fromHex("#991B1B");
            t.color.status.on_danger = Color::fromHex("#FFFFFF");
            t.color.status.info = Color::fromHex("#0C4A6E");
            t.color.status.on_info = Color::fromHex("#FFFFFF");
            t.color.music.mute_active = Color::fromHex("#FDBA74");
            t.color.music.on_mute = Color::fromHex("#000000");
            t.color.music.solo_active = Color::fromHex("#FACC15");
            t.color.music.on_solo = Color::fromHex("#000000");
            t.color.music.rec_arm_active = Color::fromHex("#991B1B");
            t.color.music.on_rec_arm = Color::fromHex("#FFFFFF");
            applyAccentOklch(t, Color::fromHex("#1E3A8A")); // > 10:1 AAA with white!
            break;
        }
    }

    return t;
}

std::vector<WcagAuditFailure> ThemeManager::auditWcag(const ThemeTokens& t) {
    std::vector<WcagAuditFailure> failures;
    const float text_req = t.is_high_contrast ? 7.0f : 4.5f;
    const float ui_req = t.is_high_contrast ? 4.5f : 3.0f;

    auto check = [&](std::string name, Color fg, Color bg, float req) {
        const float ratio = Color::contrastRatio(fg, bg);
        if (ratio + 1e-3f < req) {
            failures.push_back({std::move(name), ratio, req});
        }
    };

    check("text.primary / bg.surface", t.color.text.primary, t.color.bg.surface, text_req);
    check("text.secondary / bg.surface", t.color.text.secondary, t.color.bg.surface, text_req);
    check("text.muted / bg.surface", t.color.text.muted, t.color.bg.surface, text_req);
    check("border.default / bg.surface", t.color.border.def, t.color.bg.surface, ui_req);
    check("accent.on_primary / accent.primary", t.color.accent.on_primary, t.color.accent.primary, text_req);
    check("status.on_success / status.success", t.color.status.on_success, t.color.status.success, text_req);
    check("status.on_warning / status.warning", t.color.status.on_warning, t.color.status.warning, text_req);
    check("status.on_danger / status.danger", t.color.status.on_danger, t.color.status.danger, text_req);
    check("status.on_info / status.info", t.color.status.on_info, t.color.status.info, text_req);
    check("music.on_mute / music.mute_active", t.color.music.on_mute, t.color.music.mute_active, text_req);
    check("music.on_solo / music.solo_active", t.color.music.on_solo, t.color.music.solo_active, text_req);
    check("music.on_rec_arm / music.rec_arm_active", t.color.music.on_rec_arm, t.color.music.rec_arm_active, text_req);

    return failures;
}

ThemeManager::ThemeManager(ThemePreset initial) {
    current_ = buildPreset(initial);
    target_ = current_;
    from_ = current_;
}

void ThemeManager::setPreset(ThemePreset preset, bool animate) {
    ThemeTokens next = buildPreset(preset);
    // Preserve app custom accent color, corner radii, UI scale, card border style, and reduced motion!
    if (custom_accent_.has_value()) {
        applyAccentOklch(next, *custom_accent_);
    }
    next.radius.base = target_.radius.base;
    next.radius.card_base = target_.radius.card_base;
    next.radius.scale = target_.radius.scale;
    next.radius.recompute();
    next.effect.user_ui_scale = target_.effect.user_ui_scale;
    next.effect.card_border_style = target_.effect.card_border_style;
    next.effect.blur_quality = target_.effect.blur_quality;
    next.motion.reduced_motion = target_.motion.reduced_motion;

    if (!animate || current_.motion.reduced_motion) {
        current_ = next;
        target_ = next;
        from_ = next;
        morphing_ = false;
        onThemeChanged.emit(current_);
        return;
    }

    from_ = current_;
    target_ = next;
    morph_elapsed_ms_ = 0.0f;
    morphing_ = true;
}

void ThemeManager::setAccentColor(Color accent_srgb) {
    custom_accent_ = accent_srgb;
    applyAccentOklch(target_, accent_srgb);
    applyAccentOklch(current_, accent_srgb);
    onThemeChanged.emit(current_);
}

void ThemeManager::clearCustomAccent() {
    custom_accent_.reset();
}

void ThemeManager::setCornerRadius(float base_dp, float scale) {
    setComponentCornerRadius(base_dp, scale);
}

void ThemeManager::setComponentCornerRadius(float component_base_dp, float scale) {
    target_.radius.base = std::clamp(component_base_dp, 0.0f, 16.0f);
    target_.radius.scale = std::clamp(scale, 0.0f, 3.0f);
    target_.radius.recompute();
    current_.radius = target_.radius;
    onThemeChanged.emit(current_);
}

void ThemeManager::setCardCornerRadius(float card_base_dp) {
    target_.radius.card_base = std::clamp(card_base_dp, 0.0f, 24.0f);
    target_.radius.recompute();
    current_.radius = target_.radius;
    onThemeChanged.emit(current_);
}

void ThemeManager::setUiScale(float user_scale) {
    const float clamped = std::clamp(user_scale, 0.75f, 2.0f);
    target_.effect.user_ui_scale = clamped;
    current_.effect.user_ui_scale = clamped;
    onThemeChanged.emit(current_);
}

void ThemeManager::setCardBorderStyle(CardBorderStyle style) {
    target_.effect.card_border_style = style;
    current_.effect.card_border_style = style;
    onThemeChanged.emit(current_);
}

void ThemeManager::setBlurQuality(BlurQuality quality) {
    target_.effect.blur_quality = quality;
    current_.effect.blur_quality = quality;
    onThemeChanged.emit(current_);
}

void ThemeManager::setReducedMotion(bool reduced) {
    target_.motion.reduced_motion = reduced;
    current_.motion.reduced_motion = reduced;
    onThemeChanged.emit(current_);
}

bool ThemeManager::tickMorph(float dt_ms) {
    if (!morphing_) return false;
    morph_elapsed_ms_ += std::max(0.0f, dt_ms);
    const float dur = std::max(1.0f, target_.motion.theme_morph_ms);
    const float u = std::clamp(morph_elapsed_ms_ / dur, 0.0f, 1.0f);
    // Smooth perceptual EaseInOutCubic dissolve (accelerated out, gentle settle)
    const float t = (u < 0.5f)
                        ? (4.0f * u * u * u)
                        : (1.0f - std::pow(-2.0f * u + 2.0f, 3.0f) * 0.5f);

    auto m = [&](Color a, Color b) { return Color::lerpOklab(a, b, t); };

    current_ = target_;
    // Flip is_dark cleanly at the perceptual midpoint so OS dark-frame chrome matches the fade!
    current_.is_dark = (u < 0.5f) ? from_.is_dark : target_.is_dark;
    current_.color.bg.canvas = m(from_.color.bg.canvas, target_.color.bg.canvas);
    current_.color.bg.surface = m(from_.color.bg.surface, target_.color.bg.surface);
    current_.color.bg.surface_subtle = m(from_.color.bg.surface_subtle, target_.color.bg.surface_subtle);
    current_.color.bg.surface_elevated = m(from_.color.bg.surface_elevated, target_.color.bg.surface_elevated);
    current_.color.bg.surface_hover = m(from_.color.bg.surface_hover, target_.color.bg.surface_hover);
    current_.color.bg.surface_selected = m(from_.color.bg.surface_selected, target_.color.bg.surface_selected);
    current_.color.bg.input = m(from_.color.bg.input, target_.color.bg.input);
    current_.color.bg.input_disabled = m(from_.color.bg.input_disabled, target_.color.bg.input_disabled);
    current_.color.bg.scrim = m(from_.color.bg.scrim, target_.color.bg.scrim);
    current_.color.text.primary = m(from_.color.text.primary, target_.color.text.primary);
    current_.color.text.secondary = m(from_.color.text.secondary, target_.color.text.secondary);
    current_.color.text.muted = m(from_.color.text.muted, target_.color.text.muted);
    current_.color.text.disabled = m(from_.color.text.disabled, target_.color.text.disabled);
    current_.color.border.subtle = m(from_.color.border.subtle, target_.color.border.subtle);
    current_.color.border.def = m(from_.color.border.def, target_.color.border.def);
    current_.color.border.strong = m(from_.color.border.strong, target_.color.border.strong);
    current_.color.border.focus = m(from_.color.border.focus, target_.color.border.focus);
    current_.color.border.accent = m(from_.color.border.accent, target_.color.border.accent);
    current_.color.border.accent_subtle = m(from_.color.border.accent_subtle, target_.color.border.accent_subtle);
    current_.color.accent.primary = m(from_.color.accent.primary, target_.color.accent.primary);
    current_.color.accent.primary_hover = m(from_.color.accent.primary_hover, target_.color.accent.primary_hover);
    current_.color.accent.primary_active = m(from_.color.accent.primary_active, target_.color.accent.primary_active);
    current_.color.accent.primary_subtle = m(from_.color.accent.primary_subtle, target_.color.accent.primary_subtle);
    current_.color.accent.on_primary = m(from_.color.accent.on_primary, target_.color.accent.on_primary);
    current_.color.window.titlebar_bg = m(from_.color.window.titlebar_bg, target_.color.window.titlebar_bg);
    current_.color.window.control_hover = m(from_.color.window.control_hover, target_.color.window.control_hover);
    current_.color.window.dirty_indicator = m(from_.color.window.dirty_indicator, target_.color.window.dirty_indicator);
    current_.color.music.knob_arc_fill = m(from_.color.music.knob_arc_fill, target_.color.music.knob_arc_fill);
    current_.color.music.fader_unity_mark = m(from_.color.music.fader_unity_mark, target_.color.music.fader_unity_mark);
    current_.color.music.curve_primary = m(from_.color.music.curve_primary, target_.color.music.curve_primary);
    current_.color.music.curve_fill = current_.color.accent.primary.withAlpha(0.18f);
    current_.color.music.transport_loop = m(from_.color.music.transport_loop, target_.color.music.transport_loop);
    current_.color.music.midi_note_selected = m(from_.color.music.midi_note_selected, target_.color.music.midi_note_selected);
    current_.color.music.curve_band_palette[0] = m(from_.color.music.curve_band_palette[0], target_.color.music.curve_band_palette[0]);
    current_.elevation.shadow_color = m(from_.elevation.shadow_color, target_.elevation.shadow_color);

    if (u >= 1.0f) {
        current_ = target_;
        morphing_ = false;
    }
    onThemeChanged.emit(current_);
    return morphing_;
}

std::string ThemeManager::toJson() const {
    nlohmann::json j;
    j["name"] = target_.name;
    j["preset"] = static_cast<int>(target_.preset);
    j["accent_primary"] = target_.color.accent.primary.toHex();
    j["radius_base"] = target_.radius.base;
    j["radius_card_base"] = target_.radius.card_base;
    j["radius_scale"] = target_.radius.scale;
    j["user_ui_scale"] = target_.effect.user_ui_scale;
    j["card_border_style"] = static_cast<int>(target_.effect.card_border_style);
    j["blur_quality"] = static_cast<int>(target_.effect.blur_quality);
    j["reduced_motion"] = target_.motion.reduced_motion;
    return j.dump(2);
}

bool ThemeManager::fromJson(std::string_view json_str) {
    try {
        auto j = nlohmann::json::parse(json_str);
        if (j.contains("preset")) {
            setPreset(static_cast<ThemePreset>(j["preset"].get<int>()), false);
        }
        if (j.contains("accent_primary")) {
            setAccentColor(Color::fromHex(j["accent_primary"].get<std::string>()));
        }
        if (j.contains("radius_base")) {
            const float sc = j.value("radius_scale", 1.0f);
            setComponentCornerRadius(j["radius_base"].get<float>(), sc);
        }
        if (j.contains("radius_card_base")) {
            setCardCornerRadius(j["radius_card_base"].get<float>());
        }
        if (j.contains("user_ui_scale")) {
            setUiScale(j["user_ui_scale"].get<float>());
        }
        if (j.contains("card_border_style")) {
            setCardBorderStyle(static_cast<CardBorderStyle>(j["card_border_style"].get<int>()));
        }
        if (j.contains("blur_quality")) {
            setBlurQuality(static_cast<BlurQuality>(j["blur_quality"].get<int>()));
        }
        if (j.contains("reduced_motion")) {
            setReducedMotion(j["reduced_motion"].get<bool>());
        }
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace gauderio::ui
