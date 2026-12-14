#pragma once

// Gauderio UI Kit — Standalone Procedural Splash Shader Math (Zero Heavy Dependencies)
// Implements all 6 OKLCH hue-mapped organic patterns identically to shaders/sdf_splash_bg.glsl:
//   0: SilkRibbons    (Orange 36..75 deg)
//   1: AuroraFlow     (Blue 215..275 deg)
//   2: HarmonicWaves  (Green/Teal 120..215 deg)
//   3: NebulaContours (Violet 275..335 deg)
//   4: AcousticRings  (Red 335..36 deg)
//   5: SolarCaustics  (Gold 75..120 deg)

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gauderio::ui::splash_cpu {

struct RgbaF {
    float r{0.0f};
    float g{0.0f};
    float b{0.0f};
    float a{1.0f};
};

struct OklchF {
    float L{0.0f};
    float C{0.0f};
    float h_deg{0.0f};
};

struct Palette {
    RgbaF primary;
    RgbaF harmonic_a;
    RgbaF harmonic_b;
    int pattern_index{0}; // 0..5 matching sdf_splash_bg.glsl u_pattern_id
};

inline float smoothstepF(float e0, float e1, float x) noexcept {
    const float denom = e1 - e0;
    const float t = std::clamp((x - e0) / (std::abs(denom) > 1e-6f ? denom : 1e-6f), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float srgbToLinearChan(float c) noexcept {
    const float x = std::clamp(c, 0.0f, 1.0f);
    return (x <= 0.04045f) ? (x / 12.92f) : std::pow((x + 0.055f) / 1.055f, 2.4f);
}

inline float linearToSrgbChan(float c) noexcept {
    const float x = std::clamp(c, 0.0f, 1.0f);
    return (x <= 0.0031308f) ? (12.92f * x) : (1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f);
}

inline RgbaF srgbToLinear(RgbaF srgb) noexcept {
    return {srgbToLinearChan(srgb.r), srgbToLinearChan(srgb.g), srgbToLinearChan(srgb.b), srgb.a};
}

inline RgbaF linearToSrgb(RgbaF lin) noexcept {
    return {linearToSrgbChan(lin.r), linearToSrgbChan(lin.g), linearToSrgbChan(lin.b), lin.a};
}

inline RgbaF rgb8ToSrgb(uint32_t rgb00) noexcept {
    const float r = static_cast<float>((rgb00 >> 16) & 0xFFu) / 255.0f;
    const float g = static_cast<float>((rgb00 >> 8) & 0xFFu) / 255.0f;
    const float b = static_cast<float>(rgb00 & 0xFFu) / 255.0f;
    return {r, g, b, 1.0f};
}

inline OklchF srgbToOklch(RgbaF srgb) noexcept {
    const RgbaF lin = srgbToLinear(srgb);
    const float l = 0.4122214708f * lin.r + 0.5363325363f * lin.g + 0.0514459929f * lin.b;
    const float m = 0.2119034982f * lin.r + 0.6806995451f * lin.g + 0.1073969566f * lin.b;
    const float s = 0.0883024619f * lin.r + 0.2817188376f * lin.g + 0.6299787005f * lin.b;

    const float l_ = std::cbrt(std::max(0.0f, l));
    const float m_ = std::cbrt(std::max(0.0f, m));
    const float s_ = std::cbrt(std::max(0.0f, s));

    const float L = 0.2104542553f * l_ + 0.7936177850f * m_ - 0.0040720468f * s_;
    const float a = 1.9779984951f * l_ - 2.4285922050f * m_ + 0.4505937099f * s_;
    const float b = 0.0259040371f * l_ + 0.7827717662f * m_ - 0.8086757660f * s_;

    const float C = std::sqrt(a * a + b * b);
    float h = std::atan2(b, a) * 57.29577951308232f;
    if (h < 0.0f) h += 360.0f;
    return {L, C, h};
}

inline RgbaF oklchToSrgb(OklchF c) noexcept {
    const float h_rad = c.h_deg * 0.017453292519943295f;
    const float a = c.C * std::cos(h_rad);
    const float b = c.C * std::sin(h_rad);

    const float l_ = c.L + 0.3963377774f * a + 0.2158037573f * b;
    const float m_ = c.L - 0.1055613458f * a - 0.0638541728f * b;
    const float s_ = c.L - 0.0894841775f * a - 1.2914855480f * b;

    const float l = l_ * l_ * l_;
    const float m = m_ * m_ * m_;
    const float s = s_ * s_ * s_;

    const float r = +4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s;
    const float g = -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s;
    const float bl = -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s;
    return linearToSrgb({r, g, bl, 1.0f});
}

inline int resolvePatternIndexForAccent(RgbaF accent_srgb) noexcept {
    const float h = srgbToOklch(accent_srgb).h_deg;
    if (h >= 36.0f && h < 75.0f)   return 0; // SilkRibbons
    if (h >= 75.0f && h < 120.0f)  return 5; // SolarCaustics
    if (h >= 120.0f && h < 215.0f) return 2; // HarmonicWaves
    if (h >= 215.0f && h < 275.0f) return 1; // AuroraFlow
    if (h >= 275.0f && h < 335.0f) return 3; // NebulaContours
    return 4;                                // AcousticRings
}

/// Computes harmonic OKLCH palette (sRGB values for procedural pixel blending).
/// `pattern_code`: 0 = AutoByAccentHue, 1..6 = explicit (matching SplashBackdropPattern).
inline Palette buildPalette(RgbaF accent_srgb, int pattern_code, bool is_light_theme) noexcept {
    const auto base = srgbToOklch(accent_srgb);
    const int pat_idx = (pattern_code <= 0 || pattern_code > 6)
        ? resolvePatternIndexForAccent(accent_srgb)
        : (pattern_code - 1);

    auto wrapHue = [](float h) noexcept {
        h = std::fmod(h, 360.0f);
        return (h < 0.0f) ? (h + 360.0f) : h;
    };

    const float lum_shift = is_light_theme ? 0.05f : 0.0f;
    const RgbaF harm_a = oklchToSrgb({
        std::clamp(base.L - 0.06f + lum_shift, 0.35f, 0.85f),
        std::clamp(base.C * 1.05f, 0.06f, 0.26f),
        wrapHue(base.h_deg + 32.0f)
    });
    const RgbaF harm_b = oklchToSrgb({
        std::clamp(base.L + 0.08f, 0.45f, 0.90f),
        std::clamp(base.C * 0.92f, 0.05f, 0.24f),
        wrapHue(base.h_deg - 28.0f)
    });

    return {accent_srgb, harm_a, harm_b, pat_idx};
}

enum class MaskMode : uint8_t {
    CardRightWeighted = 0, // SplashWindow / AboutDialog hero
    VerticalSidebar   = 1  // Narrow installer sidebar (glowing lower atmospheric field + top-right shimmer)
};

inline void evalSplashPixel(float uv_x,
                            float uv_y,
                            float time_sec,
                            const Palette& pal,
                            bool is_light_theme,
                            MaskMode mask_mode,
                            float& out_r,
                            float& out_g,
                            float& out_b,
                            float& out_a) noexcept {
    float mask = 0.0f;
    float px = 0.0f;
    float py = 0.0f;
    if (mask_mode == MaskMode::CardRightWeighted) {
        mask = smoothstepF(0.42f, 0.86f, uv_x) * (1.0f - smoothstepF(0.50f, 0.68f, uv_y)) * 0.62f;
        px = (uv_x - 0.76f) * 2.4f;
        py = (uv_y - 0.36f) * 2.0f;
    } else {
        // Vertical sidebar: subtle atmospheric ribbons in upper-right behind title + gentle glow near footer,
        // keeping the center navigation zone dark & effortlessly readable.
        const float top_glow = smoothstepF(0.15f, 0.95f, uv_x) * (1.0f - smoothstepF(0.06f, 0.42f, uv_y)) * 0.56f;
        const float low_glow = smoothstepF(0.05f, 0.90f, uv_x) * smoothstepF(0.68f, 0.98f, uv_y) * 0.48f;
        mask = std::min(0.68f, top_glow + low_glow);
        px = (uv_x - 0.58f) * 1.9f;
        py = (uv_y - 0.30f) * 2.6f;
    }

    if (mask <= 0.002f) {
        out_r = out_g = out_b = out_a = 0.0f;
        return;
    }

    const RgbaF c1 = pal.primary;
    const RgbaF c2 = pal.harmonic_a;
    const RgbaF c3 = pal.harmonic_b;
    const float t = time_sec * 0.45f;
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f;

    switch (pal.pattern_index) {
        case 0: { // SilkRibbons
            const float w1 = std::sin(py * 2.4f + t) * 0.28f + std::cos(py * 1.3f - t * 0.7f) * 0.14f;
            const float w2 = std::cos(py * 2.0f - t * 0.85f) * 0.30f + std::sin(py * 2.9f + t * 0.5f) * 0.11f;
            const float d1 = std::abs(px - w1);
            const float d2 = std::abs(px - w2 - 0.24f);
            const float f1 = std::exp(-d1 * 3.4f);
            const float f2 = std::exp(-d2 * 3.8f);
            const float cr = std::exp(-d1 * 22.0f) * 0.72f + std::exp(-d2 * 20.0f) * 0.50f;
            r = c1.r * f1 * 0.58f + c2.r * f2 * 0.52f + (c3.r * 0.65f + 0.35f) * cr;
            g = c1.g * f1 * 0.58f + c2.g * f2 * 0.52f + (c3.g * 0.65f + 0.35f) * cr;
            b = c1.b * f1 * 0.58f + c2.b * f2 * 0.52f + (c3.b * 0.65f + 0.35f) * cr;
            a = std::clamp((f1 * 0.44f + f2 * 0.40f + cr * 0.48f) * mask, 0.0f, 0.86f);
            break;
        }
        case 1: { // AuroraFlow
            const float a1 = std::sin(px * 2.8f + py * 1.4f + t) * 0.25f;
            const float a2 = std::cos(px * 2.1f - py * 1.9f - t * 0.8f) * 0.25f;
            const float d1 = std::abs(px + a1);
            const float d2 = std::abs(px - 0.26f + a2);
            const float b1 = std::exp(-d1 * 3.0f);
            const float b2 = std::exp(-d2 * 3.5f);
            const float rd = std::exp(-d1 * 18.0f) * 0.65f;
            r = c1.r * b1 * 0.54f + c2.r * b2 * 0.50f + c3.r * rd;
            g = c1.g * b1 * 0.54f + c2.g * b2 * 0.50f + c3.g * rd;
            b = c1.b * b1 * 0.54f + c2.b * b2 * 0.50f + c3.b * rd;
            a = std::clamp((b1 * 0.40f + b2 * 0.38f + rd * 0.45f) * mask, 0.0f, 0.82f);
            break;
        }
        case 2: { // HarmonicWaves
            float acc = 0.0f;
            for (int i = 0; i < 4; ++i) {
                const float fi = static_cast<float>(i);
                const float y = std::sin(px * (2.2f + fi * 0.6f) + t * (0.8f + fi * 0.2f) + fi) * 0.26f;
                acc += std::exp(-std::abs(py - y + (fi - 1.5f) * 0.16f) * 14.0f) * (0.45f - fi * 0.06f);
            }
            const float my = std::clamp(uv_y, 0.0f, 1.0f);
            r = (c1.r + (c2.r - c1.r) * my) * acc * 1.3f;
            g = (c1.g + (c2.g - c1.g) * my) * acc * 1.3f;
            b = (c1.b + (c2.b - c1.b) * my) * acc * 1.3f;
            a = std::clamp(acc * mask, 0.0f, 0.80f);
            break;
        }
        case 3: { // NebulaContours
            const float dx = px * 0.85f;
            const float dy = py * 1.15f;
            const float d = std::sqrt(dx * dx + dy * dy) +
                            0.18f * std::sin(px * 3.0f + t) * std::cos(py * 2.6f - t * 0.7f);
            const float rings = std::pow(0.5f + 0.5f * std::cos(d * 18.0f - t * 2.0f), 6.0f);
            const float glow = std::exp(-d * 1.4f);
            const float k = glow * 0.5f + rings * 0.75f;
            r = (c1.r + (c2.r - c1.r) * rings) * k;
            g = (c1.g + (c2.g - c1.g) * rings) * k;
            b = (c1.b + (c2.b - c1.b) * rings) * k;
            a = std::clamp((glow * 0.35f + rings * 0.45f) * mask, 0.0f, 0.82f);
            break;
        }
        case 4: { // AcousticRings
            const float rx = px - 0.35f;
            const float dist = std::sqrt(rx * rx + py * py);
            const float wave = std::pow(0.5f + 0.5f * std::sin(dist * 22.0f - t * 3.0f), 8.0f) *
                               std::exp(-dist * 1.1f);
            const float bloom = std::exp(-dist * 1.6f) * 0.42f;
            r = c1.r * (bloom + wave * 0.9f) + c3.r * wave * 0.4f;
            g = c1.g * (bloom + wave * 0.9f) + c3.g * wave * 0.4f;
            b = c1.b * (bloom + wave * 0.9f) + c3.b * wave * 0.4f;
            a = std::clamp((bloom + wave * 0.6f) * mask, 0.0f, 0.82f);
            break;
        }
        default: { // 5: SolarCaustics
            const float va = std::sin(px * 4.0f + t) + std::cos(py * 3.5f - t * 0.8f);
            const float vb = std::sin((px + py) * 3.2f - t * 0.6f);
            const float caust = std::pow(std::clamp(1.0f - std::abs(va + vb) * 0.38f, 0.0f, 1.0f), 4.0f);
            const float k = 0.35f + caust * 0.95f;
            r = (c1.r + (c2.r - c1.r) * caust) * k;
            g = (c1.g + (c2.g - c1.g) * caust) * k;
            b = (c1.b + (c2.b - c1.b) * caust) * k;
            a = std::clamp(caust * 0.72f * mask, 0.0f, 0.80f);
            break;
        }
    }

    if (is_light_theme) a *= 0.62f;
    out_r = std::min(1.0f, r);
    out_g = std::min(1.0f, g);
    out_b = std::min(1.0f, b);
    out_a = std::clamp(a, 0.0f, 1.0f);
}

inline void renderSplashBgra32(uint8_t* bgra,
                               int32_t w,
                               int32_t h,
                               int32_t stride_bytes,
                               RgbaF bg_srgb,
                               const Palette& pal,
                               float time_sec,
                               bool is_light_theme,
                               MaskMode mask_mode) noexcept {
    if (!bgra || w <= 0 || h <= 0) return;
    const float inv_w = 1.0f / static_cast<float>(std::max(1, w));
    const float inv_h = 1.0f / static_cast<float>(std::max(1, h));
    for (int32_t y = 0; y < h; ++y) {
        uint8_t* row = bgra + static_cast<size_t>(y) * static_cast<size_t>(stride_bytes);
        const float uv_y = (static_cast<float>(y) + 0.5f) * inv_h;
        for (int32_t x = 0; x < w; ++x) {
            const float uv_x = (static_cast<float>(x) + 0.5f) * inv_w;
            float sr = 0.0f, sg = 0.0f, sb = 0.0f, sa = 0.0f;
            evalSplashPixel(uv_x, uv_y, time_sec, pal, is_light_theme, mask_mode, sr, sg, sb, sa);
            const float r = std::clamp(bg_srgb.r * (1.0f - sa) + sr * sa, 0.0f, 1.0f);
            const float g = std::clamp(bg_srgb.g * (1.0f - sa) + sg * sa, 0.0f, 1.0f);
            const float b = std::clamp(bg_srgb.b * (1.0f - sa) + sb * sa, 0.0f, 1.0f);
            const size_t off = static_cast<size_t>(x) * 4u;
            row[off + 0] = static_cast<uint8_t>(b * 255.0f + 0.5f);
            row[off + 1] = static_cast<uint8_t>(g * 255.0f + 0.5f);
            row[off + 2] = static_cast<uint8_t>(r * 255.0f + 0.5f);
            row[off + 3] = 255u;
        }
    }
}

} // namespace gauderio::ui::splash_cpu
