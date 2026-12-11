#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "guik/core/irenderer.hpp"
#include "guik/render/font_manager.hpp"
#include "guik/render/svg_cache.hpp"

namespace gauderio::ui {

/// Deterministic CPU/Offscreen analytical SDF + FreeType renderer for headless CI Golden Image tests
/// and fallback software rasterization. Supports PNG export with ZERO external libpng dependency.
class OffscreenSdfRenderer final : public IRenderer {
public:
    OffscreenSdfRenderer() = default;
    ~OffscreenSdfRenderer() override { shutdown(); }

    [[nodiscard]] std::string backendName() const override { return "OffscreenSdfRenderer (CPU Analytical SDF)"; }
    bool initialize() override;
    void shutdown() override;

    SurfaceHandle createSurface(void* native_window_handle, int32_t width_px, int32_t height_px,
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

    // Inspection & Golden Image export helpers
    [[nodiscard]] const std::vector<uint8_t>* surfacePixels(SurfaceHandle surface,
                                                            int32_t& out_w, int32_t& out_h) const;
    bool saveSurfacePng(SurfaceHandle surface, std::string_view output_path) const;
    [[nodiscard]] std::vector<uint8_t> encodeSurfacePng(SurfaceHandle surface) const;
    [[nodiscard]] static std::vector<uint8_t> encodePngBytes(int32_t w, int32_t h,
                                                             std::span<const uint8_t> rgba);
    static bool writePngFile(std::string_view output_path, int32_t w, int32_t h,
                             std::span<const uint8_t> rgba);

    /// Computes normalized mean absolute difference [0..1] between two RGBA8 buffers.
    [[nodiscard]] static double compareRgbaBuffers(std::span<const uint8_t> a,
                                                   std::span<const uint8_t> b) noexcept;

    [[nodiscard]] FontManager& fontManager() noexcept { return fonts_; }

private:
    struct OffscreenSurface {
        int32_t width{0};
        int32_t height{0};
        bool transparent{false};
        std::vector<uint8_t> pixels; // RGBA8
    };

    struct CpuTexture {
        int32_t width{0};
        int32_t height{0};
        std::vector<uint8_t> pixels;
    };

    FontManager fonts_;
    SvgAssetCache svgs_;
    std::unordered_map<SurfaceHandle, OffscreenSurface> surfaces_;
    std::unordered_map<TextureHandle, CpuTexture> textures_;
    SurfaceHandle next_surface_{1};
    TextureHandle next_texture_{1};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
