#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "guik/core/theme_tokens.hpp"
#include "guik/core/types.hpp"

struct SDL_Window;

namespace gauderio::ui {

using SurfaceHandle = uint64_t;
using TextureHandle = uint64_t;

enum class LayerCachePolicy : uint8_t {
    None = 0,
    Auto,
    Static
};

enum class FontFamilyKind : uint8_t {
    UiSans = 0, // Jost
    DisplayMono // Space Mono
};

enum class TextAlignH : uint8_t {
    Left = 0,
    Center,
    Right
};

enum class TextAlignV : uint8_t {
    Top = 0,
    Middle,
    Bottom
};

enum class DrawCmdKind : uint8_t {
    RoundedBox = 0,
    Shadow,
    NeumorphicBox,
    Arc,
    Line,
    Bezier,
    HatchBox,
    Text,
    SvgIcon,
    Image,
    ColorPickerPlane,
    SplashBackdrop,
    PushClip,
    PopClip
};

struct DrawCommand {
    DrawCmdKind kind{DrawCmdKind::RoundedBox};
    RectF rect{};
    CornerRadii radii{};
    Color fill_color{Color::transparent()};
    Color border_color{Color::transparent()};
    Color secondary_color{Color::transparent()};
    float border_width{0.0f};
    float param_a{0.0f}; // blur radius / start_angle_deg / line thickness / hue / time
    float param_b{0.0f}; // sweep_angle_deg / inset_flag / mode / pattern_id
    Vec2F p0{};
    Vec2F p1{};
    Vec2F p2{};
    Vec2F p3{};
    // Text / Icon / Image payload
    std::string text_or_asset;
    FontFamilyKind font_family{FontFamilyKind::UiSans};
    float font_size{13.0f};
    int font_weight{400};
    TextAlignH align_h{TextAlignH::Left};
    TextAlignV align_v{TextAlignV::Middle};
    TextureHandle texture{0};
    RectF uv_rect{0.0f, 0.0f, 1.0f, 1.0f};
    bool is_light_theme{false};
};

/// Platform-agnostic DrawList produced by the Widget tree and consumed by any IRenderer
/// (D3D11 GPU, Metal, OpenGL 3.3, or headless OffscreenSdfRenderer).
class DrawList {
public:
    void clear() noexcept {
        commands_.clear();
        overlay_commands_.clear();
        damage_rects_.clear();
        opacity_stack_.clear();
        offset_stack_.clear();
        current_opacity_ = 1.0f;
        current_offset_ = {};
        overlay_depth_ = 0;
    }

    /// Routes subsequent draw commands into the deferred top-layer overlay pass
    /// (flushed after the entire widget tree so DropdownLists/popovers never get
    /// occluded by sibling widgets rendered after them!).
    void beginOverlay() noexcept { ++overlay_depth_; }
    void endOverlay() noexcept { if (overlay_depth_ > 0) --overlay_depth_; }
    void flushOverlays() {
        if (overlay_commands_.empty()) return;
        commands_.reserve(commands_.size() + overlay_commands_.size());
        for (auto& cmd : overlay_commands_) {
            commands_.push_back(std::move(cmd));
        }
        overlay_commands_.clear();
    }

    void addDamageRect(RectF r) {
        if (!r.empty()) damage_rects_.push_back(r);
    }

    void pushClip(RectF rect) {
        DrawCommand cmd{};
        cmd.kind = DrawCmdKind::PushClip;
        cmd.rect = rect;
        push(std::move(cmd));
    }

    void popClip() {
        DrawCommand cmd{};
        cmd.kind = DrawCmdKind::PopClip;
        push(std::move(cmd));
    }

    /// Multiplies subsequent draw command alpha by clamped [0, 1] opacity until popOpacity().
    void pushOpacity(float opacity) {
        opacity_stack_.push_back(current_opacity_);
        current_opacity_ = current_opacity_ * std::clamp(opacity, 0.0f, 1.0f);
    }

    void popOpacity() noexcept {
        if (!opacity_stack_.empty()) {
            current_opacity_ = opacity_stack_.back();
            opacity_stack_.pop_back();
        } else {
            current_opacity_ = 1.0f;
        }
    }

    /// Translates subsequent draw commands (including deferred overlays and clips) until popOffset().
    void pushOffset(Vec2F offset) {
        offset_stack_.push_back(current_offset_);
        current_offset_.x += offset.x;
        current_offset_.y += offset.y;
    }

    void popOffset() noexcept {
        if (!offset_stack_.empty()) {
            current_offset_ = offset_stack_.back();
            offset_stack_.pop_back();
        } else {
            current_offset_ = {};
        }
    }

    void drawRoundedRect(RectF rect, CornerRadii radii, Color fill, Color border = Color::transparent(),
                         float border_w = 0.0f) {
        DrawCommand cmd{};
        cmd.kind = DrawCmdKind::RoundedBox;
        cmd.rect = rect;
        cmd.radii = radii;
        cmd.fill_color = fill;
        cmd.border_color = border;
        cmd.border_width = border_w;
        push(std::move(cmd));
    }

    void drawRoundedRect(RectF rect, float radius, Color fill, Color border = Color::transparent(),
                         float border_w = 0.0f) {
        drawRoundedRect(rect, CornerRadii::all(radius), fill, border, border_w);
    }

    /// RoundedBox with an analytically SDF-clipped bottom (or top) accent bar that follows
    /// any corner radius smoothly with zero protrusion and zero gap!
    void drawRoundedRectWithAccentBar(RectF rect, CornerRadii radii, Color fill,
                                      Color accent_bar_color, float bottom_bar_h,
                                      float top_bar_h = 0.0f,
                                      Color border = Color::transparent(), float border_w = 0.0f) {
        DrawCommand cmd{};
        cmd.kind = DrawCmdKind::RoundedBox;
        cmd.rect = rect;
        cmd.radii = radii;
        cmd.fill_color = fill;
        cmd.border_color = border;
        cmd.border_width = border_w;
        cmd.secondary_color = accent_bar_color;
        cmd.param_a = bottom_bar_h;
        cmd.param_b = top_bar_h;
        push(std::move(cmd));
    }

    void drawCircle(Vec2F center, float radius, Color fill, Color border = Color::transparent(),
                    float border_w = 0.0f) {
        drawRoundedRect({center.x - radius, center.y - radius, radius * 2.0f, radius * 2.0f},
                        CornerRadii::all(radius), fill, border, border_w);
    }

    void drawShadow(RectF rect, CornerRadii radii, float blur_radius, Vec2F offset, Color shadow_col) {
        DrawCommand cmd{};
        cmd.kind = DrawCmdKind::Shadow;
        cmd.rect = {rect.x + offset.x, rect.y + offset.y, rect.w, rect.h};
        cmd.radii = radii;
        cmd.fill_color = shadow_col;
        cmd.param_a = blur_radius;
        push(std::move(cmd));
    }

    void drawNeumorphicBox(RectF rect, CornerRadii radii, Color surface, Color highlight, Color shadow,
                           float depth, bool inset = false) {
        DrawCommand cmd{};
        cmd.kind = DrawCmdKind::NeumorphicBox;
        cmd.rect = rect;
        cmd.radii = radii;
        cmd.fill_color = surface;
        cmd.border_color = highlight;
        cmd.secondary_color = shadow;
        cmd.param_a = depth;
        cmd.param_b = inset ? 1.0f : 0.0f;
        push(std::move(cmd));
    }

    void drawArc(Vec2F center, float radius, float thickness, float start_deg, float sweep_deg, Color col) {
        DrawCommand cmd{};
        cmd.kind = DrawCmdKind::Arc;
        cmd.rect = {center.x - radius, center.y - radius, radius * 2.0f, radius * 2.0f};
        cmd.fill_color = col;
        cmd.border_width = thickness;
        cmd.param_a = start_deg;
        cmd.param_b = sweep_deg;
        push(std::move(cmd));
    }

    void drawLine(Vec2F a, Vec2F b, float thickness, Color col) {
        DrawCommand cmd{};
        cmd.kind = DrawCmdKind::Line;
        cmd.p0 = a;
        cmd.p1 = b;
        cmd.border_width = thickness;
        cmd.fill_color = col;
        push(std::move(cmd));
    }

    void drawBezier(Vec2F p0, Vec2F p1, Vec2F p2, Vec2F p3, float thickness, Color col) {
        DrawCommand cmd{};
        cmd.kind = DrawCmdKind::Bezier;
        cmd.p0 = p0;
        cmd.p1 = p1;
        cmd.p2 = p2;
        cmd.p3 = p3;
        cmd.border_width = thickness;
        cmd.fill_color = col;
        push(std::move(cmd));
    }

    void drawDiagonalHatch(RectF rect, float radius, Color bg, Color stripe_col, Color border_col) {
        DrawCommand cmd{};
        cmd.kind = DrawCmdKind::HatchBox;
        cmd.rect = rect;
        cmd.radii = CornerRadii::all(radius);
        cmd.fill_color = bg;
        cmd.secondary_color = stripe_col;
        cmd.border_color = border_col;
        cmd.border_width = 1.0f;
        push(std::move(cmd));
    }

    void drawText(RectF bounds, std::string text, Color col, float font_size = 13.0f,
                  FontFamilyKind family = FontFamilyKind::UiSans, int weight = 400,
                  TextAlignH ah = TextAlignH::Left, TextAlignV av = TextAlignV::Middle) {
        DrawCommand cmd{};
        cmd.kind = DrawCmdKind::Text;
        cmd.rect = bounds;
        cmd.fill_color = col;
        cmd.text_or_asset = std::move(text);
        cmd.font_family = family;
        cmd.font_size = font_size;
        cmd.font_weight = weight;
        cmd.align_h = ah;
        cmd.align_v = av;
        push(std::move(cmd));
    }

    void drawSvgIcon(RectF bounds, std::string svg_name_or_path, Color tint) {
        DrawCommand cmd{};
        cmd.kind = DrawCmdKind::SvgIcon;
        cmd.rect = bounds;
        cmd.text_or_asset = std::move(svg_name_or_path);
        cmd.fill_color = tint;
        push(std::move(cmd));
    }

    void drawImage(RectF bounds, TextureHandle tex, float radius = 0.0f,
                   RectF uv = {0.0f, 0.0f, 1.0f, 1.0f}, Color tint = Color::white()) {
        DrawCommand cmd{};
        cmd.kind = DrawCmdKind::Image;
        cmd.rect = bounds;
        cmd.radii = CornerRadii::all(radius);
        cmd.texture = tex;
        cmd.uv_rect = uv;
        cmd.fill_color = tint;
        push(std::move(cmd));
    }

    void drawColorPickerPlane(RectF rect, int mode, float hue_deg, Color base_color, float radius = 0.0f) {
        DrawCommand cmd{};
        cmd.kind = DrawCmdKind::ColorPickerPlane;
        cmd.rect = rect;
        cmd.radii = CornerRadii::all(radius);
        cmd.param_a = hue_deg;
        cmd.param_b = static_cast<float>(mode);
        cmd.fill_color = base_color;
        push(std::move(cmd));
    }

    void drawSplashBackdrop(RectF rect, CornerRadii radii, Color accent_srgb,
                            SplashBackdropPattern pattern, float time_sec, bool is_light_theme) {
        DrawCommand cmd{};
        cmd.kind = DrawCmdKind::SplashBackdrop;
        cmd.rect = rect;
        cmd.radii = radii;
        cmd.fill_color = accent_srgb;
        cmd.param_a = time_sec;
        cmd.param_b = static_cast<float>(static_cast<uint8_t>(pattern));
        cmd.is_light_theme = is_light_theme;
        push(std::move(cmd));
    }

    [[nodiscard]] const std::vector<DrawCommand>& commands() const noexcept { return commands_; }
    [[nodiscard]] const std::vector<RectF>& damageRects() const noexcept { return damage_rects_; }
    [[nodiscard]] size_t size() const noexcept { return commands_.size(); }
    [[nodiscard]] size_t opacityDepth() const noexcept { return opacity_stack_.size(); }
    [[nodiscard]] size_t offsetDepth() const noexcept { return offset_stack_.size(); }

private:
    void push(DrawCommand&& cmd) {
        if (cmd.kind != DrawCmdKind::PopClip) {
            if (current_offset_.x != 0.0f || current_offset_.y != 0.0f) {
                if (cmd.kind == DrawCmdKind::Line) {
                    cmd.p0.x += current_offset_.x;
                    cmd.p0.y += current_offset_.y;
                    cmd.p1.x += current_offset_.x;
                    cmd.p1.y += current_offset_.y;
                } else if (cmd.kind == DrawCmdKind::Bezier) {
                    cmd.p0.x += current_offset_.x;
                    cmd.p0.y += current_offset_.y;
                    cmd.p1.x += current_offset_.x;
                    cmd.p1.y += current_offset_.y;
                    cmd.p2.x += current_offset_.x;
                    cmd.p2.y += current_offset_.y;
                    cmd.p3.x += current_offset_.x;
                    cmd.p3.y += current_offset_.y;
                } else {
                    cmd.rect.x += current_offset_.x;
                    cmd.rect.y += current_offset_.y;
                }
            }
            if (current_opacity_ < 0.9999f) {
                cmd.fill_color = cmd.fill_color.withAlpha(cmd.fill_color.a * current_opacity_);
                cmd.border_color = cmd.border_color.withAlpha(cmd.border_color.a * current_opacity_);
                cmd.secondary_color = cmd.secondary_color.withAlpha(cmd.secondary_color.a * current_opacity_);
            }
        }
        if (overlay_depth_ > 0) overlay_commands_.push_back(std::move(cmd));
        else commands_.push_back(std::move(cmd));
    }

    std::vector<DrawCommand> commands_;
    std::vector<DrawCommand> overlay_commands_;
    std::vector<RectF> damage_rects_;
    std::vector<float> opacity_stack_;
    std::vector<Vec2F> offset_stack_;
    float current_opacity_{1.0f};
    Vec2F current_offset_{};
    int overlay_depth_{0};
};

struct FrameStats {
    double gpu_time_ms{0.0};
    double cpu_encode_ms{0.0};
    uint32_t draw_calls{0};
    uint32_t sdf_primitives{0};
    uint32_t glyph_quads{0};
    uint32_t damage_rects_count{0};
};

/// Abstract Rendering Hardware Interface (decouples guik_core from D3D11 / Metal / GL3.3 / Offscreen).
class IRenderer {
public:
    virtual ~IRenderer() = default;

    [[nodiscard]] virtual std::string backendName() const = 0;
    virtual bool initialize() = 0;
    virtual void shutdown() = 0;

    /// Multi-window surface management sharing one GPU device + glyph/SVG/image atlases.
    virtual SurfaceHandle createSurface(void* native_window_handle, int32_t width_px, int32_t height_px,
                                        bool transparent = false) = 0;
    /// Optional SDL-aware surface creation (passes both SDL_Window* and native handle; defaults to createSurface).
    virtual SurfaceHandle createWindowSurface(SDL_Window* /*sdl_window*/, void* native_window_handle,
                                              int32_t width_px, int32_t height_px,
                                              bool transparent = false) {
        return createSurface(native_window_handle, width_px, height_px, transparent);
    }
    virtual void resizeSurface(SurfaceHandle surface, int32_t width_px, int32_t height_px) = 0;
    virtual void destroySurface(SurfaceHandle surface) = 0;

    /// Texture creation for ImageViewport tiles, thumbnails, and spectrogram LUTs.
    virtual TextureHandle createTextureRgba8(int32_t width, int32_t height,
                                             std::span<const uint8_t> rgba_pixels) = 0;
    virtual void updateTextureRgba8(TextureHandle handle, int32_t x, int32_t y, int32_t w, int32_t h,
                                    std::span<const uint8_t> rgba_pixels) = 0;
    virtual void destroyTexture(TextureHandle handle) = 0;

    /// Text measurement using the shared FreeType + HarfBuzz FontManager.
    [[nodiscard]] virtual Vec2F measureText(std::string_view text, FontFamilyKind family,
                                            float font_size_dp, int weight = 400) = 0;

    /// Renders a complete DrawList to the target window surface and presents (or writes offscreen buffer).
    virtual FrameStats renderFrame(SurfaceHandle surface, const DrawList& draw_list,
                                   Color clear_color, float dpi_scale) = 0;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
