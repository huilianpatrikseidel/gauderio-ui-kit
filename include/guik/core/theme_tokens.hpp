#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "guik/core/signal.hpp"
#include "guik/core/types.hpp"

namespace gauderio::ui {

enum class ThemePreset : uint8_t {
    DarkStudio = 0,
    LightDaylight,
    SoftNeumorphic,
    HighContrastDark,
    HighContrastLight
};

enum class CardBorderStyle : uint8_t {
    Neutral = 0,
    AccentSubtle, // Default: ~60% opacity AccentColor outline (matches approved mockups!)
    AccentSolid
};

enum class BlurQuality : uint8_t {
    Off = 0,
    FastKawase,
    HighQuality
};

/// Procedural GPU shader backdrop family for SplashWindow, auto-mapped from AccentColor OKLCH hue.
enum class SplashBackdropPattern : uint8_t {
    AutoByAccentHue = 0,
    SilkRibbons,    // Orange 20..65 deg
    AuroraFlow,     // Blue 215..275 deg
    HarmonicWaves,  // Green/Teal 115..215 deg
    NebulaContours, // Violet 275..335 deg
    AcousticRings,  // Red 335..20 deg
    SolarCaustics,  // Gold 65..115 deg
    None
};

struct SpringSpec {
    float stiffness{400.0f};
    float damping{40.0f};
    float mass{1.0f};

    /// Damping ratio zeta = c / (2 * sqrt(k * m)). 1.0 == critically damped (zero overshoot).
    [[nodiscard]] float dampingRatio() const noexcept {
        return damping / (2.0f * std::sqrt(stiffness * mass));
    }
};

struct RadiusTokens {
    float base{4.0f};      // Master corner radius for interactive components (buttons, inputs, segmented, dropdowns)
    float card_base{8.0f}; // Independent master corner radius for Cards, Panels, Dialogs & SplashWindow
    float scale{1.0f};     // Global multiplier (0.0 = sharp square, 1.0 = default, 2.0 = rounded)

    float none{0.0f};
    float xs{2.0f};
    float sm{4.0f};
    float md{6.0f};
    float lg{8.0f};
    float xl{12.0f};
    float card{8.0f};
    float pill{9999.0f};

    void recompute() noexcept {
        const float sc = std::max(0.0f, scale);
        const float b = std::max(0.0f, base) * sc;
        const float cb = std::max(0.0f, card_base) * sc;
        none = 0.0f;
        xs   = b * 0.5f;
        sm   = b * 1.0f;
        md   = b * 1.5f;
        lg   = b * 2.0f;
        xl   = b * 3.0f;
        card = cb;
        pill = 9999.0f;
    }
};

struct SpacingTokens {
    float unit{4.0f};
    float xxs{2.0f};
    float xs{4.0f};
    float sm{8.0f};
    float md{12.0f};
    float lg{16.0f};
    float xl{24.0f};
    float xxl{32.0f};
};

struct SizingTokens {
    float control_xs{24.0f};
    float control_sm{28.0f};
    float control_md{32.0f};
    float control_lg{40.0f};
    float icon_xs{12.0f};
    float icon_sm{16.0f};
    float icon_md{20.0f};
    float icon_lg{24.0f};
    float scrollbar_width{10.0f};
    float titlebar_height{44.0f};        // Sober 44dp TitleBar (matches Decent Sampler Editor!)
    float titlebar_dialog_height{36.0f};
    float window_control_width{44.0f};
};

struct TypographyTokens {
    std::string font_ui{"Jost"};
    std::string font_mono{"Space Mono"};
    float size_xs{10.5f};
    float size_sm{12.0f};
    float size_md{13.5f};
    float size_lg{16.0f};
    float size_xl{20.0f};
    float size_2xl{26.0f};
    float line_height_tight{1.2f};
    float line_height_normal{1.45f};
    int weight_regular{400};
    int weight_medium{500};
    int weight_semibold{600};
    int weight_bold{700};
    bool tabular_nums{true};
};

struct ElevationTokens {
    float sm_blur{6.0f};
    float sm_offset_y{2.0f};
    float md_blur{16.0f};
    float md_offset_y{8.0f};
    float lg_blur{28.0f};
    float lg_offset_y{14.0f};
    Color shadow_color{Color::fromRgba8(0, 0, 0, 140)};
};

struct BorderTokens {
    float width_thin{1.0f};
    float width_medium{1.5f};
    float width_focus{2.0f};
};

struct NeumorphicTokens {
    bool enabled{false};
    float extrude_depth{4.0f};
    float inset_depth{3.0f};
    float blur_radius{8.0f};
    Color highlight{Color::fromRgba8(255, 255, 255, 22)};
    Color shadow{Color::fromRgba8(0, 0, 0, 130)};
};

struct EffectTokens {
    BlurQuality blur_quality{BlurQuality::FastKawase};
    float backdrop_blur_sm{6.0f};
    float backdrop_blur_md{12.0f};
    float backdrop_blur_lg{20.0f};
    float opacity_disabled{0.42f};
    float user_ui_scale{1.0f}; // [0.75 .. 2.00]
    CardBorderStyle card_border_style{CardBorderStyle::AccentSubtle};
};

struct MotionTokens {
    float duration_fast_ms{120.0f};
    float duration_normal_ms{220.0f};
    float duration_slow_ms{340.0f};
    float theme_morph_ms{250.0f};
    // Critically damped (zeta == 1.000) -> ZERO overshoot!
    SpringSpec spring_snappy{400.0f, 40.0f, 1.0f};
    SpringSpec spring_gentle{225.0f, 30.0f, 1.0f};
    // Opt-in lightly underdamped expressive spring (~zeta = 0.72) for XYPad/playful micro-interactions
    SpringSpec spring_expressive{324.0f, 26.0f, 1.0f};
    uint32_t decorative_fps_cap{30};
    bool reduced_motion{false};
};

struct ZLayerTokens {
    int32_t base{0};
    int32_t sticky{10};
    int32_t dropdown{100};
    int32_t popover{200};
    int32_t floating{300};
    int32_t modal{400};
    int32_t snackbar{500};
    int32_t tooltip{600};
};

struct ColorTokens {
    struct Bg {
        Color canvas;
        Color surface;
        Color surface_subtle;
        Color surface_elevated;
        Color surface_hover;
        Color surface_selected;
        Color input;
        Color input_disabled;
        Color tooltip;
        Color scrim;
        Color glass_tint;
        Color glass_fallback;
    } bg;

    struct Text {
        Color primary;
        Color secondary;
        Color muted;
        Color disabled;
        Color inverse;
    } text;

    struct Border {
        Color subtle;
        Color def;
        Color strong;
        Color focus;
        Color accent;
        Color accent_subtle;
    } border;

    struct Accent {
        Color primary;
        Color primary_hover;
        Color primary_active;
        Color primary_subtle;
        Color on_primary;
        Color secondary;
    } accent;

    struct Status {
        Color success;
        Color on_success;
        Color warning;
        Color on_warning;
        Color danger;
        Color on_danger;
        Color info;
        Color on_info;
    } status;

    struct WindowChrome {
        Color titlebar_bg;
        Color border_active;
        Color border_inactive;
        Color control_hover;
        Color control_active;
        Color close_hover;
        Color close_active;
        Color dirty_indicator;
    } window;

    struct Music {
        Color lcd_bg;
        Color lcd_fg;
        Color lcd_dim;
        Color lcd_border;
        Color meter_low;
        Color meter_mid;
        Color meter_warning;
        Color meter_clip;
        Color meter_off;
        Color mute_active;
        Color on_mute;
        Color mute_implicit;
        Color solo_active;
        Color on_solo;
        Color rec_arm_active;
        Color on_rec_arm;
        Color transport_play;
        Color transport_record;
        Color transport_loop;
        Color transport_metro;
        Color knob_arc_track;
        Color knob_arc_fill;
        Color knob_pointer;
        Color fader_track;
        Color fader_cap;
        Color fader_unity_mark;
        Color key_white;
        Color key_white_pressed;
        Color key_black;
        Color key_black_pressed;
        Color key_scale_highlight;
        Color grid_bar;
        Color grid_beat;
        Color curve_primary;
        Color curve_fill;
        Color midi_note_selected;
        std::array<Color, 6> curve_band_palette;
    } music;
};

struct ThemeTokens {
    std::string name{"Dark Studio"};
    ThemePreset preset{ThemePreset::DarkStudio};
    bool is_dark{true};
    bool is_high_contrast{false};

    ColorTokens color{};
    RadiusTokens radius{};
    SpacingTokens spacing{};
    SizingTokens sizing{};
    TypographyTokens typography{};
    ElevationTokens elevation{};
    BorderTokens border{};
    NeumorphicTokens neu{};
    EffectTokens effect{};
    MotionTokens motion{};
    ZLayerTokens z_layer{};
};

struct WcagAuditFailure {
    std::string pair_name;
    float actual_ratio{0.0f};
    float required_ratio{0.0f};
};

/// Resolves an AccentColor into the matching procedural SplashWindow shader pattern via OKLCH hue.
[[nodiscard]] SplashBackdropPattern resolveSplashPatternForAccent(Color accent_srgb) noexcept;

/// Computes harmonic OKLCH palette (primary, analogous +32 deg, analogous -28 deg) for Splash shader.
struct SplashHarmonicPalette {
    LinearColor primary;
    LinearColor harmonic_a;
    LinearColor harmonic_b;
    SplashBackdropPattern pattern{SplashBackdropPattern::SilkRibbons};
};
[[nodiscard]] SplashHarmonicPalette deriveSplashPalette(Color accent_srgb,
                                                        SplashBackdropPattern override_pattern,
                                                        bool is_light_theme) noexcept;

/// Instantiable ThemeManager (owned by ApplicationContext — zero global singletons!).
class ThemeManager {
public:
    explicit ThemeManager(ThemePreset initial = ThemePreset::DarkStudio);

    [[nodiscard]] static ThemeTokens buildPreset(ThemePreset preset);

    /// Dynamically derives accent hover/active/subtle/border/on_primary in OKLCH space while
    /// enforcing WCAG >= 4.5:1 (or >= 7.0:1 in HighContrast) on primary controls.
    static void applyAccentOklch(ThemeTokens& tokens, Color new_accent_srgb);

    /// Audits all critical foreground/background & border pairs against WCAG 2.1 AA / AAA.
    [[nodiscard]] static std::vector<WcagAuditFailure> auditWcag(const ThemeTokens& tokens);

    void setPreset(ThemePreset preset, bool animate = true);
    void setAccentColor(Color accent_srgb);
    void clearCustomAccent();
    void setCornerRadius(float base_dp, float scale = 1.0f);
    void setComponentCornerRadius(float component_base_dp, float scale = 1.0f);
    void setCardCornerRadius(float card_base_dp);
    void setUiScale(float user_scale);
    void setCardBorderStyle(CardBorderStyle style);
    void setBlurQuality(BlurQuality quality);
    void setReducedMotion(bool reduced);

    /// Advances smooth 250ms OKLab theme crossfade. Returns true while morphing.
    bool tickMorph(float dt_ms);

    [[nodiscard]] const ThemeTokens& current() const noexcept { return current_; }
    [[nodiscard]] const ThemeTokens& target() const noexcept { return target_; }
    [[nodiscard]] bool isMorphing() const noexcept { return morphing_; }

    /// Serializes / deserializes customizable ThemeTokens fields to/from JSON.
    [[nodiscard]] std::string toJson() const;
    bool fromJson(std::string_view json_str);

    Signal<const ThemeTokens&> onThemeChanged;

private:
    ThemeTokens from_{};
    ThemeTokens current_{};
    ThemeTokens target_{};
    std::optional<Color> custom_accent_;
    float morph_elapsed_ms_{0.0f};
    bool morphing_{false};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
