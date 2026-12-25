#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "guik/core/irenderer.hpp"
#include "guik/core/types.hpp"

struct FT_LibraryRec_;
struct FT_FaceRec_;
struct hb_buffer_t;
struct hb_font_t;

namespace gauderio::ui {

struct ShapedGlyph {
    uint32_t glyph_id{0};
    uint8_t face_idx{0};
    float x_offset{0.0f};
    float y_offset{0.0f};
    float x_advance{0.0f};
    float y_advance{0.0f};
    uint32_t cluster{0};
};

struct AtlasGlyph {
    int32_t atlas_x{0};
    int32_t atlas_y{0};
    int32_t width{0};
    int32_t height{0};
    int32_t bearing_x{0};
    int32_t bearing_y{0};
    float advance_x{0.0f};
};

struct ShapedRun {
    std::vector<ShapedGlyph> glyphs;
    float total_width{0.0f};
    float ascent{0.0f};
    float descent{0.0f};
    float line_height{0.0f};
};

/// Shared FreeType (Grayscale AA) + HarfBuzz Font & R8 GlyphAtlas Manager.
/// Loads bundled Jost (UI default) & Space Mono (Display/Mono) from assets/fonts/.
class FontManager {
public:
    static constexpr int32_t kAtlasSize = 2048;

    FontManager();
    ~FontManager();

    FontManager(const FontManager&) = delete;
    FontManager& operator=(const FontManager&) = delete;

    bool initialize(std::string_view assets_dir = GUIK_ASSETS_DIR);
    void shutdown();

    [[nodiscard]] ShapedRun shapeText(std::string_view utf8, FontFamilyKind family,
                                      float size_px, int weight = 400);
    [[nodiscard]] Vec2F measureText(std::string_view utf8, FontFamilyKind family,
                                    float size_px, int weight = 400);

    [[nodiscard]] const AtlasGlyph* getOrRasterizeGlyph(FontFamilyKind family, int weight,
                                                        int32_t size_px, uint32_t glyph_id);
    [[nodiscard]] const AtlasGlyph* getOrRasterizeGlyphByFace(uint8_t face_idx, int32_t size_px,
                                                              uint32_t glyph_id);

    [[nodiscard]] const std::vector<uint8_t>& atlasPixels() const noexcept { return atlas_; }
    [[nodiscard]] uint64_t atlasVersion() const noexcept { return atlas_version_; }
    [[nodiscard]] uint64_t atlasEpoch() const noexcept { return atlas_epoch_; }
    [[nodiscard]] bool takeAtlasDirtyRows(int32_t& out_y0, int32_t& out_y1) noexcept {
        if (dirty_y1_ <= dirty_y0_) return false;
        out_y0 = dirty_y0_;
        out_y1 = dirty_y1_;
        dirty_y0_ = kAtlasSize;
        dirty_y1_ = 0;
        return true;
    }
    [[nodiscard]] bool isReady() const noexcept { return initialized_; }

private:
    struct FaceSlot {
        FT_FaceRec_* ft_face{nullptr};
        hb_font_t* hb_font{nullptr};
        int32_t current_px{0};
    };

    struct GlyphKey {
        uint8_t face_idx{0};
        int32_t size_px{0};
        uint32_t glyph_id{0};
        bool operator==(const GlyphKey& o) const noexcept {
            return face_idx == o.face_idx && size_px == o.size_px && glyph_id == o.glyph_id;
        }
    };

    struct GlyphKeyHash {
        size_t operator()(const GlyphKey& k) const noexcept {
            return (static_cast<size_t>(k.face_idx) << 48) ^
                   (static_cast<size_t>(k.size_px) << 24) ^ static_cast<size_t>(k.glyph_id);
        }
    };

    uint8_t selectFaceIndex(FontFamilyKind family, int weight) const noexcept;
    bool loadFace(uint8_t slot_idx, const std::string& ttf_path);
    bool loadFaceFromMemory(uint8_t slot_idx, const uint8_t* data, size_t size);

    FT_LibraryRec_* ft_lib_{nullptr};
    hb_buffer_t* hb_buf_{nullptr};
    FaceSlot faces_[6]{}; // 0:Jost-Reg, 1:Jost-Med, 2:Jost-Semi, 3:Jost-Bold, 4:SpaceMono-Reg, 5:SpaceMono-Bold
    bool initialized_{false};

    std::vector<uint8_t> atlas_;
    int32_t shelf_x_{1};
    int32_t shelf_y_{1};
    int32_t shelf_h_{0};
    int32_t dirty_y0_{0};
    int32_t dirty_y1_{kAtlasSize};
    uint64_t atlas_version_{0};
    uint64_t atlas_epoch_{1};
    std::unordered_map<GlyphKey, AtlasGlyph, GlyphKeyHash> glyph_cache_;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
