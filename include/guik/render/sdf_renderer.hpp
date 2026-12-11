#pragma once

#include <memory>
#include <string>

#include "guik/core/irenderer.hpp"
#include "guik/render/font_manager.hpp"
#include "guik/render/svg_cache.hpp"

namespace gauderio::ui {

/// Multi-window GPU SDF Renderer (Native Direct3D 11 FL 10_0+ / WARP on Windows;
/// clean IRenderer interface for Metal on macOS & OpenGL 3.3 on Linux).
/// Shares ONE GPU device and ONE GlyphAtlas / SvgAssetCache across all windows!
class GpuSdfRenderer final : public IRenderer {
public:
    GpuSdfRenderer();
    ~GpuSdfRenderer() override;

    [[nodiscard]] std::string backendName() const override;
    bool initialize() override;
    void shutdown() override;

    SurfaceHandle createSurface(void* native_window_handle, int32_t width_px, int32_t height_px,
                                bool transparent = false) override;
    SurfaceHandle createWindowSurface(SDL_Window* sdl_window, void* native_window_handle,
                                      int32_t width_px, int32_t height_px,
                                      bool transparent = false) override;
    void resizeSurface(SurfaceHandle surface, int32_t width_px, int32_t height_px) override;
    void destroySurface(SurfaceHandle surface) override;

    TextureHandle createTextureRgba8(int32_t width, int32_t height,
                                     std::span<const uint8_t> rgba_pixels) override;
    void updateTextureRgba8(TextureHandle handle, int32_t x, int32_t y, int32_t w, int32_t h,
                            std::span<const uint8_t> rgba_pixels) override;
    void destroyTexture(TextureHandle handle) override;

    [[nodiscard]] Vec2F measureText(std::string_view text, FontFamilyKind family,
                                    float font_size_dp, int weight = 400) override;

    FrameStats renderFrame(SurfaceHandle surface, const DrawList& draw_list,
                           Color clear_color, float dpi_scale) override;

    [[nodiscard]] bool isUsingHardwareAdapter() const noexcept;
    [[nodiscard]] std::string adapterDescription() const;

    /// Reads back an offscreen GPU render target surface to CPU RGBA8 pixels (for GPU Golden Image tests).
    bool readbackOffscreenRgba(SurfaceHandle surface, std::vector<uint8_t>& out_rgba,
                               int32_t& out_w, int32_t& out_h) const;
    bool saveOffscreenPng(SurfaceHandle surface, std::string_view output_path) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/// Factory choosing the native GPU SDF renderer when available, or OffscreenSdfRenderer if headless.
[[nodiscard]] std::unique_ptr<IRenderer> createDefaultRenderer(bool headless = false);

} // namespace gauderio::ui

namespace guik = gauderio::ui;
