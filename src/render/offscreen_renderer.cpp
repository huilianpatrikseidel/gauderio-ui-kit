#include "guik/render/offscreen_renderer.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>

namespace gauderio::ui {

namespace {

inline float smoothstep(float e0, float e1, float x) noexcept {
    const float t = std::clamp((x - e0) / std::max(1e-6f, e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float sdRoundedBox(Vec2F p, Vec2F half_sz, CornerRadii r) noexcept {
    const float rx = (p.x > 0.0f) ? ((p.y > 0.0f) ? r.br : r.tr)
                                  : ((p.y > 0.0f) ? r.bl : r.tl);
    const float rad = std::clamp(rx, 0.0f, std::min(half_sz.x, half_sz.y));
    const float qx = std::abs(p.x) - half_sz.x + rad;
    const float qy = std::abs(p.y) - half_sz.y + rad;
    const float out_len = std::sqrt(std::max(qx, 0.0f) * std::max(qx, 0.0f) +
                                    std::max(qy, 0.0f) * std::max(qy, 0.0f));
    return std::min(std::max(qx, qy), 0.0f) + out_len - rad;
}

inline float sdSegment(Vec2F p, Vec2F a, Vec2F b) noexcept {
    const Vec2F pa = p - a;
    const Vec2F ba = b - a;
    const float denom = ba.x * ba.x + ba.y * ba.y;
    const float h = (denom > 1e-6f) ? std::clamp((pa.x * ba.x + pa.y * ba.y) / denom, 0.0f, 1.0f) : 0.0f;
    const float dx = pa.x - ba.x * h;
    const float dy = pa.y - ba.y * h;
    return std::sqrt(dx * dx + dy * dy);
}

inline void blendPixel(uint8_t* dst, Color src, float coverage) noexcept {
    const float a = std::clamp(src.a * coverage, 0.0f, 1.0f);
    if (a <= 1e-4f) return;
    const float dr = dst[0] / 255.0f;
    const float dg = dst[1] / 255.0f;
    const float db = dst[2] / 255.0f;
    const float da = dst[3] / 255.0f;

    const float out_a = a + da * (1.0f - a);
    const float inv_a = (out_a > 1e-5f) ? (1.0f / out_a) : 0.0f;
    const float or_ = (src.r * a + dr * da * (1.0f - a)) * inv_a;
    const float og_ = (src.g * a + dg * da * (1.0f - a)) * inv_a;
    const float ob_ = (src.b * a + db * da * (1.0f - a)) * inv_a;

    dst[0] = static_cast<uint8_t>(std::round(std::clamp(or_, 0.0f, 1.0f) * 255.0f));
    dst[1] = static_cast<uint8_t>(std::round(std::clamp(og_, 0.0f, 1.0f) * 255.0f));
    dst[2] = static_cast<uint8_t>(std::round(std::clamp(ob_, 0.0f, 1.0f) * 255.0f));
    dst[3] = static_cast<uint8_t>(std::round(std::clamp(out_a, 0.0f, 1.0f) * 255.0f));
}

Color hsvToSrgb(float h_deg, float s, float v) noexcept {
    const float h = std::fmod(std::max(0.0f, h_deg), 360.0f) / 60.0f;
    const float c = v * s;
    const float x = c * (1.0f - std::abs(std::fmod(h, 2.0f) - 1.0f));
    const float m = v - c;
    float r = 0, g = 0, b = 0;
    if (h < 1) { r = c; g = x; }
    else if (h < 2) { r = x; g = c; }
    else if (h < 3) { g = c; b = x; }
    else if (h < 4) { g = x; b = c; }
    else if (h < 5) { r = x; b = c; }
    else { r = c; b = x; }
    return {r + m, g + m, b + m, 1.0f};
}

// Minimal dependency-free standard PNG writer (uncompressed zlib stored blocks + CRC32 + Adler32)
uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t len) noexcept {
    crc = ~crc;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

void writeBe32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(v & 0xFF));
}

void writePngChunk(std::vector<uint8_t>& out, const char type[4], const std::vector<uint8_t>& payload) {
    writeBe32(out, static_cast<uint32_t>(payload.size()));
    const size_t type_start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), payload.begin(), payload.end());
    const uint32_t crc = crc32Update(0, out.data() + type_start, 4 + payload.size());
    writeBe32(out, crc);
}

std::vector<uint8_t> encodeRgbaPng(int32_t w, int32_t h, std::span<const uint8_t> rgba) {
    if (w <= 0 || h <= 0 || rgba.size() < static_cast<size_t>(w) * h * 4) return {};
    std::vector<uint8_t> png = {137, 80, 78, 71, 13, 10, 26, 10};

    std::vector<uint8_t> ihdr;
    writeBe32(ihdr, static_cast<uint32_t>(w));
    writeBe32(ihdr, static_cast<uint32_t>(h));
    ihdr.push_back(8); // 8-bit depth
    ihdr.push_back(6); // RGBA
    ihdr.push_back(0); // deflate
    ihdr.push_back(0); // filter
    ihdr.push_back(0); // non-interlaced
    writePngChunk(png, "IHDR", ihdr);

    // Raw scanlines with filter byte 0
    std::vector<uint8_t> raw;
    raw.reserve(static_cast<size_t>(h) * (1 + static_cast<size_t>(w) * 4));
    for (int32_t y = 0; y < h; ++y) {
        raw.push_back(0);
        const uint8_t* row = rgba.data() + static_cast<size_t>(y) * w * 4;
        raw.insert(raw.end(), row, row + static_cast<size_t>(w) * 4);
    }

    // Wrap raw scanlines in valid zlib stored blocks
    std::vector<uint8_t> zdata;
    zdata.push_back(0x78);
    zdata.push_back(0x01);
    uint32_t s1 = 1, s2 = 0;
    for (uint8_t b : raw) {
        s1 = (s1 + b) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }
    size_t pos = 0;
    while (pos < raw.size()) {
        const uint16_t chunk = static_cast<uint16_t>(std::min<size_t>(65535u, raw.size() - pos));
        const bool last = (pos + chunk >= raw.size());
        zdata.push_back(last ? 0x01 : 0x00);
        zdata.push_back(static_cast<uint8_t>(chunk & 0xFF));
        zdata.push_back(static_cast<uint8_t>((chunk >> 8) & 0xFF));
        const uint16_t nlen = static_cast<uint16_t>(~chunk);
        zdata.push_back(static_cast<uint8_t>(nlen & 0xFF));
        zdata.push_back(static_cast<uint8_t>((nlen >> 8) & 0xFF));
        zdata.insert(zdata.end(), raw.begin() + static_cast<ptrdiff_t>(pos),
                     raw.begin() + static_cast<ptrdiff_t>(pos + chunk));
        pos += chunk;
    }
    writeBe32(zdata, (s2 << 16) | s1);
    writePngChunk(png, "IDAT", zdata);
    writePngChunk(png, "IEND", {});
    return png;
}

bool writeRgbaPngFile(std::string_view path, int32_t w, int32_t h, std::span<const uint8_t> rgba) {
    const auto png = encodeRgbaPng(w, h, rgba);
    if (png.empty()) return false;
    std::ofstream ofs(std::string(path), std::ios::binary);
    if (!ofs.is_open()) return false;
    ofs.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    return ofs.good();
}

} // namespace

bool OffscreenSdfRenderer::initialize() {
    fonts_.initialize(GUIK_ASSETS_DIR);
    return true;
}

void OffscreenSdfRenderer::shutdown() {
    surfaces_.clear();
    textures_.clear();
    fonts_.shutdown();
}

SurfaceHandle OffscreenSdfRenderer::createSurface(void* /*native*/, int32_t w, int32_t h, bool transparent) {
    const SurfaceHandle id = next_surface_++;
    OffscreenSurface s{};
    s.width = std::max(1, w);
    s.height = std::max(1, h);
    s.transparent = transparent;
    s.pixels.assign(static_cast<size_t>(s.width) * s.height * 4u, 0u);
    surfaces_[id] = std::move(s);
    return id;
}

void OffscreenSdfRenderer::resizeSurface(SurfaceHandle surface, int32_t w, int32_t h) {
    auto it = surfaces_.find(surface);
    if (it == surfaces_.end()) return;
    it->second.width = std::max(1, w);
    it->second.height = std::max(1, h);
    it->second.pixels.assign(static_cast<size_t>(it->second.width) * it->second.height * 4u, 0u);
}

void OffscreenSdfRenderer::destroySurface(SurfaceHandle surface) {
    surfaces_.erase(surface);
}

TextureHandle OffscreenSdfRenderer::createTextureRgba8(int32_t w, int32_t h,
                                                       std::span<const uint8_t> rgba) {
    const TextureHandle id = next_texture_++;
    CpuTexture tex{w, h, std::vector<uint8_t>(rgba.begin(), rgba.end())};
    textures_[id] = std::move(tex);
    return id;
}

void OffscreenSdfRenderer::updateTextureRgba8(TextureHandle handle, int32_t x, int32_t y, int32_t w, int32_t h,
                                              std::span<const uint8_t> rgba) {
    auto it = textures_.find(handle);
    if (it == textures_.end()) return;
    auto& tex = it->second;
    for (int32_t row = 0; row < h; ++row) {
        if (y + row < 0 || y + row >= tex.height) continue;
        for (int32_t col = 0; col < w; ++col) {
            if (x + col < 0 || x + col >= tex.width) continue;
            const size_t src_off = (static_cast<size_t>(row) * w + col) * 4u;
            const size_t dst_off = (static_cast<size_t>(y + row) * tex.width + (x + col)) * 4u;
            if (src_off + 4 <= rgba.size() && dst_off + 4 <= tex.pixels.size()) {
                std::memcpy(tex.pixels.data() + dst_off, rgba.data() + src_off, 4);
            }
        }
    }
}

void OffscreenSdfRenderer::destroyTexture(TextureHandle handle) {
    textures_.erase(handle);
}

Vec2F OffscreenSdfRenderer::measureText(std::string_view text, FontFamilyKind family,
                                        float font_size_dp, int weight) {
    return fonts_.measureText(text, family, font_size_dp, weight);
}

FrameStats OffscreenSdfRenderer::renderFrame(SurfaceHandle surface, const DrawList& draw_list,
                                             Color clear_color, float dpi_scale) {
    const auto t0 = std::chrono::steady_clock::now();
    FrameStats stats{};
    auto it = surfaces_.find(surface);
    if (it == surfaces_.end()) return stats;

    auto& surf = it->second;
    const int32_t W = surf.width;
    const int32_t H = surf.height;
    const float sc = std::max(0.5f, dpi_scale);

    // Clear framebuffer
    const uint8_t cr = static_cast<uint8_t>(std::round(clear_color.r * 255.0f));
    const uint8_t cg = static_cast<uint8_t>(std::round(clear_color.g * 255.0f));
    const uint8_t cb = static_cast<uint8_t>(std::round(clear_color.b * 255.0f));
    const uint8_t ca = static_cast<uint8_t>(std::round(clear_color.a * 255.0f));
    for (size_t i = 0; i < surf.pixels.size(); i += 4) {
        surf.pixels[i + 0] = cr;
        surf.pixels[i + 1] = cg;
        surf.pixels[i + 2] = cb;
        surf.pixels[i + 3] = ca;
    }

    std::vector<RectF> clip_stack;
    clip_stack.push_back({0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)});

    auto pixelAt = [&](int32_t x, int32_t y) -> uint8_t* {
        return surf.pixels.data() + (static_cast<size_t>(y) * W + x) * 4u;
    };

    for (const auto& cmd : draw_list.commands()) {
        if (cmd.kind == DrawCmdKind::PushClip) {
            RectF scaled{cmd.rect.x * sc, cmd.rect.y * sc, cmd.rect.w * sc, cmd.rect.h * sc};
            clip_stack.push_back(clip_stack.back().intersected(scaled));
            continue;
        }
        if (cmd.kind == DrawCmdKind::PopClip) {
            if (clip_stack.size() > 1) clip_stack.pop_back();
            continue;
        }

        const RectF clip = clip_stack.back();
        if (clip.empty()) continue;

        const RectF rect{cmd.rect.x * sc, cmd.rect.y * sc, cmd.rect.w * sc, cmd.rect.h * sc};
        const CornerRadii radii{cmd.radii.tl * sc, cmd.radii.tr * sc, cmd.radii.br * sc, cmd.radii.bl * sc};

        ++stats.draw_calls;

        switch (cmd.kind) {
            case DrawCmdKind::RoundedBox:
            case DrawCmdKind::HatchBox: {
                ++stats.sdf_primitives;
                const int32_t x0 = std::max<int32_t>(static_cast<int32_t>(clip.x), static_cast<int32_t>(std::floor(rect.x - 1.0f)));
                const int32_t y0 = std::max<int32_t>(static_cast<int32_t>(clip.y), static_cast<int32_t>(std::floor(rect.y - 1.0f)));
                const int32_t x1 = std::min<int32_t>(static_cast<int32_t>(clip.right()), static_cast<int32_t>(std::ceil(rect.right() + 1.0f)));
                const int32_t y1 = std::min<int32_t>(static_cast<int32_t>(clip.bottom()), static_cast<int32_t>(std::ceil(rect.bottom() + 1.0f)));
                const Vec2F half{rect.w * 0.5f, rect.h * 0.5f};
                const Vec2F ctr = rect.center();
                const float bw = cmd.border_width * sc;
                const float bot_bar = (cmd.kind == DrawCmdKind::RoundedBox) ? (cmd.param_a * sc) : 0.0f;
                const float top_bar = (cmd.kind == DrawCmdKind::RoundedBox) ? (cmd.param_b * sc) : 0.0f;

                for (int32_t y = y0; y < y1; ++y) {
                    const float py = y + 0.5f;
                    for (int32_t x = x0; x < x1; ++x) {
                        const float d = sdRoundedBox({x + 0.5f - ctr.x, py - ctr.y}, half, radii);
                        const float cov = 1.0f - smoothstep(-0.6f, 0.6f, d);
                        if (cov <= 0.0f) continue;
                        if (cmd.fill_color.a > 0.0f) {
                            blendPixel(pixelAt(x, y), cmd.fill_color, cov);
                        }
                        if (cmd.kind == DrawCmdKind::HatchBox && ((x + y) % std::max(4, static_cast<int32_t>(6 * sc))) < std::max(2, static_cast<int32_t>(2 * sc))) {
                            blendPixel(pixelAt(x, y), cmd.secondary_color, cov * 0.8f);
                        } else if (cmd.secondary_color.a > 0.0f) {
                            if (bot_bar > 0.0f) {
                                const float bmix = smoothstep(rect.bottom() - bot_bar - 0.5f, rect.bottom() - bot_bar + 0.5f, py);
                                if (bmix > 0.0f) blendPixel(pixelAt(x, y), cmd.secondary_color, cov * bmix);
                            }
                            if (top_bar > 0.0f) {
                                const float tmix = 1.0f - smoothstep(rect.y + top_bar - 0.5f, rect.y + top_bar + 0.5f, py);
                                if (tmix > 0.0f) blendPixel(pixelAt(x, y), cmd.secondary_color, cov * tmix);
                            }
                        }
                        if (bw > 0.0f && cmd.border_color.a > 0.0f) {
                            const float bcov = cov * smoothstep(-bw - 0.6f, -bw + 0.6f, d);
                            if (bcov > 0.0f) blendPixel(pixelAt(x, y), cmd.border_color, bcov);
                        }
                    }
                }
                break;
            }

            case DrawCmdKind::Shadow:
            case DrawCmdKind::NeumorphicBox: {
                ++stats.sdf_primitives;
                const float blur = std::max(1.0f, cmd.param_a * sc);
                const float pad = blur * 2.0f;
                const int32_t x0 = std::max<int32_t>(static_cast<int32_t>(clip.x), static_cast<int32_t>(std::floor(rect.x - pad)));
                const int32_t y0 = std::max<int32_t>(static_cast<int32_t>(clip.y), static_cast<int32_t>(std::floor(rect.y - pad)));
                const int32_t x1 = std::min<int32_t>(static_cast<int32_t>(clip.right()), static_cast<int32_t>(std::ceil(rect.right() + pad)));
                const int32_t y1 = std::min<int32_t>(static_cast<int32_t>(clip.bottom()), static_cast<int32_t>(std::ceil(rect.bottom() + pad)));
                const Vec2F half{rect.w * 0.5f, rect.h * 0.5f};
                const Vec2F ctr = rect.center();
                for (int32_t y = y0; y < y1; ++y) {
                    for (int32_t x = x0; x < x1; ++x) {
                        const float d = sdRoundedBox({x + 0.5f - ctr.x, y + 0.5f - ctr.y}, half, radii);
                        if (cmd.kind == DrawCmdKind::Shadow) {
                            const float a = 0.5f * (1.0f - std::erf(d / (blur * 1.41421356f)));
                            blendPixel(pixelAt(x, y), cmd.fill_color, a);
                        } else {
                            const float cov = 1.0f - smoothstep(-0.6f, 0.6f, d);
                            if (cov > 0.0f) blendPixel(pixelAt(x, y), cmd.fill_color, cov);
                        }
                    }
                }
                break;
            }

            case DrawCmdKind::Arc: {
                ++stats.sdf_primitives;
                const float thickness = std::max(1.0f, cmd.border_width * sc);
                const float rad = std::min(rect.w, rect.h) * 0.5f;
                const Vec2F ctr = rect.center();
                const int32_t x0 = std::max<int32_t>(static_cast<int32_t>(clip.x), static_cast<int32_t>(std::floor(ctr.x - rad - thickness)));
                const int32_t y0 = std::max<int32_t>(static_cast<int32_t>(clip.y), static_cast<int32_t>(std::floor(ctr.y - rad - thickness)));
                const int32_t x1 = std::min<int32_t>(static_cast<int32_t>(clip.right()), static_cast<int32_t>(std::ceil(ctr.x + rad + thickness)));
                const int32_t y1 = std::min<int32_t>(static_cast<int32_t>(clip.bottom()), static_cast<int32_t>(std::ceil(ctr.y + rad + thickness)));
                const float start_a = std::fmod(std::fmod(cmd.param_a, 360.0f) + 360.0f, 360.0f);
                const float sweep_a = std::clamp(cmd.param_b, 0.0f, 360.0f);

                for (int32_t y = y0; y < y1; ++y) {
                    for (int32_t x = x0; x < x1; ++x) {
                        const float dx = x + 0.5f - ctr.x;
                        const float dy = y + 0.5f - ctr.y;
                        const float dist = std::abs(std::sqrt(dx * dx + dy * dy) - rad) - thickness * 0.5f;
                        const float cov = 1.0f - smoothstep(-0.6f, 0.6f, dist);
                        if (cov <= 0.0f) continue;
                        float ang = std::atan2(dy, dx) * (180.0f / 3.1415926535f);
                        if (ang < 0.0f) ang += 360.0f;
                        const float rel = std::fmod(ang - start_a + 360.0f, 360.0f);
                        if (rel <= sweep_a) blendPixel(pixelAt(x, y), cmd.fill_color, cov);
                    }
                }
                break;
            }

            case DrawCmdKind::Line: {
                ++stats.sdf_primitives;
                const Vec2F a{cmd.p0.x * sc, cmd.p0.y * sc};
                const Vec2F b{cmd.p1.x * sc, cmd.p1.y * sc};
                const float hw = std::max(0.5f, cmd.border_width * sc * 0.5f);
                const int32_t x0 = std::max<int32_t>(static_cast<int32_t>(clip.x), static_cast<int32_t>(std::floor(std::min(a.x, b.x) - hw - 1.5f)));
                const int32_t y0 = std::max<int32_t>(static_cast<int32_t>(clip.y), static_cast<int32_t>(std::floor(std::min(a.y, b.y) - hw - 1.5f)));
                const int32_t x1 = std::min<int32_t>(static_cast<int32_t>(clip.right()), static_cast<int32_t>(std::ceil(std::max(a.x, b.x) + hw + 1.5f)));
                const int32_t y1 = std::min<int32_t>(static_cast<int32_t>(clip.bottom()), static_cast<int32_t>(std::ceil(std::max(a.y, b.y) + hw + 1.5f)));
                for (int32_t y = y0; y < y1; ++y) {
                    for (int32_t x = x0; x < x1; ++x) {
                        const float d = sdSegment({x + 0.5f, y + 0.5f}, a, b) - hw;
                        const float cov = 1.0f - smoothstep(-0.6f, 0.6f, d);
                        if (cov > 0.0f) blendPixel(pixelAt(x, y), cmd.fill_color, cov);
                    }
                }
                break;
            }

            case DrawCmdKind::Bezier: {
                ++stats.sdf_primitives;
                constexpr int kSteps = 20;
                auto evalB = [&](float t) -> Vec2F {
                    const float u = 1.0f - t;
                    const float b0 = u * u * u;
                    const float b1 = 3.0f * u * u * t;
                    const float b2 = 3.0f * u * t * t;
                    const float b3 = t * t * t;
                    return {(b0 * cmd.p0.x + b1 * cmd.p1.x + b2 * cmd.p2.x + b3 * cmd.p3.x) * sc,
                            (b0 * cmd.p0.y + b1 * cmd.p1.y + b2 * cmd.p2.y + b3 * cmd.p3.y) * sc};
                };
                const float hw = std::max(0.5f, cmd.border_width * sc * 0.5f);
                Vec2F prev = evalB(0.0f);
                for (int s = 1; s <= kSteps; ++s) {
                    Vec2F curr = evalB(static_cast<float>(s) / kSteps);
                    const int32_t x0 = std::max<int32_t>(static_cast<int32_t>(clip.x), static_cast<int32_t>(std::floor(std::min(prev.x, curr.x) - hw - 1.5f)));
                    const int32_t y0 = std::max<int32_t>(static_cast<int32_t>(clip.y), static_cast<int32_t>(std::floor(std::min(prev.y, curr.y) - hw - 1.5f)));
                    const int32_t x1 = std::min<int32_t>(static_cast<int32_t>(clip.right()), static_cast<int32_t>(std::ceil(std::max(prev.x, curr.x) + hw + 1.5f)));
                    const int32_t y1 = std::min<int32_t>(static_cast<int32_t>(clip.bottom()), static_cast<int32_t>(std::ceil(std::max(prev.y, curr.y) + hw + 1.5f)));
                    for (int32_t y = y0; y < y1; ++y) {
                        for (int32_t x = x0; x < x1; ++x) {
                            const float d = sdSegment({x + 0.5f, y + 0.5f}, prev, curr) - hw;
                            const float cov = 1.0f - smoothstep(-0.6f, 0.6f, d);
                            if (cov > 0.0f) blendPixel(pixelAt(x, y), cmd.fill_color, cov);
                        }
                    }
                    prev = curr;
                }
                break;
            }

            case DrawCmdKind::ColorPickerPlane: {
                ++stats.sdf_primitives;
                const int32_t x0 = std::max<int32_t>(static_cast<int32_t>(clip.x), static_cast<int32_t>(rect.x));
                const int32_t y0 = std::max<int32_t>(static_cast<int32_t>(clip.y), static_cast<int32_t>(rect.y));
                const int32_t x1 = std::min<int32_t>(static_cast<int32_t>(clip.right()), static_cast<int32_t>(rect.right()));
                const int32_t y1 = std::min<int32_t>(static_cast<int32_t>(clip.bottom()), static_cast<int32_t>(rect.bottom()));
                const int mode = static_cast<int>(cmd.param_b);
                for (int32_t y = y0; y < y1; ++y) {
                    const float v = (rect.h > 0.0f) ? (y - rect.y) / rect.h : 0.0f;
                    for (int32_t x = x0; x < x1; ++x) {
                        const float u = (rect.w > 0.0f) ? (x - rect.x) / rect.w : 0.0f;
                        Color c = (mode == 0) ? hsvToSrgb(cmd.param_a, u, 1.0f - v)
                                  : (mode == 1) ? hsvToSrgb(u * 360.0f, 1.0f, 1.0f)
                                  : cmd.fill_color.withAlpha(u);
                        blendPixel(pixelAt(x, y), c, 1.0f);
                    }
                }
                break;
            }

            case DrawCmdKind::SplashBackdrop: {
                ++stats.sdf_primitives;
                const auto pal = deriveSplashPalette(
                    cmd.fill_color, static_cast<SplashBackdropPattern>(static_cast<uint8_t>(cmd.param_b)),
                    cmd.is_light_theme);
                const Color c_pri = Color::fromLinear(pal.primary);
                const Color c_ha  = Color::fromLinear(pal.harmonic_a);
                const Color c_hb  = Color::fromLinear(pal.harmonic_b);
                const int pat_id = static_cast<int>(pal.pattern) - 1;
                const float t = cmd.param_a * 0.45f;
                const Vec2F half{rect.w * 0.5f, rect.h * 0.5f};
                const Vec2F ctr = rect.center();

                const int32_t x0 = std::max<int32_t>(static_cast<int32_t>(clip.x), static_cast<int32_t>(rect.x));
                const int32_t y0 = std::max<int32_t>(static_cast<int32_t>(clip.y), static_cast<int32_t>(rect.y));
                const int32_t x1 = std::min<int32_t>(static_cast<int32_t>(clip.right()), static_cast<int32_t>(rect.right()));
                const int32_t y1 = std::min<int32_t>(static_cast<int32_t>(clip.bottom()), static_cast<int32_t>(rect.bottom()));

                for (int32_t y = y0; y < y1; ++y) {
                    const float uv_y = (y - rect.y) / std::max(1.0f, rect.h);
                    for (int32_t x = x0; x < x1; ++x) {
                        const float d = sdRoundedBox({x + 0.5f - ctr.x, y + 0.5f - ctr.y}, half, radii);
                        if (d > 0.5f) continue;
                        const float uv_x = (x - rect.x) / std::max(1.0f, rect.w);
                        const float right_mask = smoothstep(0.42f, 0.86f, uv_x) * (1.0f - smoothstep(0.50f, 0.68f, uv_y)) * 0.62f;
                        if (right_mask <= 0.002f) continue;

                        const float px = (uv_x - 0.76f) * 2.4f;
                        const float py = (uv_y - 0.36f) * 2.0f;
                        float r = 0, g = 0, b = 0, a = 0;

                        if (pat_id <= 0) { // SilkRibbons — silky smooth translucent folds
                            const float w1 = std::sin(py * 2.4f + t) * 0.28f + std::cos(py * 1.3f - t * 0.7f) * 0.14f;
                            const float w2 = std::cos(py * 2.0f - t * 0.85f) * 0.30f + std::sin(py * 2.9f + t * 0.5f) * 0.11f;
                            const float d1 = std::abs(px - w1);
                            const float d2 = std::abs(px - w2 - 0.24f);
                            const float f1 = std::exp(-d1 * 3.4f);
                            const float f2 = std::exp(-d2 * 3.8f);
                            const float cr = std::exp(-d1 * 22.0f) * 0.72f + std::exp(-d2 * 20.0f) * 0.50f;
                            r = c_pri.r * f1 * 0.58f + c_ha.r * f2 * 0.52f + (c_hb.r * 0.65f + 0.35f) * cr;
                            g = c_pri.g * f1 * 0.58f + c_ha.g * f2 * 0.52f + (c_hb.g * 0.65f + 0.35f) * cr;
                            b = c_pri.b * f1 * 0.58f + c_ha.b * f2 * 0.52f + (c_hb.b * 0.65f + 0.35f) * cr;
                            a = std::clamp((f1 * 0.44f + f2 * 0.40f + cr * 0.48f) * right_mask, 0.0f, 0.86f);
                        } else if (pat_id == 1) { // AuroraFlow — soft sweeping vertical curtains
                            const float c1 = std::sin(px * 2.8f + py * 1.4f + t) * 0.25f;
                            const float c2 = std::cos(px * 2.1f - py * 1.9f - t * 0.8f) * 0.25f;
                            const float d1 = std::abs(px + c1);
                            const float d2 = std::abs(px - 0.26f + c2);
                            const float b1 = std::exp(-d1 * 3.0f);
                            const float b2 = std::exp(-d2 * 3.5f);
                            const float rd = std::exp(-d1 * 18.0f) * 0.65f;
                            r = c_pri.r * b1 * 0.54f + c_ha.r * b2 * 0.50f + c_hb.r * rd;
                            g = c_pri.g * b1 * 0.54f + c_ha.g * b2 * 0.50f + c_hb.g * rd;
                            b = c_pri.b * b1 * 0.54f + c_ha.b * b2 * 0.50f + c_hb.b * rd;
                            a = std::clamp((b1 * 0.40f + b2 * 0.38f + rd * 0.45f) * right_mask, 0.0f, 0.82f);
                        } else {
                            const float dist = std::sqrt(px * px + py * py);
                            const float wv = std::pow(0.5f + 0.5f * std::cos(dist * 16.0f - t * 2.5f), 5.0f);
                            const float gl = std::exp(-dist * 1.3f);
                            r = c_pri.r * (gl * 0.45f + wv * 0.7f) + c_ha.r * wv * 0.3f;
                            g = c_pri.g * (gl * 0.45f + wv * 0.7f) + c_ha.g * wv * 0.3f;
                            b = c_pri.b * (gl * 0.45f + wv * 0.7f) + c_ha.b * wv * 0.3f;
                            a = std::clamp((gl * 0.35f + wv * 0.48f) * right_mask, 0.0f, 0.80f);
                        }

                        if (cmd.is_light_theme) a *= 0.62f;
                        a *= std::clamp(cmd.fill_color.a, 0.0f, 1.0f);
                        blendPixel(pixelAt(x, y), Color{std::min(1.0f, r), std::min(1.0f, g), std::min(1.0f, b), a}, 1.0f);
                    }
                }
                break;
            }

            case DrawCmdKind::BackdropBlur: {
                ++stats.sdf_primitives;
                const int32_t x0 = std::max<int32_t>(static_cast<int32_t>(clip.x), static_cast<int32_t>(rect.x));
                const int32_t y0 = std::max<int32_t>(static_cast<int32_t>(clip.y), static_cast<int32_t>(rect.y));
                const int32_t x1 = std::min<int32_t>(static_cast<int32_t>(clip.right()), static_cast<int32_t>(rect.right()));
                const int32_t y1 = std::min<int32_t>(static_cast<int32_t>(clip.bottom()), static_cast<int32_t>(rect.bottom()));
                for (int32_t y = y0; y < y1; ++y) {
                    for (int32_t x = x0; x < x1; ++x) {
                        blendPixel(pixelAt(x, y), cmd.fill_color, 1.0f);
                    }
                }
                break;
            }

            case DrawCmdKind::Text: {
                if (!fonts_.isReady() || cmd.text_or_asset.empty()) break;
                const float px_size = cmd.font_size * sc;
                const auto run = fonts_.shapeText(cmd.text_or_asset, cmd.font_family, px_size, cmd.font_weight);
                float pen_x = rect.x;
                if (cmd.align_h == TextAlignH::Center) pen_x = rect.x + (rect.w - run.total_width) * 0.5f;
                else if (cmd.align_h == TextAlignH::Right) pen_x = rect.right() - run.total_width;

                float baseline_y = rect.y + run.ascent;
                if (cmd.align_v == TextAlignV::Middle) {
                    baseline_y = rect.y + (rect.h + run.ascent - run.descent) * 0.5f;
                } else if (cmd.align_v == TextAlignV::Bottom) {
                    baseline_y = rect.bottom() - run.descent;
                }

                const auto& atlas = fonts_.atlasPixels();
                for (const auto& sg : run.glyphs) {
                    const auto* ag = fonts_.getOrRasterizeGlyphByFace(
                        sg.face_idx, static_cast<int32_t>(std::round(px_size)), sg.glyph_id);
                    if (ag && ag->width > 0 && ag->height > 0) {
                        ++stats.glyph_quads;
                        const int32_t gx0 = static_cast<int32_t>(std::round(pen_x + sg.x_offset)) + ag->bearing_x;
                        const int32_t gy0 = static_cast<int32_t>(std::round(baseline_y - sg.y_offset)) - ag->bearing_y;
                        for (int32_t row = 0; row < ag->height; ++row) {
                            const int32_t py = gy0 + row;
                            if (py < static_cast<int32_t>(clip.y) || py >= static_cast<int32_t>(clip.bottom())) continue;
                            for (int32_t col = 0; col < ag->width; ++col) {
                                const int32_t px = gx0 + col;
                                if (px < static_cast<int32_t>(clip.x) || px >= static_cast<int32_t>(clip.right())) continue;
                                const uint8_t cov8 = atlas[static_cast<size_t>(ag->atlas_y + row) * FontManager::kAtlasSize + (ag->atlas_x + col)];
                                if (cov8 > 0) {
                                    blendPixel(pixelAt(px, py), cmd.fill_color, cov8 / 255.0f);
                                }
                            }
                        }
                    }
                    pen_x += sg.x_advance;
                }
                break;
            }

            case DrawCmdKind::SvgIcon: {
                const int32_t sz = std::max(8, static_cast<int32_t>(std::round(std::min(rect.w, rect.h))));
                const auto& icon = svgs_.getOrRasterize(cmd.text_or_asset, sz);
                const int32_t ox = static_cast<int32_t>(std::round(rect.x + (rect.w - sz) * 0.5f));
                const int32_t oy = static_cast<int32_t>(std::round(rect.y + (rect.h - sz) * 0.5f));
                for (int32_t row = 0; row < icon.height; ++row) {
                    const int32_t py = oy + row;
                    if (py < static_cast<int32_t>(clip.y) || py >= static_cast<int32_t>(clip.bottom())) continue;
                    for (int32_t col = 0; col < icon.width; ++col) {
                        const int32_t px = ox + col;
                        if (px < static_cast<int32_t>(clip.x) || px >= static_cast<int32_t>(clip.right())) continue;
                        const uint8_t a8 = icon.rgba[(static_cast<size_t>(row) * icon.width + col) * 4u + 3u];
                        if (a8 > 0) blendPixel(pixelAt(px, py), cmd.fill_color, a8 / 255.0f);
                    }
                }
                break;
            }

            case DrawCmdKind::Image: {
                auto tit = textures_.find(cmd.texture);
                if (tit == textures_.end()) break;
                const auto& tex = tit->second;
                const int32_t x0 = std::max<int32_t>(static_cast<int32_t>(clip.x), static_cast<int32_t>(rect.x));
                const int32_t y0 = std::max<int32_t>(static_cast<int32_t>(clip.y), static_cast<int32_t>(rect.y));
                const int32_t x1 = std::min<int32_t>(static_cast<int32_t>(clip.right()), static_cast<int32_t>(rect.right()));
                const int32_t y1 = std::min<int32_t>(static_cast<int32_t>(clip.bottom()), static_cast<int32_t>(rect.bottom()));
                for (int32_t y = y0; y < y1; ++y) {
                    const float tv = cmd.uv_rect.y + ((y - rect.y) / std::max(1.0f, rect.h)) * cmd.uv_rect.h;
                    const int32_t sy = std::clamp(static_cast<int32_t>(tv * tex.height), 0, tex.height - 1);
                    for (int32_t x = x0; x < x1; ++x) {
                        const float tu = cmd.uv_rect.x + ((x - rect.x) / std::max(1.0f, rect.w)) * cmd.uv_rect.w;
                        const int32_t sx = std::clamp(static_cast<int32_t>(tu * tex.width), 0, tex.width - 1);
                        const size_t off = (static_cast<size_t>(sy) * tex.width + sx) * 4u;
                        const Color c = Color::fromRgba8(tex.pixels[off], tex.pixels[off + 1],
                                                         tex.pixels[off + 2], tex.pixels[off + 3]);
                        blendPixel(pixelAt(x, y), c, 1.0f);
                    }
                }
                break;
            }

            default:
                break;
        }
    }

    const auto t1 = std::chrono::steady_clock::now();
    stats.cpu_encode_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    stats.gpu_time_ms = stats.cpu_encode_ms;
    stats.damage_rects_count = static_cast<uint32_t>(draw_list.damageRects().size());
    return stats;
}

const std::vector<uint8_t>* OffscreenSdfRenderer::surfacePixels(SurfaceHandle surface,
                                                                int32_t& out_w, int32_t& out_h) const {
    auto it = surfaces_.find(surface);
    if (it == surfaces_.end()) return nullptr;
    out_w = it->second.width;
    out_h = it->second.height;
    return &it->second.pixels;
}

bool OffscreenSdfRenderer::saveSurfacePng(SurfaceHandle surface, std::string_view output_path) const {
    auto it = surfaces_.find(surface);
    if (it == surfaces_.end()) return false;
    return writeRgbaPngFile(output_path, it->second.width, it->second.height, it->second.pixels);
}

std::vector<uint8_t> OffscreenSdfRenderer::encodeSurfacePng(SurfaceHandle surface) const {
    auto it = surfaces_.find(surface);
    if (it == surfaces_.end()) return {};
    return encodeRgbaPng(it->second.width, it->second.height, it->second.pixels);
}

std::vector<uint8_t> OffscreenSdfRenderer::encodePngBytes(int32_t w, int32_t h,
                                                          std::span<const uint8_t> rgba) {
    return encodeRgbaPng(w, h, rgba);
}

bool OffscreenSdfRenderer::writePngFile(std::string_view output_path, int32_t w, int32_t h,
                                        std::span<const uint8_t> rgba) {
    return writeRgbaPngFile(output_path, w, h, rgba);
}

double OffscreenSdfRenderer::compareRgbaBuffers(std::span<const uint8_t> a,
                                                std::span<const uint8_t> b) noexcept {
    if (a.size() != b.size() || a.empty()) return 1.0;
    uint64_t diff_sum = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        diff_sum += static_cast<uint64_t>(std::abs(static_cast<int>(a[i]) - static_cast<int>(b[i])));
    }
    return static_cast<double>(diff_sum) / (static_cast<double>(a.size()) * 255.0);
}

} // namespace gauderio::ui
