#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>

namespace gauderio::ui {

using LogicalPx = float;
using PhysicalPx = float;
using RowId = uint64_t;
using WidgetId = uint64_t;

struct Vec2F {
    float x{0.0f};
    float y{0.0f};
    constexpr Vec2F operator+(Vec2F o) const noexcept { return {x + o.x, y + o.y}; }
    constexpr Vec2F operator-(Vec2F o) const noexcept { return {x - o.x, y - o.y}; }
    constexpr Vec2F operator*(float s) const noexcept { return {x * s, y * s}; }
    constexpr bool operator==(Vec2F o) const noexcept { return x == o.x && y == o.y; }
};

struct Vec2I {
    int32_t x{0};
    int32_t y{0};
    constexpr bool operator==(Vec2I o) const noexcept { return x == o.x && y == o.y; }
};

struct Vec2D {
    double x{0.0};
    double y{0.0};
    constexpr bool operator==(Vec2D o) const noexcept { return x == o.x && y == o.y; }
};

struct Insets {
    float top{0.0f};
    float right{0.0f};
    float bottom{0.0f};
    float left{0.0f};

    static constexpr Insets all(float v) noexcept { return {v, v, v, v}; }
    static constexpr Insets symmetric(float v, float h) noexcept { return {v, h, v, h}; }
};

struct CornerRadii {
    float tl{0.0f};
    float tr{0.0f};
    float br{0.0f};
    float bl{0.0f};

    static constexpr CornerRadii all(float r) noexcept { return {r, r, r, r}; }
    static constexpr CornerRadii top(float r) noexcept { return {r, r, 0.0f, 0.0f}; }
    static constexpr CornerRadii bottom(float r) noexcept { return {0.0f, 0.0f, r, r}; }
    static constexpr CornerRadii left(float r) noexcept { return {r, 0.0f, 0.0f, r}; }
    static constexpr CornerRadii right(float r) noexcept { return {0.0f, r, r, 0.0f}; }
};

struct RectF {
    float x{0.0f};
    float y{0.0f};
    float w{0.0f};
    float h{0.0f};

    [[nodiscard]] constexpr float right() const noexcept { return x + w; }
    [[nodiscard]] constexpr float bottom() const noexcept { return y + h; }
    [[nodiscard]] constexpr Vec2F center() const noexcept { return {x + w * 0.5f, y + h * 0.5f}; }
    [[nodiscard]] constexpr bool empty() const noexcept { return w <= 0.0f || h <= 0.0f; }

    [[nodiscard]] constexpr bool contains(Vec2F p) const noexcept {
        return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h;
    }

    [[nodiscard]] constexpr bool intersects(const RectF& o) const noexcept {
        return !(x >= o.right() || right() <= o.x || y >= o.bottom() || bottom() <= o.y);
    }

    [[nodiscard]] constexpr RectF intersected(const RectF& o) const noexcept {
        const float nx = std::max(x, o.x);
        const float ny = std::max(y, o.y);
        const float nr = std::min(right(), o.right());
        const float nb = std::min(bottom(), o.bottom());
        if (nr <= nx || nb <= ny) return {};
        return {nx, ny, nr - nx, nb - ny};
    }

    [[nodiscard]] constexpr RectF united(const RectF& o) const noexcept {
        if (empty()) return o;
        if (o.empty()) return *this;
        const float nx = std::min(x, o.x);
        const float ny = std::min(y, o.y);
        const float nr = std::max(right(), o.right());
        const float nb = std::max(bottom(), o.bottom());
        return {nx, ny, nr - nx, nb - ny};
    }

    [[nodiscard]] constexpr RectF inset(Insets in) const noexcept {
        return {x + in.left, y + in.top, std::max(0.0f, w - in.left - in.right),
                std::max(0.0f, h - in.top - in.bottom)};
    }

    [[nodiscard]] constexpr RectF expanded(float pad) const noexcept {
        return {x - pad, y - pad, w + pad * 2.0f, h + pad * 2.0f};
    }

    [[nodiscard]] constexpr bool operator==(const RectF& o) const noexcept {
        return x == o.x && y == o.y && w == o.w && h == o.h;
    }
};

struct TextRange {
    size_t start{0}; // UTF-8 byte offset
    size_t end{0};
    [[nodiscard]] constexpr bool empty() const noexcept { return start == end; }
    [[nodiscard]] constexpr size_t minPos() const noexcept { return std::min(start, end); }
    [[nodiscard]] constexpr size_t maxPos() const noexcept { return std::max(start, end); }
};

/// Fractional HiDPI pixel snapping helper (prevents blurry 1dp lines at 125% / 150%).
[[nodiscard]] inline float snapToPhysicalPixel(float logical_px, float dpi_scale) noexcept {
    if (dpi_scale <= 0.0f) return logical_px;
    return std::round(logical_px * dpi_scale) / dpi_scale;
}

struct LinearColor {
    float r{0.0f};
    float g{0.0f};
    float b{0.0f};
    float a{1.0f};
};

struct OklabColor {
    float L{0.0f}; // [0..1]
    float a{0.0f};
    float b{0.0f};
    float alpha{1.0f};
};

struct OklchColor {
    float L{0.0f};     // [0..1]
    float C{0.0f};     // chroma [0..~0.4]
    float h_deg{0.0f}; // hue degrees [0..360)
    float alpha{1.0f};
};

/// Canonical public API color stored in sRGB [0..1] (converted to Linear RGB for GPU shaders
/// and OKLab/OKLCH for perceptually uniform theme morphing & Accent Color derivation).
struct Color {
    float r{0.0f};
    float g{0.0f};
    float b{0.0f};
    float a{1.0f};

    static constexpr Color rgba(float r, float g, float b, float a = 1.0f) noexcept {
        return {r, g, b, a};
    }

    static constexpr Color fromRgba8(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) noexcept {
        return {r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f};
    }

    static constexpr Color transparent() noexcept { return {0.0f, 0.0f, 0.0f, 0.0f}; }
    static constexpr Color white(float a = 1.0f) noexcept { return {1.0f, 1.0f, 1.0f, a}; }
    static constexpr Color black(float a = 1.0f) noexcept { return {0.0f, 0.0f, 0.0f, a}; }

    static Color fromHex(std::string_view hex) noexcept {
        if (!hex.empty() && hex.front() == '#') hex.remove_prefix(1);
        auto parseByte = [](std::string_view s) -> uint8_t {
            uint8_t v = 0;
            for (char c : s) {
                v <<= 4;
                if (c >= '0' && c <= '9') v |= static_cast<uint8_t>(c - '0');
                else if (c >= 'a' && c <= 'f') v |= static_cast<uint8_t>(10 + c - 'a');
                else if (c >= 'A' && c <= 'F') v |= static_cast<uint8_t>(10 + c - 'A');
            }
            return v;
        };
        if (hex.size() == 6) {
            return fromRgba8(parseByte(hex.substr(0, 2)), parseByte(hex.substr(2, 2)),
                             parseByte(hex.substr(4, 2)), 255);
        }
        if (hex.size() == 8) {
            return fromRgba8(parseByte(hex.substr(0, 2)), parseByte(hex.substr(2, 2)),
                             parseByte(hex.substr(4, 2)), parseByte(hex.substr(6, 2)));
        }
        return black();
    }

    [[nodiscard]] std::string toHex(bool include_alpha = false) const {
        auto toU8 = [](float f) -> int {
            return static_cast<int>(std::round(std::clamp(f, 0.0f, 1.0f) * 255.0f));
        };
        std::ostringstream oss;
        oss << '#' << std::uppercase << std::hex << std::setfill('0')
            << std::setw(2) << toU8(r) << std::setw(2) << toU8(g) << std::setw(2) << toU8(b);
        if (include_alpha) oss << std::setw(2) << toU8(a);
        return oss.str();
    }

    [[nodiscard]] constexpr Color withAlpha(float new_a) const noexcept {
        return {r, g, b, std::clamp(new_a, 0.0f, 1.0f)};
    }

    static float srgbChannelToLinear(float c) noexcept {
        c = std::clamp(c, 0.0f, 1.0f);
        return (c <= 0.04045f) ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
    }

    static float linearChannelToSrgb(float c) noexcept {
        c = std::clamp(c, 0.0f, 1.0f);
        return (c <= 0.0031308f) ? (c * 12.92f) : (1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f);
    }

    [[nodiscard]] LinearColor toLinear() const noexcept {
        return {srgbChannelToLinear(r), srgbChannelToLinear(g), srgbChannelToLinear(b), a};
    }

    static Color fromLinear(LinearColor lin) noexcept {
        return {linearChannelToSrgb(lin.r), linearChannelToSrgb(lin.g), linearChannelToSrgb(lin.b), lin.a};
    }

    // Björn Ottosson's exact OKLab <-> Linear sRGB transform
    [[nodiscard]] OklabColor toOklab() const noexcept {
        const auto lin = toLinear();
        const float l = 0.4122214708f * lin.r + 0.5363325363f * lin.g + 0.0514459929f * lin.b;
        const float m = 0.2119034982f * lin.r + 0.6806995451f * lin.g + 0.1073969566f * lin.b;
        const float s = 0.0883024619f * lin.r + 0.2817188376f * lin.g + 0.6299787005f * lin.b;

        const float l_ = std::cbrt(std::max(0.0f, l));
        const float m_ = std::cbrt(std::max(0.0f, m));
        const float s_ = std::cbrt(std::max(0.0f, s));

        return OklabColor{
            .L = 0.2104542553f * l_ + 0.7936177850f * m_ - 0.0040720468f * s_,
            .a = 1.9779984951f * l_ - 2.4285922050f * m_ + 0.4505937099f * s_,
            .b = 0.0259040371f * l_ + 0.7827717662f * m_ - 0.8086757660f * s_,
            .alpha = a,
        };
    }

    static Color fromOklab(OklabColor lab) noexcept {
        const float l_ = lab.L + 0.3963377774f * lab.a + 0.2158037573f * lab.b;
        const float m_ = lab.L - 0.1055613458f * lab.a - 0.0638541728f * lab.b;
        const float s_ = lab.L - 0.0894841775f * lab.a - 1.2914855480f * lab.b;

        const float l = l_ * l_ * l_;
        const float m = m_ * m_ * m_;
        const float s = s_ * s_ * s_;

        const LinearColor lin{
            .r = +4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s,
            .g = -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s,
            .b = -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s,
            .a = lab.alpha,
        };
        return fromLinear(lin);
    }

    [[nodiscard]] OklchColor toOklch() const noexcept {
        const auto lab = toOklab();
        const float C = std::sqrt(lab.a * lab.a + lab.b * lab.b);
        float h = std::atan2(lab.b, lab.a) * (180.0f / 3.14159265358979323846f);
        if (h < 0.0f) h += 360.0f;
        return {lab.L, C, h, lab.alpha};
    }

    static Color fromOklch(OklchColor lch) noexcept {
        const float rad = lch.h_deg * (3.14159265358979323846f / 180.0f);
        return fromOklab({lch.L, lch.C * std::cos(rad), lch.C * std::sin(rad), lch.alpha});
    }

    /// Perceptually smooth interpolation in OKLab space (used for 250ms live theme morphing).
    static Color lerpOklab(Color c0, Color c1, float t) noexcept {
        t = std::clamp(t, 0.0f, 1.0f);
        const auto a0 = c0.toOklab();
        const auto a1 = c1.toOklab();
        return fromOklab({
            a0.L + (a1.L - a0.L) * t,
            a0.a + (a1.a - a0.a) * t,
            a0.b + (a1.b - a0.b) * t,
            a0.alpha + (a1.alpha - a0.alpha) * t,
        });
    }

    /// Alpha-composites foreground `fg` over opaque background `bg` in sRGB/Linear space.
    [[nodiscard]] static Color compositeOver(Color fg, Color bg) noexcept {
        const auto fl = fg.toLinear();
        const auto bl = bg.toLinear();
        const float oa = fl.a + bl.a * (1.0f - fl.a);
        if (oa <= 1e-6f) return transparent();
        return fromLinear({
            (fl.r * fl.a + bl.r * bl.a * (1.0f - fl.a)) / oa,
            (fl.g * fl.a + bl.g * bl.a * (1.0f - fl.a)) / oa,
            (fl.b * fl.a + bl.b * bl.a * (1.0f - fl.a)) / oa,
            oa,
        });
    }

    /// WCAG 2.1 Relative Luminance (ITU-R BT.709 coefficients on Linear RGB).
    [[nodiscard]] float relativeLuminance() const noexcept {
        const auto lin = toLinear();
        return 0.2126f * lin.r + 0.7152f * lin.g + 0.0722f * lin.b;
    }

    /// WCAG 2.1 Contrast Ratio [1.0 .. 21.0].
    [[nodiscard]] static float contrastRatio(Color fg, Color bg) noexcept {
        if (fg.a < 1.0f) fg = compositeOver(fg, bg);
        const float l1 = fg.relativeLuminance();
        const float l2 = bg.relativeLuminance();
        const float hi = std::max(l1, l2);
        const float lo = std::min(l1, l2);
        return (hi + 0.05f) / (lo + 0.05f);
    }

    /// Selects the highest-contrast accessible ink (dark or white) for any arbitrary background color.
    [[nodiscard]] static Color accessibleInkFor(Color bg) noexcept {
        const Color dark_ink = fromHex("#0D0E11");
        const Color light_ink = fromHex("#FFFFFF");
        return (contrastRatio(dark_ink, bg) >= contrastRatio(light_ink, bg)) ? dark_ink : light_ink;
    }

    [[nodiscard]] bool operator==(const Color& o) const noexcept {
        return r == o.r && g == o.g && b == o.b && a == o.a;
    }
};

/// Single-source-of-truth derived UI interaction state bitmask (includes Dirty & FineAdjusting).
enum class ControlState : uint32_t {
    Normal        = 0,
    Hovered       = 1u << 0,
    Pressed       = 1u << 1,
    Focused       = 1u << 2,
    FocusVisible  = 1u << 3,
    Disabled      = 1u << 4,
    ReadOnly      = 1u << 5,
    Selected      = 1u << 6,
    Checked       = 1u << 7,
    Indeterminate = 1u << 8,
    Error         = 1u << 9,
    Warning       = 1u << 10,
    Loading       = 1u << 11,
    Dirty         = 1u << 12,
    FineAdjusting = 1u << 13,
    Dragging      = 1u << 14,
};

constexpr ControlState operator|(ControlState a, ControlState b) noexcept {
    return static_cast<ControlState>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
}
constexpr ControlState operator&(ControlState a, ControlState b) noexcept {
    return static_cast<ControlState>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b));
}
constexpr bool hasState(ControlState mask, ControlState flag) noexcept {
    return (static_cast<uint32_t>(mask) & static_cast<uint32_t>(flag)) != 0u;
}

enum class ValidationState : uint8_t {
    None = 0,
    Valid,
    Warning,
    Error
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
