#include "sdf_batch_encoder.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "guik/render/offscreen_renderer.hpp"
#include "guik/render/sdf_renderer.hpp"

namespace gauderio::ui {

namespace detail {

void encodeSdfDrawList(const DrawList& draw_list, int32_t surface_w, int32_t surface_h,
                       float dpi_scale, FontManager& fonts, ISdfTextureBinder& tex_binder,
                       std::vector<SdfVertex>& out_verts, std::vector<SdfBatch>& out_batches,
                       FrameStats& out_stats) {
    const auto t0 = std::chrono::steady_clock::now();
    const float sc = std::max(0.5f, dpi_scale);
    std::vector<SdfScissorRect> scissors;
    bool retry_for_atlas_reset = false;
    int encode_passes = 0;

encode_again:
    ++encode_passes;
    retry_for_atlas_reset = false;
    out_verts.clear();
    out_batches.clear();
    out_verts.reserve(draw_list.size() * 6);
    out_stats.sdf_primitives = 0;
    out_stats.glyph_quads = 0;
    const uint64_t start_atlas_epoch = fonts.atlasEpoch();
    scissors.clear();
    scissors.push_back({0, 0, std::max(1, surface_w), std::max(1, surface_h)});

    auto ensureBatch = [&](uint64_t tex_key) {
        const SdfScissorRect sc_rect = scissors.back();
        if (out_batches.empty() || out_batches.back().tex_key != tex_key ||
            !(out_batches.back().scissor == sc_rect)) {
            out_batches.push_back({static_cast<uint32_t>(out_verts.size()), 0, tex_key, sc_rect});
        }
    };

    auto pushQuad = [&](RectF quad, RectF uv, RectF sdf_rect, CornerRadii rad,
                        Color fill, Color bdr, Color sec, float kind, float bw, float pa, float pb,
                        uint64_t tex_key) {
        ensureBatch(tex_key);
        auto mk = [&](float px, float py, float tu, float tv) -> SdfVertex {
            return {px, py, tu, tv,
                    sdf_rect.x, sdf_rect.y, sdf_rect.w, sdf_rect.h,
                    rad.tl, rad.tr, rad.br, rad.bl,
                    fill.r, fill.g, fill.b, fill.a,
                    bdr.r, bdr.g, bdr.b, bdr.a,
                    sec.r, sec.g, sec.b, sec.a,
                    kind, bw, pa, pb};
        };
        const SdfVertex v0 = mk(quad.x, quad.y, uv.x, uv.y);
        const SdfVertex v1 = mk(quad.right(), quad.y, uv.right(), uv.y);
        const SdfVertex v2 = mk(quad.right(), quad.bottom(), uv.right(), uv.bottom());
        const SdfVertex v3 = mk(quad.x, quad.bottom(), uv.x, uv.bottom());
        out_verts.push_back(v0);
        out_verts.push_back(v1);
        out_verts.push_back(v2);
        out_verts.push_back(v0);
        out_verts.push_back(v2);
        out_verts.push_back(v3);
        out_batches.back().vertex_count += 6;
    };

    auto pushSegment = [&](Vec2F a, Vec2F b, float hw, Color col) {
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float len = std::sqrt(dx * dx + dy * dy);
        if (len <= 0.05f) return;
        const float pad = hw + 2.0f;
        const float tx = dx / len * pad;
        const float ty = dy / len * pad;
        const float nx = -dy / len * pad;
        const float ny = dx / len * pad;
        ensureBatch(0);
        auto mk = [&](float px, float py) -> SdfVertex {
            return {px, py, 0, 0, a.x, a.y, b.x, b.y, 0, 0, 0, 0,
                    col.r, col.g, col.b, col.a,
                    0, 0, 0, 0, 0, 0, 0, 0,
                    8.0f, hw, 0.0f, 0.0f};
        };
        const SdfVertex v0 = mk(a.x - tx + nx, a.y - ty + ny);
        const SdfVertex v1 = mk(b.x + tx + nx, b.y + ty + ny);
        const SdfVertex v2 = mk(b.x + tx - nx, b.y + ty - ny);
        const SdfVertex v3 = mk(a.x - tx - nx, a.y - ty - ny);
        out_verts.push_back(v0);
        out_verts.push_back(v1);
        out_verts.push_back(v2);
        out_verts.push_back(v0);
        out_verts.push_back(v2);
        out_verts.push_back(v3);
        out_batches.back().vertex_count += 6;
    };

    for (const auto& cmd : draw_list.commands()) {
        if (cmd.kind == DrawCmdKind::PushClip) {
            const SdfScissorRect prev = scissors.back();
            SdfScissorRect next{
                std::max<int32_t>(prev.left, static_cast<int32_t>(std::floor(cmd.rect.x * sc))),
                std::max<int32_t>(prev.top, static_cast<int32_t>(std::floor(cmd.rect.y * sc))),
                std::min<int32_t>(prev.right, static_cast<int32_t>(std::ceil(cmd.rect.right() * sc))),
                std::min<int32_t>(prev.bottom, static_cast<int32_t>(std::ceil(cmd.rect.bottom() * sc))),
            };
            if (next.right < next.left) next.right = next.left;
            if (next.bottom < next.top) next.bottom = next.top;
            scissors.push_back(next);
            continue;
        }
        if (cmd.kind == DrawCmdKind::PopClip) {
            if (scissors.size() > 1) scissors.pop_back();
            continue;
        }

        const RectF rect{cmd.rect.x * sc, cmd.rect.y * sc, cmd.rect.w * sc, cmd.rect.h * sc};
        const CornerRadii radii{cmd.radii.tl * sc, cmd.radii.tr * sc, cmd.radii.br * sc, cmd.radii.bl * sc};

        switch (cmd.kind) {
            case DrawCmdKind::RoundedBox:
                ++out_stats.sdf_primitives;
                pushQuad(rect.expanded(1.0f), {0, 0, 1, 1}, rect, radii, cmd.fill_color,
                         cmd.border_color, cmd.secondary_color, 0.0f, cmd.border_width * sc,
                         cmd.param_a * sc, cmd.param_b * sc, 0);
                break;
            case DrawCmdKind::HatchBox:
                ++out_stats.sdf_primitives;
                pushQuad(rect.expanded(1.0f), {0, 0, 1, 1}, rect, radii, cmd.fill_color,
                         cmd.border_color, cmd.secondary_color, 3.0f, cmd.border_width * sc, 0, 0, 0);
                break;
            case DrawCmdKind::Shadow: {
                ++out_stats.sdf_primitives;
                const float blur = std::max(1.0f, cmd.param_a * sc);
                pushQuad(rect.expanded(blur * 2.2f), {0, 0, 1, 1}, rect, radii, cmd.fill_color,
                         Color::transparent(), Color::transparent(), 1.0f, 0.0f, blur, 0, 0);
                break;
            }
            case DrawCmdKind::NeumorphicBox:
                ++out_stats.sdf_primitives;
                pushQuad(rect.expanded(1.0f), {0, 0, 1, 1}, rect, radii, cmd.fill_color,
                         cmd.border_color, cmd.secondary_color, 0.0f, 1.0f, 0, 0, 0);
                break;
            case DrawCmdKind::Arc:
                ++out_stats.sdf_primitives;
                pushQuad(rect.expanded(cmd.border_width * sc + 2.0f), {0, 0, 1, 1}, rect, radii,
                         cmd.fill_color, Color::transparent(), Color::transparent(),
                         2.0f, std::max(1.0f, cmd.border_width * sc), cmd.param_a, cmd.param_b, 0);
                break;
            case DrawCmdKind::Line: {
                ++out_stats.sdf_primitives;
                const Vec2F a{cmd.p0.x * sc, cmd.p0.y * sc};
                const Vec2F b{cmd.p1.x * sc, cmd.p1.y * sc};
                const float hw = std::max(0.5f, cmd.border_width * sc * 0.5f);
                pushSegment(a, b, hw, cmd.fill_color);
                break;
            }
            case DrawCmdKind::Bezier: {
                ++out_stats.sdf_primitives;
                constexpr int kSegs = 36;
                auto evalB = [&](float t) -> Vec2F {
                    const float u = 1.0f - t;
                    return {(u * u * u * cmd.p0.x + 3 * u * u * t * cmd.p1.x +
                             3 * u * t * t * cmd.p2.x + t * t * t * cmd.p3.x) * sc,
                            (u * u * u * cmd.p0.y + 3 * u * u * t * cmd.p1.y +
                             3 * u * t * t * cmd.p2.y + t * t * t * cmd.p3.y) * sc};
                };
                const float hw = std::max(0.5f, cmd.border_width * sc * 0.5f);
                Vec2F prev = evalB(0.0f);
                for (int s = 1; s <= kSegs; ++s) {
                    Vec2F curr = evalB(static_cast<float>(s) / kSegs);
                    pushSegment(prev, curr, hw, cmd.fill_color);
                    prev = curr;
                }
                break;
            }
            case DrawCmdKind::ColorPickerPlane:
                ++out_stats.sdf_primitives;
                pushQuad(rect.expanded(1.0f), {0, 0, 1, 1}, rect, radii, cmd.fill_color, Color::transparent(),
                         Color::transparent(), 4.0f, 0, cmd.param_a, cmd.param_b, 0);
                break;
            case DrawCmdKind::SplashBackdrop: {
                ++out_stats.sdf_primitives;
                const auto pal = deriveSplashPalette(
                    cmd.fill_color, static_cast<SplashBackdropPattern>(static_cast<uint8_t>(cmd.param_b)),
                    cmd.is_light_theme);
                const float alpha = (cmd.is_light_theme ? 0.62f : 1.0f) * cmd.fill_color.a;
                const Color c_pri = Color::fromLinear(pal.primary).withAlpha(alpha);
                const Color c_ha = Color::fromLinear(pal.harmonic_a);
                const Color c_hb = Color::fromLinear(pal.harmonic_b);
                const float pat_id = static_cast<float>(std::max(0, static_cast<int>(pal.pattern) - 1));
                pushQuad(rect, {0, 0, 1, 1}, rect, radii, c_pri, c_ha, c_hb,
                         7.0f, 0.0f, cmd.param_a, pat_id, 0);
                break;
            }
            case DrawCmdKind::Text: {
                if (!fonts.isReady() || cmd.text_or_asset.empty()) break;
                const float px_size = cmd.font_size * sc;
                const auto run = fonts.shapeText(cmd.text_or_asset, cmd.font_family, px_size, cmd.font_weight);
                float pen_x = rect.x;
                if (cmd.align_h == TextAlignH::Center) pen_x = rect.x + (rect.w - run.total_width) * 0.5f;
                else if (cmd.align_h == TextAlignH::Right) pen_x = rect.right() - run.total_width;
                float baseline_y = rect.y + run.ascent;
                if (cmd.align_v == TextAlignV::Middle) baseline_y = rect.y + (rect.h + run.ascent - run.descent) * 0.5f;
                else if (cmd.align_v == TextAlignV::Bottom) baseline_y = rect.bottom() - run.descent;

                const float inv_at = 1.0f / static_cast<float>(FontManager::kAtlasSize);
                const uint64_t atlas_key = tex_binder.glyphAtlasKey();
                for (const auto& sg : run.glyphs) {
                    const auto* ag = fonts.getOrRasterizeGlyphByFace(
                        sg.face_idx, static_cast<int32_t>(std::round(px_size)), sg.glyph_id);
                    if (fonts.atlasEpoch() != start_atlas_epoch && encode_passes < 2) {
                        retry_for_atlas_reset = true;
                        break;
                    }
                    if (ag && ag->width > 0 && ag->height > 0) {
                        ++out_stats.glyph_quads;
                        const RectF gq{
                            std::round(pen_x + sg.x_offset) + static_cast<float>(ag->bearing_x),
                            std::round(baseline_y - sg.y_offset) - static_cast<float>(ag->bearing_y),
                            static_cast<float>(ag->width),
                            static_cast<float>(ag->height),
                        };
                        const RectF guv{
                            ag->atlas_x * inv_at, ag->atlas_y * inv_at,
                            ag->width * inv_at, ag->height * inv_at
                        };
                        pushQuad(gq, guv, gq, {}, cmd.fill_color, Color::transparent(),
                                 Color::transparent(), 5.0f, 0, 0, 0, atlas_key);
                    }
                    pen_x += sg.x_advance;
                }
                break;
            }
            case DrawCmdKind::SvgIcon: {
                const int32_t sz = std::max(8, static_cast<int32_t>(std::round(std::min(rect.w, rect.h))));
                const uint64_t tex_key = tex_binder.resolveSvgIconKey(cmd.text_or_asset, sz);
                if (tex_key != 0) {
                    const RectF ir{rect.x + (rect.w - sz) * 0.5f, rect.y + (rect.h - sz) * 0.5f,
                                   static_cast<float>(sz), static_cast<float>(sz)};
                    pushQuad(ir, {0, 0, 1, 1}, ir, {}, cmd.fill_color, Color::transparent(),
                             Color::transparent(), 6.0f, 0, 0, 0, tex_key);
                }
                break;
            }
            case DrawCmdKind::Image: {
                const uint64_t tex_key = tex_binder.resolveUserTextureKey(cmd.texture);
                if (tex_key != 0) {
                    pushQuad(rect, cmd.uv_rect, rect, radii, cmd.fill_color, Color::transparent(),
                             Color::transparent(), 6.0f, 0, 0, 0, tex_key);
                }
                break;
            }
            default:
                break;
        }
        if (retry_for_atlas_reset) {
            goto encode_again;
        }
    }

    const auto t_enc = std::chrono::steady_clock::now();
    out_stats.cpu_encode_ms = std::chrono::duration<double, std::milli>(t_enc - t0).count();
}

} // namespace detail

std::unique_ptr<IRenderer> createDefaultRenderer(bool headless) {
    if (headless) return std::make_unique<OffscreenSdfRenderer>();
    auto gpu = std::make_unique<GpuSdfRenderer>();
    if (gpu->initialize()) return gpu;
    return std::make_unique<OffscreenSdfRenderer>();
}

} // namespace gauderio::ui
