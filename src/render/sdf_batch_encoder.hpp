#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "guik/core/irenderer.hpp"
#include "guik/render/font_manager.hpp"

namespace gauderio::ui::detail {

struct SdfVertex {
    float x, y;
    float u, v;
    float rx, ry, rw, rh;
    float rtl, rtr, rbr, rbl;
    float fr, fg, fb, fa;
    float br, bg, bb, ba;
    float sr, sg, sb, sa;
    float p0, p1, p2, p3;
};

struct SdfFrameCB {
    float vp_w;
    float vp_h;
    float pad0;
    float pad1;
};

struct SdfScissorRect {
    int32_t left{0};
    int32_t top{0};
    int32_t right{0};
    int32_t bottom{0};

    [[nodiscard]] bool operator==(const SdfScissorRect&) const noexcept = default;
};

struct SdfBatch {
    uint32_t start_vertex{0};
    uint32_t vertex_count{0};
    uint64_t tex_key{0};
    SdfScissorRect scissor{};
};

/// Resolves platform GPU texture keys (0 = untextured SDF primitive) during DrawList batching.
class ISdfTextureBinder {
public:
    virtual ~ISdfTextureBinder() = default;
    [[nodiscard]] virtual uint64_t glyphAtlasKey() const = 0;
    [[nodiscard]] virtual uint64_t resolveSvgIconKey(std::string_view asset, int32_t size_px) = 0;
    [[nodiscard]] virtual uint64_t resolveUserTextureKey(TextureHandle handle) const = 0;
};

/// Encodes a platform-agnostic DrawList into GPU SdfVertex quads, scissor batches, and FrameStats.
void encodeSdfDrawList(const DrawList& draw_list, int32_t surface_w, int32_t surface_h,
                       float dpi_scale, FontManager& fonts, ISdfTextureBinder& tex_binder,
                       std::vector<SdfVertex>& out_verts, std::vector<SdfBatch>& out_batches,
                       FrameStats& out_stats);

} // namespace gauderio::ui::detail
