#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "guik/core/irenderer.hpp"
#include "guik/core/primitives/widget.hpp"
#include "guik/core/signal.hpp"
#include "guik/core/task_pool.hpp"
#include "guik/core/types.hpp"

namespace gauderio::ui {

enum class PageFitMode : uint8_t {
    FitWidth = 0,
    FitPage,
    TwoPages,
    ContinuousVertical,
    CustomZoom
};

struct PageTileRequest {
    uint64_t doc_generation{0};
    int page_index{0};
    /// Normalized region within the FULL rotated page (0.0..1.0).
    RectF norm_region{0.0f, 0.0f, 1.0f, 1.0f};
    /// Desired pixel dimensions (always <= 2048x2048).
    int pixel_width{0};
    int pixel_height{0};
    /// True for low/base full-page fallback texture; false for sharp zoom tile.
    bool is_base_page{false};
};

struct PageTileImage {
    int width{0};
    int height{0};
    std::vector<uint8_t> rgba;

    [[nodiscard]] bool valid() const noexcept {
        return width > 0 && height > 0 &&
               rgba.size() >= static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    }
};

/// Abstract host-provided paged document source (zero PDF/MuPDF dependency in GUIK).
class IPagedDocumentSource {
public:
    virtual ~IPagedDocumentSource() = default;

    [[nodiscard]] virtual int pageCount() const = 0;

    /// Full rotated page size in logical points (e.g. 595 x 842 for A4).
    [[nodiscard]] virtual Vec2F pageSizePoints(int page_index) const = 0;

    /// Optional non-destructive visual crop rect in normalized full-rotated-page coordinates (0.0..1.0).
    [[nodiscard]] virtual RectF pageCropNorm(int /*page_index*/) const {
        return {0.0f, 0.0f, 1.0f, 1.0f};
    }

    /// Thread-safe background rasterizer. Must check `cancel.isCancelled()` periodically.
    [[nodiscard]] virtual PageTileImage renderRegion(const PageTileRequest& req,
                                                     const CancellationToken& cancel) = 0;
};

struct PagedViewportConfig {
    size_t max_vram_bytes{64u * 1024u * 1024u}; // Default 64 MB LRU budget
    size_t hard_cap_vram_bytes{96u * 1024u * 1024u};
    int tile_size_px{512};
    int max_texture_dim_px{2048};
    float page_gap_dp{14.0f};
    float min_zoom{0.25f};
    float max_zoom{4.00f};
    float dpi_scale{1.0f};
    bool cover_isolated_in_two_page{true};
    bool allow_left_drag_pan{true};
    size_t max_concurrent_jobs{3};
};

struct PageNormHit {
    int page_index{0};
    /// Normalized coordinates inside the FULL rotated page (0.0..1.0), immune to visual crop.
    Vec2F norm_pt{0.0f, 0.0f};
    /// Local screen coordinates.
    Vec2F screen_pt{0.0f, 0.0f};
};

struct PagePlacement {
    int page_index{0};
    /// Screen rectangle corresponding to the visible cropped area of the page.
    RectF visible_rect{};
    /// Screen rectangle corresponding to the FULL uncropped rotated page (may extend beyond visible_rect).
    RectF full_page_rect{};
    RectF crop_norm{0.0f, 0.0f, 1.0f, 1.0f};
};

/// Generic GPU-backed paged document viewport with tiled rendering, strict byte-budgeted
/// LRU VRAM eviction, crop-immune normalized coordinate transforms, and overlay paint hooks.
class PagedDocumentViewport : public Widget {
public:
    explicit PagedDocumentViewport(ApplicationContext* ctx = nullptr,
                                   PagedViewportConfig cfg = {});
    ~PagedDocumentViewport() override;

    void setSource(std::shared_ptr<IPagedDocumentSource> source);
    [[nodiscard]] std::shared_ptr<IPagedDocumentSource> source() const noexcept { return source_; }

    void setConfig(const PagedViewportConfig& cfg);
    [[nodiscard]] const PagedViewportConfig& config() const noexcept { return cfg_; }

    void setFitMode(PageFitMode mode);
    [[nodiscard]] PageFitMode fitMode() const noexcept { return fit_mode_; }

    void setZoom(float zoom, std::optional<Vec2F> anchor_screen = std::nullopt);
    [[nodiscard]] float zoom() const noexcept { return zoom_; }
    [[nodiscard]] float effectiveScale() const noexcept { return effective_scale_; }

    void setCurrentPage(int page_index, bool reset_scroll = true);
    [[nodiscard]] int currentPage() const noexcept { return current_page_; }
    [[nodiscard]] int pageCount() const noexcept { return page_count_; }

    void nextPage();
    void prevPage();

    /// Scroll offsets relative to the laid-out document view (logical dp).
    void setScrollOffset(Vec2F offset);
    [[nodiscard]] Vec2F scrollOffset() const noexcept { return scroll_; }

    /// Forces tile cache invalidation (e.g., after rotation/crop change).
    void invalidateCache();

    /// Releases all GPU textures and cancels all pending background requests.
    void clearCache();

    /// Computes screen placements for currently visible pages using the given viewport rect.
    [[nodiscard]] std::vector<PagePlacement> computeVisiblePlacements(RectF viewport) const;

    /// Converts a screen coordinate into normalized (0.0..1.0) FULL rotated page coordinates.
    [[nodiscard]] std::optional<PageNormHit> screenToPageNorm(Vec2F screen_pt) const;

    /// Converts normalized (0.0..1.0) FULL rotated page coordinates into screen coordinates.
    [[nodiscard]] std::optional<Vec2F> pageNormToScreen(int page_index, Vec2F norm_pt) const;

    /// Uploads completed background tile renders to GPU textures (callable synchronously in tests).
    void flushUploads();

    [[nodiscard]] size_t cachedTileCount() const noexcept { return tiles_.size(); }
    [[nodiscard]] size_t vramBytesUsed() const noexcept { return vram_bytes_used_; }
    [[nodiscard]] size_t inFlightCount() const noexcept { return in_flight_.size(); }

    /// Hook invoked on the UI thread after painting a page's tiles (for vector annotations, marks, etc.).
    std::function<void(DrawList&, const PagePlacement&)> onPaintPageOverlay;

    /// Optional hook for painting top-level viewport overlays (e.g. half-page divider, concert badges).
    std::function<void(DrawList&, RectF)> onPaintViewportOverlay;

    Signal<int> onPageChanged;
    Signal<float> onZoomChanged;
    Signal<PageNormHit, PointerButton> onPageClicked;

    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    [[nodiscard]] bool isFocusable() const noexcept override { return true; }
    void onPointerEvent(PointerEvent& ev) override;
    void onWheelEvent(WheelEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;

    /// Exposed for unit testing: deterministic LRU eviction prioritizing current+2 next+1 prev.
    void enforceVramBudgetForTest(int anchor_page);

private:
    struct TileKey {
        uint64_t doc_gen{0};
        int page_index{0};
        int zoom_bucket{0}; // quantized scale*16
        int tile_x{0};      // -1 for full base page
        int tile_y{0};      // -1 for full base page
        int tile_cols{1};
        int tile_rows{1};

        bool operator==(const TileKey& o) const noexcept {
            return doc_gen == o.doc_gen && page_index == o.page_index &&
                   zoom_bucket == o.zoom_bucket && tile_x == o.tile_x &&
                   tile_y == o.tile_y && tile_cols == o.tile_cols &&
                   tile_rows == o.tile_rows;
        }
    };

    struct TileKeyHash {
        size_t operator()(const TileKey& k) const noexcept {
            size_t h = std::hash<uint64_t>{}(k.doc_gen);
            h ^= (std::hash<int>{}(k.page_index) + 0x9e3779b9u + (h << 6) + (h >> 2));
            h ^= (std::hash<int>{}(k.zoom_bucket) + 0x9e3779b9u + (h << 6) + (h >> 2));
            h ^= (std::hash<int>{}(k.tile_x) + 0x9e3779b9u + (h << 6) + (h >> 2));
            h ^= (std::hash<int>{}(k.tile_y) + 0x9e3779b9u + (h << 6) + (h >> 2));
            h ^= (std::hash<int>{}(k.tile_cols) + 0x9e3779b9u + (h << 6) + (h >> 2));
            h ^= (std::hash<int>{}(k.tile_rows) + 0x9e3779b9u + (h << 6) + (h >> 2));
            return h;
        }
    };

    struct CachedTile {
        TextureHandle texture{0};
        int width{0};
        int height{0};
        size_t byte_size{0};
        uint64_t last_used{0};
        bool is_base_page{false};
    };

    struct InFlightJob {
        std::shared_ptr<CancellationToken> cancel;
    };

    struct ReadyTile {
        TileKey key;
        PageTileImage image;
        bool is_base_page{false};
    };

    [[nodiscard]] size_t effectiveBudgetBytes() const noexcept;
    [[nodiscard]] int pagePriority(int page_index, int anchor_page) const noexcept;
    [[nodiscard]] RectF normalizedCrop(int page_index) const;
    [[nodiscard]] Vec2F croppedPagePoints(int page_index) const;
    [[nodiscard]] float computeScaleForViewport(RectF viewport) const;
    void clampScroll(RectF viewport);
    void scheduleTile(const TileKey& key, const PageTileRequest& req);
    void cancelTilesOutside(const std::unordered_map<TileKey, bool, TileKeyHash>& wanted);
    void evictIfNeeded(int anchor_page);
    void paintPageTiles(DrawList& dl, const PagePlacement& pl);
    [[nodiscard]] const CachedTile* findBestBasePage(int page_index);
    [[nodiscard]] int zoomBucketForScale(float scale) const noexcept;

    PagedViewportConfig cfg_{};
    std::shared_ptr<IPagedDocumentSource> source_;
    int page_count_{0};
    int current_page_{0};
    PageFitMode fit_mode_{PageFitMode::FitPage};
    float zoom_{1.0f};
    float effective_scale_{1.0f};
    Vec2F scroll_{0.0f, 0.0f};

    bool panning_{false};
    Vec2F pan_last_pos_{0.0f, 0.0f};

    uint64_t doc_gen_{1};
    uint64_t clock_{0};
    size_t vram_bytes_used_{0};

    std::unordered_map<TileKey, CachedTile, TileKeyHash> tiles_;
    std::unordered_map<TileKey, InFlightJob, TileKeyHash> in_flight_;

    std::mutex ready_mutex_;
    std::vector<ReadyTile> ready_queue_;
    std::atomic<bool> upload_scheduled_{false};
    std::shared_ptr<std::atomic<bool>> alive_;
};

} // namespace gauderio::ui
