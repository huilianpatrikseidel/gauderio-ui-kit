#include "guik/render/font_manager.hpp"
#include "guik_embedded_assets.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gauderio::ui {

namespace {

constexpr uint32_t kSyntheticGlyphFlag = 0x80000000u;

uint32_t decodeUtf8At(std::string_view sv, size_t offset) noexcept {
    if (offset >= sv.size()) return 0;
    const uint8_t b0 = static_cast<uint8_t>(sv[offset]);
    if (b0 < 0x80u) return b0;
    if ((b0 & 0xE0u) == 0xC0u && offset + 1 < sv.size()) {
        return ((b0 & 0x1Fu) << 6) | (static_cast<uint8_t>(sv[offset + 1]) & 0x3Fu);
    }
    if ((b0 & 0xF0u) == 0xE0u && offset + 2 < sv.size()) {
        return ((b0 & 0x0Fu) << 12) |
               ((static_cast<uint8_t>(sv[offset + 1]) & 0x3Fu) << 6) |
               (static_cast<uint8_t>(sv[offset + 2]) & 0x3Fu);
    }
    if ((b0 & 0xF8u) == 0xF0u && offset + 3 < sv.size()) {
        return ((b0 & 0x07u) << 18) |
               ((static_cast<uint8_t>(sv[offset + 1]) & 0x3Fu) << 12) |
               ((static_cast<uint8_t>(sv[offset + 2]) & 0x3Fu) << 6) |
               (static_cast<uint8_t>(sv[offset + 3]) & 0x3Fu);
    }
    return 0;
}

float sdSegment2D(float px, float py, float ax, float ay, float bx, float by) noexcept {
    const float pax = px - ax, pay = py - ay;
    const float bax = bx - ax, bay = by - ay;
    const float denom = bax * bax + bay * bay;
    const float h = (denom > 1e-6f) ? std::clamp((pax * bax + pay * bay) / denom, 0.0f, 1.0f) : 0.0f;
    const float dx = pax - bax * h, dy = pay - bay * h;
    return std::sqrt(dx * dx + dy * dy);
}

bool isSupportedSyntheticCodepoint(uint32_t cp) noexcept {
    switch (cp) {
        case 0x2190: // ←
        case 0x2191: // ↑
        case 0x2192: // →
        case 0x2193: // ↓
        case 0x25B8: // ▸
        case 0x25BE: // ▾
        case 0x2605: // ★
            return true;
        default:
            return false;
    }
}

void rasterizeSyntheticSymbol(uint32_t cp, int32_t px, std::vector<uint8_t>& out_bmp,
                              int32_t& out_w, int32_t& out_h, int32_t& out_bx, int32_t& out_by,
                              float& out_adv) {
    const int32_t sz = std::clamp(px, 8, 96);
    out_w = sz;
    out_h = sz;
    out_bx = 0;
    out_by = static_cast<int32_t>(std::round(sz * 0.82f));
    out_adv = static_cast<float>(sz) * 0.92f;
    out_bmp.assign(static_cast<size_t>(out_w) * static_cast<size_t>(out_h), 0u);

    const float s = static_cast<float>(sz);
    const float cx = s * 0.46f;
    const float cy = s * 0.48f;
    const float stroke = std::max(0.75f, s * 0.068f);

    for (int32_t y = 0; y < out_h; ++y) {
        for (int32_t x = 0; x < out_w; ++x) {
            const float fx = static_cast<float>(x) + 0.5f;
            const float fy = static_cast<float>(y) + 0.5f;
            float dist = 1e6f;

            if (cp == 0x2192) { // → Right arrow
                dist = std::min(dist, sdSegment2D(fx, fy, s * 0.14f, cy, s * 0.78f, cy) - stroke);
                dist = std::min(dist, sdSegment2D(fx, fy, s * 0.54f, cy - s * 0.22f, s * 0.78f, cy) - stroke);
                dist = std::min(dist, sdSegment2D(fx, fy, s * 0.54f, cy + s * 0.22f, s * 0.78f, cy) - stroke);
            } else if (cp == 0x2190) { // ← Left arrow
                dist = std::min(dist, sdSegment2D(fx, fy, s * 0.14f, cy, s * 0.78f, cy) - stroke);
                dist = std::min(dist, sdSegment2D(fx, fy, s * 0.38f, cy - s * 0.22f, s * 0.14f, cy) - stroke);
                dist = std::min(dist, sdSegment2D(fx, fy, s * 0.38f, cy + s * 0.22f, s * 0.14f, cy) - stroke);
            } else if (cp == 0x2191) { // ↑ Up arrow
                dist = std::min(dist, sdSegment2D(fx, fy, cx, s * 0.16f, cx, s * 0.80f) - stroke);
                dist = std::min(dist, sdSegment2D(fx, fy, cx - s * 0.22f, s * 0.40f, cx, s * 0.16f) - stroke);
                dist = std::min(dist, sdSegment2D(fx, fy, cx + s * 0.22f, s * 0.40f, cx, s * 0.16f) - stroke);
            } else if (cp == 0x2193) { // ↓ Down arrow
                dist = std::min(dist, sdSegment2D(fx, fy, cx, s * 0.16f, cx, s * 0.80f) - stroke);
                dist = std::min(dist, sdSegment2D(fx, fy, cx - s * 0.22f, s * 0.56f, cx, s * 0.80f) - stroke);
                dist = std::min(dist, sdSegment2D(fx, fy, cx + s * 0.22f, s * 0.56f, cx, s * 0.80f) - stroke);
            } else if (cp == 0x25BE) { // ▾ Down chevron/triangle
                dist = std::min(dist, sdSegment2D(fx, fy, cx - s * 0.22f, cy - s * 0.08f, cx, cy + s * 0.16f) - stroke * 1.1f);
                dist = std::min(dist, sdSegment2D(fx, fy, cx + s * 0.22f, cy - s * 0.08f, cx, cy + s * 0.16f) - stroke * 1.1f);
            } else if (cp == 0x25B8) { // ▸ Right chevron/triangle
                dist = std::min(dist, sdSegment2D(fx, fy, cx - s * 0.10f, cy - s * 0.22f, cx + s * 0.14f, cy) - stroke * 1.1f);
                dist = std::min(dist, sdSegment2D(fx, fy, cx - s * 0.10f, cy + s * 0.22f, cx + s * 0.14f, cy) - stroke * 1.1f);
            } else if (cp == 0x2605) { // ★ Star
                const float dx = fx - cx, dy = fy - cy;
                const float r = std::sqrt(dx * dx + dy * dy);
                const float ang = std::atan2(dy, dx);
                const float star_r = s * (0.24f + 0.11f * std::cos(ang * 5.0f + 1.570796f));
                dist = r - star_r;
            }

            const float cov = std::clamp(0.5f - dist, 0.0f, 1.0f);
            if (cov > 0.0f) {
                out_bmp[static_cast<size_t>(y) * static_cast<size_t>(out_w) + static_cast<size_t>(x)] =
                    static_cast<uint8_t>(std::round(cov * 255.0f));
            }
        }
    }
}

} // namespace

FontManager::FontManager() = default;
FontManager::~FontManager() { shutdown(); }

bool FontManager::loadFace(uint8_t slot_idx, const std::string& ttf_path) {
    if (!ft_lib_ || slot_idx >= 6 || ttf_path.empty()) return false;
    FT_Face ft_face = nullptr;
    if (FT_New_Face(ft_lib_, ttf_path.c_str(), 0, &ft_face) != 0) {
        return false;
    }
    hb_blob_t* blob = hb_blob_create_from_file(ttf_path.c_str());
    hb_face_t* hb_face = hb_face_create(blob, 0);
    hb_font_t* hb_font = hb_font_create(hb_face);
    hb_face_destroy(hb_face);
    hb_blob_destroy(blob);

    faces_[slot_idx].ft_face = ft_face;
    faces_[slot_idx].hb_font = hb_font;
    faces_[slot_idx].current_px = 0;
    return true;
}

bool FontManager::loadFaceFromMemory(uint8_t slot_idx, const uint8_t* data, size_t size) {
    if (!ft_lib_ || slot_idx >= 6 || !data || size == 0) return false;
    FT_Face ft_face = nullptr;
    if (FT_New_Memory_Face(ft_lib_, reinterpret_cast<const FT_Byte*>(data),
                           static_cast<FT_Long>(size), 0, &ft_face) != 0) {
        return false;
    }
    hb_blob_t* blob = hb_blob_create(reinterpret_cast<const char*>(data),
                                     static_cast<unsigned int>(size),
                                     HB_MEMORY_MODE_READONLY, nullptr, nullptr);
    hb_face_t* hb_face = hb_face_create(blob, 0);
    hb_font_t* hb_font = hb_font_create(hb_face);
    hb_face_destroy(hb_face);
    hb_blob_destroy(blob);

    faces_[slot_idx].ft_face = ft_face;
    faces_[slot_idx].hb_font = hb_font;
    faces_[slot_idx].current_px = 0;
    return true;
}

bool FontManager::initialize(std::string_view assets_dir) {
    if (initialized_) return true;
    if (FT_Init_FreeType(&ft_lib_) != 0) return false;

    const std::string base(assets_dir);
    auto loadOrEmbedded = [&](uint8_t slot, const char* rel_path, std::span<const uint8_t> mem) -> bool {
        if (!base.empty() && loadFace(slot, base + rel_path)) return true;
        return loadFaceFromMemory(slot, mem.data(), mem.size());
    };

    bool ok = true;
    ok &= loadOrEmbedded(0, "/fonts/jost/Jost-Regular.ttf",           embedded::jostRegular());
    loadOrEmbedded(1,       "/fonts/jost/Jost-Medium.ttf",            embedded::jostMedium());
    loadOrEmbedded(2,       "/fonts/jost/Jost-SemiBold.ttf",          embedded::jostSemiBold());
    loadOrEmbedded(3,       "/fonts/jost/Jost-Bold.ttf",              embedded::jostBold());
    ok &= loadOrEmbedded(4, "/fonts/space-mono/SpaceMono-Regular.ttf", embedded::spaceMonoRegular());
    loadOrEmbedded(5,       "/fonts/space-mono/SpaceMono-Bold.ttf",    embedded::spaceMonoBold());

    atlas_.assign(static_cast<size_t>(kAtlasSize) * static_cast<size_t>(kAtlasSize), 0u);
    shelf_x_ = 1;
    shelf_y_ = 1;
    shelf_h_ = 0;
    dirty_y0_ = 0;
    dirty_y1_ = kAtlasSize;
    atlas_version_ = 1;
    if (!hb_buf_) hb_buf_ = hb_buffer_create();
    initialized_ = ok;
    return initialized_;
}

void FontManager::shutdown() {
    if (hb_buf_) {
        hb_buffer_destroy(hb_buf_);
        hb_buf_ = nullptr;
    }
    for (auto& f : faces_) {
        if (f.hb_font) { hb_font_destroy(f.hb_font); f.hb_font = nullptr; }
        if (f.ft_face) { FT_Done_Face(f.ft_face); f.ft_face = nullptr; }
        f.current_px = 0;
    }
    if (ft_lib_) {
        FT_Done_FreeType(ft_lib_);
        ft_lib_ = nullptr;
    }
    glyph_cache_.clear();
    atlas_.clear();
    initialized_ = false;
}

uint8_t FontManager::selectFaceIndex(FontFamilyKind family, int weight) const noexcept {
    if (family == FontFamilyKind::DisplayMono) {
        return (weight >= 600 && faces_[5].ft_face) ? 5 : 4;
    }
    if (weight >= 700 && faces_[3].ft_face) return 3;
    if (weight >= 600 && faces_[2].ft_face) return 2;
    if (weight >= 500 && faces_[1].ft_face) return 1;
    return 0;
}

ShapedRun FontManager::shapeText(std::string_view utf8, FontFamilyKind family,
                                 float size_px, int weight) {
    ShapedRun run{};
    if (!initialized_ || utf8.empty()) return run;

    const uint8_t idx = selectFaceIndex(family, weight);
    auto& slot = faces_[idx];
    if (!slot.ft_face || !slot.hb_font) return run;

    const int32_t px = std::clamp(static_cast<int32_t>(std::round(size_px)), 6, 144);
    if (slot.current_px != px) {
        FT_Set_Pixel_Sizes(slot.ft_face, 0, static_cast<FT_UInt>(px));
        slot.current_px = px;
    }
    const int scale_26_6 = px * 64;
    hb_font_set_scale(slot.hb_font, scale_26_6, scale_26_6);

    if (!hb_buf_) hb_buf_ = hb_buffer_create();
    hb_buffer_t* buf = hb_buf_;
    hb_buffer_reset(buf);
    hb_buffer_add_utf8(buf, utf8.data(), static_cast<int>(utf8.size()), 0, static_cast<int>(utf8.size()));
    hb_buffer_guess_segment_properties(buf);
    hb_shape(slot.hb_font, buf, nullptr, 0);

    unsigned int count = 0;
    const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(buf, &count);
    const hb_glyph_position_t* pos = hb_buffer_get_glyph_positions(buf, &count);

    run.glyphs.reserve(count);
    float total_w = 0.0f;
    for (unsigned int i = 0; i < count; ++i) {
        ShapedGlyph g{};
        g.glyph_id = infos[i].codepoint;
        g.face_idx = idx;
        g.cluster = infos[i].cluster;
        g.x_offset = static_cast<float>(pos[i].x_offset) / 64.0f;
        g.y_offset = static_cast<float>(pos[i].y_offset) / 64.0f;
        g.x_advance = static_cast<float>(pos[i].x_advance) / 64.0f;
        g.y_advance = static_cast<float>(pos[i].y_advance) / 64.0f;

        if (g.glyph_id == 0) {
            const uint32_t cp = decodeUtf8At(utf8, g.cluster);
            if (cp != 0) {
                // 1. Cross-family font fallback (Jost <-> Space Mono)
                const uint8_t fb_idx = (idx < 4)
                    ? ((weight >= 600 && faces_[5].ft_face) ? 5 : 4)
                    : 0;
                auto& fb_slot = faces_[fb_idx];
                FT_UInt fb_glyph = (fb_slot.ft_face) ? FT_Get_Char_Index(fb_slot.ft_face, cp) : 0;
                if (fb_glyph != 0) {
                    if (fb_slot.current_px != px) {
                        FT_Set_Pixel_Sizes(fb_slot.ft_face, 0, static_cast<FT_UInt>(px));
                        fb_slot.current_px = px;
                    }
                    if (FT_Load_Glyph(fb_slot.ft_face, fb_glyph, FT_LOAD_DEFAULT) == 0) {
                        g.face_idx = fb_idx;
                        g.glyph_id = fb_glyph;
                        g.x_offset = 0.0f;
                        g.y_offset = 0.0f;
                        g.x_advance = static_cast<float>(fb_slot.ft_face->glyph->advance.x) / 64.0f;
                    }
                } else if (isSupportedSyntheticCodepoint(cp)) {
                    // 2. Procedural SDF symbol fallback for arrows/chevrons/star if absent in both fonts
                    g.glyph_id = kSyntheticGlyphFlag | cp;
                    g.x_offset = 0.0f;
                    g.y_offset = 0.0f;
                    g.x_advance = static_cast<float>(px) * 0.92f;
                }
            }
        }

        total_w += g.x_advance;
        run.glyphs.push_back(g);
    }

    run.total_width = total_w;
    run.ascent = static_cast<float>(slot.ft_face->size->metrics.ascender) / 64.0f;
    run.descent = static_cast<float>(-slot.ft_face->size->metrics.descender) / 64.0f;
    run.line_height = static_cast<float>(slot.ft_face->size->metrics.height) / 64.0f;
    return run;
}

Vec2F FontManager::measureText(std::string_view utf8, FontFamilyKind family,
                               float size_px, int weight) {
    const auto r = shapeText(utf8, family, size_px, weight);
    return {r.total_width, r.line_height > 0.0f ? r.line_height : size_px * 1.25f};
}

const AtlasGlyph* FontManager::getOrRasterizeGlyph(FontFamilyKind family, int weight,
                                                   int32_t size_px, uint32_t glyph_id) {
    return getOrRasterizeGlyphByFace(selectFaceIndex(family, weight), size_px, glyph_id);
}

const AtlasGlyph* FontManager::getOrRasterizeGlyphByFace(uint8_t face_idx, int32_t size_px,
                                                         uint32_t glyph_id) {
    if (!initialized_ || face_idx >= 6) return nullptr;
    const int32_t px = std::clamp(size_px, 6, 144);
    const GlyphKey key{face_idx, px, glyph_id};

    if (auto it = glyph_cache_.find(key); it != glyph_cache_.end()) {
        return &it->second;
    }

    if ((glyph_id & kSyntheticGlyphFlag) != 0u) {
        const uint32_t cp = glyph_id & ~kSyntheticGlyphFlag;
        std::vector<uint8_t> bmp;
        int32_t gw = 0, gh = 0, bx = 0, by = 0;
        float adv = 0.0f;
        rasterizeSyntheticSymbol(cp, px, bmp, gw, gh, bx, by, adv);

        AtlasGlyph ag{};
        ag.width = gw;
        ag.height = gh;
        ag.bearing_x = bx;
        ag.bearing_y = by;
        ag.advance_x = adv;

        if (gw > 0 && gh > 0) {
            if (shelf_x_ + gw + 2 >= kAtlasSize) {
                shelf_x_ = 1;
                shelf_y_ += shelf_h_ + 2;
                shelf_h_ = 0;
            }
            if (shelf_y_ + gh + 2 >= kAtlasSize) {
                std::fill(atlas_.begin(), atlas_.end(), 0u);
                glyph_cache_.clear();
                shelf_x_ = 1;
                shelf_y_ = 1;
                shelf_h_ = 0;
                dirty_y0_ = 0;
                dirty_y1_ = kAtlasSize;
                ++atlas_epoch_;
            }
            ag.atlas_x = shelf_x_;
            ag.atlas_y = shelf_y_;
            for (int32_t row = 0; row < gh; ++row) {
                const uint8_t* src = bmp.data() + static_cast<size_t>(row) * static_cast<size_t>(gw);
                uint8_t* dst = atlas_.data() + static_cast<size_t>(shelf_y_ + row) * kAtlasSize + shelf_x_;
                std::memcpy(dst, src, static_cast<size_t>(gw));
            }
            dirty_y0_ = std::min(dirty_y0_, shelf_y_);
            dirty_y1_ = std::max(dirty_y1_, shelf_y_ + gh);
            shelf_x_ += gw + 2;
            shelf_h_ = std::max(shelf_h_, gh);
            ++atlas_version_;
        }
        auto [it, _] = glyph_cache_.emplace(key, ag);
        return &it->second;
    }

    auto& slot = faces_[face_idx];
    if (!slot.ft_face) return nullptr;
    if (slot.current_px != px) {
        FT_Set_Pixel_Sizes(slot.ft_face, 0, static_cast<FT_UInt>(px));
        slot.current_px = px;
    }

    // STRICT: Grayscale AA (FT_LOAD_TARGET_NORMAL) — works cleanly on transparent/animated backgrounds & macOS!
    if (FT_Load_Glyph(slot.ft_face, glyph_id, FT_LOAD_RENDER | FT_LOAD_TARGET_NORMAL) != 0) {
        return nullptr;
    }

    const FT_GlyphSlot gs = slot.ft_face->glyph;
    const int32_t gw = static_cast<int32_t>(gs->bitmap.width);
    const int32_t gh = static_cast<int32_t>(gs->bitmap.rows);

    AtlasGlyph ag{};
    ag.width = gw;
    ag.height = gh;
    ag.bearing_x = gs->bitmap_left;
    ag.bearing_y = gs->bitmap_top;
    ag.advance_x = static_cast<float>(gs->advance.x) / 64.0f;

    if (gw > 0 && gh > 0) {
        if (shelf_x_ + gw + 2 >= kAtlasSize) {
            shelf_x_ = 1;
            shelf_y_ += shelf_h_ + 2;
            shelf_h_ = 0;
        }
        if (shelf_y_ + gh + 2 >= kAtlasSize) {
            // Simple atlas reset on overflow
            std::fill(atlas_.begin(), atlas_.end(), 0u);
            glyph_cache_.clear();
            shelf_x_ = 1;
            shelf_y_ = 1;
            shelf_h_ = 0;
            dirty_y0_ = 0;
            dirty_y1_ = kAtlasSize;
            ++atlas_epoch_;
        }

        ag.atlas_x = shelf_x_;
        ag.atlas_y = shelf_y_;
        for (int32_t row = 0; row < gh; ++row) {
            const uint8_t* src = gs->bitmap.buffer + row * gs->bitmap.pitch;
            uint8_t* dst = atlas_.data() + static_cast<size_t>(shelf_y_ + row) * kAtlasSize + shelf_x_;
            std::memcpy(dst, src, static_cast<size_t>(gw));
        }
        dirty_y0_ = std::min(dirty_y0_, shelf_y_);
        dirty_y1_ = std::max(dirty_y1_, shelf_y_ + gh);
        shelf_x_ += gw + 2;
        shelf_h_ = std::max(shelf_h_, gh);
        ++atlas_version_;
    }

    auto [it, _] = glyph_cache_.emplace(key, ag);
    return &it->second;
}

} // namespace gauderio::ui
