#include "guik/widgets/layout/paged_document_viewport.hpp"

#include "guik/core/application.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <span>

namespace gauderio::ui {

namespace {

constexpr float kDefaultPageW = 595.0f;
constexpr float kDefaultPageH = 842.0f;

// SDL keycode constants (keep header SDL-free)
constexpr uint32_t kKeyLeft = 0x40000050u;
constexpr uint32_t kKeyRight = 0x4000004fu;
constexpr uint32_t kKeyPageUp = 0x4000004bu;
constexpr uint32_t kKeyPageDown = 0x4000004eu;
constexpr uint32_t kKeyHome = 0x4000004au;
constexpr uint32_t kKeyEnd = 0x4000004du;

RectF sanitizeCrop(RectF c) {
    c.x = std::clamp(c.x, 0.0f, 0.95f);
    c.y = std::clamp(c.y, 0.0f, 0.95f);
    c.w = std::clamp(c.w, 0.05f, 1.0f - c.x);
    c.h = std::clamp(c.h, 0.05f, 1.0f - c.y);
    return c;
}

} // namespace

PagedDocumentViewport::PagedDocumentViewport(ApplicationContext* ctx, PagedViewportConfig cfg)
    : Widget(ctx), cfg_(cfg), alive_(std::make_shared<std::atomic<bool>>(true)) {}

PagedDocumentViewport::~PagedDocumentViewport() {
    alive_->store(false, std::memory_order_release);
    clearCache();
}

void PagedDocumentViewport::setSource(std::shared_ptr<IPagedDocumentSource> source) {
    clearCache();
    source_ = std::move(source);
    page_count_ = source_ ? std::max(0, source_->pageCount()) : 0;
    current_page_ = (page_count_ > 0) ? std::clamp(current_page_, 0, page_count_ - 1) : 0;
    scroll_ = {0.0f, 0.0f};
    ++doc_gen_;
    markVisualDirty();
}

void PagedDocumentViewport::setConfig(const PagedViewportConfig& cfg) {
    cfg_ = cfg;
    cfg_.tile_size_px = std::clamp(cfg_.tile_size_px, 128, 1024);
    cfg_.max_texture_dim_px = std::clamp(cfg_.max_texture_dim_px, 256, 2048);
    cfg_.min_zoom = std::max(0.10f, cfg_.min_zoom);
    cfg_.max_zoom = std::max(cfg_.min_zoom, cfg_.max_zoom);
    cfg_.dpi_scale = std::max(1.0f, cfg_.dpi_scale);
    evictIfNeeded(current_page_);
    markVisualDirty();
}

void PagedDocumentViewport::setFitMode(PageFitMode mode) {
    if (fit_mode_ == mode) return;
    fit_mode_ = mode;
    if (mode != PageFitMode::CustomZoom) {
        zoom_ = 1.0f;
    }
    scroll_ = {0.0f, 0.0f};
    markVisualDirty();
}

void PagedDocumentViewport::setZoom(float zoom, std::optional<Vec2F> anchor_screen) {
    const float clamped = std::clamp(zoom, cfg_.min_zoom, cfg_.max_zoom);
    const RectF vp = bounds();
    const float old_scale = (effective_scale_ > 0.001f) ? effective_scale_ : computeScaleForViewport(vp);
    fit_mode_ = PageFitMode::CustomZoom;
    zoom_ = clamped;
    const float new_scale = computeScaleForViewport(vp);

    if (anchor_screen && old_scale > 0.001f && !vp.empty()) {
        const Vec2F rel = *anchor_screen - Vec2F{vp.x + vp.w * 0.5f, vp.y + vp.h * 0.5f};
        const float ratio = new_scale / old_scale;
        scroll_.x = (scroll_.x + rel.x) * ratio - rel.x;
        scroll_.y = (scroll_.y + rel.y) * ratio - rel.y;
    }

    effective_scale_ = new_scale;
    clampScroll(vp);
    onZoomChanged.emit(zoom_);
    markVisualDirty();
}

void PagedDocumentViewport::setCurrentPage(int page_index, bool reset_scroll) {
    if (page_count_ <= 0) {
        current_page_ = 0;
        return;
    }
    const int clamped = std::clamp(page_index, 0, page_count_ - 1);
    const bool changed = (clamped != current_page_);
    current_page_ = clamped;
    if (reset_scroll) {
        scroll_ = {0.0f, 0.0f};
    }
    if (changed) {
        onPageChanged.emit(current_page_);
    }
    markVisualDirty();
}

void PagedDocumentViewport::nextPage() {
    if (page_count_ <= 0) return;
    int step = 1;
    if (fit_mode_ == PageFitMode::TwoPages) {
        step = (cfg_.cover_isolated_in_two_page && current_page_ == 0) ? 1 : 2;
    }
    setCurrentPage(current_page_ + step, true);
}

void PagedDocumentViewport::prevPage() {
    if (page_count_ <= 0) return;
    int step = 1;
    if (fit_mode_ == PageFitMode::TwoPages) {
        if (cfg_.cover_isolated_in_two_page && current_page_ == 1) {
            step = 1;
        } else {
            step = 2;
        }
    }
    setCurrentPage(current_page_ - step, true);
}

void PagedDocumentViewport::setScrollOffset(Vec2F offset) {
    scroll_ = offset;
    clampScroll(bounds());
    markVisualDirty();
}

void PagedDocumentViewport::invalidateCache() {
    clearCache();
    ++doc_gen_;
    markVisualDirty();
}

void PagedDocumentViewport::clearCache() {
    for (auto& [k, job] : in_flight_) {
        if (job.cancel) job.cancel->cancel();
    }
    in_flight_.clear();

    {
        std::lock_guard<std::mutex> lock(ready_mutex_);
        ready_queue_.clear();
    }
    upload_scheduled_.store(false, std::memory_order_release);

    if (auto* ctx = context()) {
        if (auto* r = ctx->renderer()) {
            for (auto& [k, tile] : tiles_) {
                if (tile.texture != 0) {
                    r->destroyTexture(tile.texture);
                }
            }
        }
    }
    tiles_.clear();
    vram_bytes_used_ = 0;
}

size_t PagedDocumentViewport::effectiveBudgetBytes() const noexcept {
    const size_t cap = std::max<size_t>(4u * 1024u * 1024u, cfg_.hard_cap_vram_bytes);
    return std::clamp(cfg_.max_vram_bytes, static_cast<size_t>(4u * 1024u * 1024u), cap);
}

int PagedDocumentViewport::pagePriority(int page_index, int anchor_page) const noexcept {
    // Lower number = higher priority to keep in VRAM.
    // Retain current page, 2 next pages, and 1 previous page preferentially.
    if (page_index == anchor_page) return 0;
    if (page_index == anchor_page + 1) return 1;
    if (page_index == anchor_page - 1) return 2;
    if (page_index == anchor_page + 2) return 3;
    return 10 + std::abs(page_index - anchor_page);
}

RectF PagedDocumentViewport::normalizedCrop(int page_index) const {
    if (!source_ || page_index < 0 || page_index >= page_count_) {
        return {0.0f, 0.0f, 1.0f, 1.0f};
    }
    return sanitizeCrop(source_->pageCropNorm(page_index));
}

Vec2F PagedDocumentViewport::croppedPagePoints(int page_index) const {
    Vec2F full{kDefaultPageW, kDefaultPageH};
    if (source_ && page_index >= 0 && page_index < page_count_) {
        const Vec2F s = source_->pageSizePoints(page_index);
        if (s.x > 1.0f && s.y > 1.0f) full = s;
    }
    const RectF crop = normalizedCrop(page_index);
    return {full.x * crop.w, full.y * crop.h};
}

float PagedDocumentViewport::computeScaleForViewport(RectF viewport) const {
    if (viewport.empty() || page_count_ <= 0) return zoom_;
    const float pad = cfg_.page_gap_dp;
    const float avail_w = std::max(40.0f, viewport.w - pad * 2.0f);
    const float avail_h = std::max(40.0f, viewport.h - pad * 2.0f);
    const Vec2F cur_pt = croppedPagePoints(current_page_);

    switch (fit_mode_) {
        case PageFitMode::FitWidth:
        case PageFitMode::ContinuousVertical:
            return std::clamp(avail_w / cur_pt.x, 0.1f, 8.0f);
        case PageFitMode::FitPage: {
            const float sx = avail_w / cur_pt.x;
            const float sy = avail_h / cur_pt.y;
            return std::clamp(std::min(sx, sy), 0.1f, 8.0f);
        }
        case PageFitMode::TwoPages: {
            const bool isolated = cfg_.cover_isolated_in_two_page && current_page_ == 0;
            if (isolated || current_page_ + 1 >= page_count_) {
                const float sx = avail_w / cur_pt.x;
                const float sy = avail_h / cur_pt.y;
                return std::clamp(std::min(sx, sy), 0.1f, 8.0f);
            }
            const Vec2F next_pt = croppedPagePoints(current_page_ + 1);
            const float total_w = cur_pt.x + next_pt.x;
            const float max_h = std::max(cur_pt.y, next_pt.y);
            const float sx = std::max(40.0f, avail_w - pad) / total_w;
            const float sy = avail_h / max_h;
            return std::clamp(std::min(sx, sy), 0.1f, 8.0f);
        }
        case PageFitMode::CustomZoom: {
            const float base_fit = std::min(avail_w / cur_pt.x, avail_h / cur_pt.y);
            return std::clamp(base_fit * zoom_, 0.1f, 12.0f);
        }
    }
    return 1.0f;
}

std::vector<PagePlacement> PagedDocumentViewport::computeVisiblePlacements(RectF viewport) const {
    std::vector<PagePlacement> out;
    if (!source_ || page_count_ <= 0 || viewport.empty()) return out;

    const float scale = computeScaleForViewport(viewport);
    const float gap = cfg_.page_gap_dp;

    auto makePlacement = [&](int idx, float x, float y) -> PagePlacement {
        const RectF crop = normalizedCrop(idx);
        const Vec2F full_pt = source_->pageSizePoints(idx);
        const float fw = std::max(1.0f, full_pt.x) * scale;
        const float fh = std::max(1.0f, full_pt.y) * scale;
        const float vw = fw * crop.w;
        const float vh = fh * crop.h;
        PagePlacement pl;
        pl.page_index = idx;
        pl.crop_norm = crop;
        pl.visible_rect = {x, y, vw, vh};
        pl.full_page_rect = {x - fw * crop.x, y - fh * crop.y, fw, fh};
        return pl;
    };

    if (fit_mode_ == PageFitMode::TwoPages) {
        const bool isolated = cfg_.cover_isolated_in_two_page && current_page_ == 0;
        const int left_idx = current_page_;
        const bool has_right = !isolated && (left_idx + 1 < page_count_);
        const Vec2F l_pt = croppedPagePoints(left_idx);
        const float lw = l_pt.x * scale;
        const float lh = l_pt.y * scale;
        if (!has_right) {
            const float x = viewport.x + (viewport.w - lw) * 0.5f - scroll_.x;
            const float y = viewport.y + (viewport.h - lh) * 0.5f - scroll_.y;
            out.push_back(makePlacement(left_idx, x, y));
        } else {
            const Vec2F r_pt = croppedPagePoints(left_idx + 1);
            const float rw = r_pt.x * scale;
            const float rh = r_pt.y * scale;
            const float total_w = lw + gap + rw;
            const float max_h = std::max(lh, rh);
            const float start_x = viewport.x + (viewport.w - total_w) * 0.5f - scroll_.x;
            const float start_y = viewport.y + (viewport.h - max_h) * 0.5f - scroll_.y;
            out.push_back(makePlacement(left_idx, start_x, start_y + (max_h - lh) * 0.5f));
            out.push_back(makePlacement(left_idx + 1, start_x + lw + gap, start_y + (max_h - rh) * 0.5f));
        }
        return out;
    }

    if (fit_mode_ == PageFitMode::ContinuousVertical) {
        float y = viewport.y + gap - scroll_.y;
        for (int i = 0; i < page_count_; ++i) {
            const Vec2F pt = croppedPagePoints(i);
            const float pw = pt.x * scale;
            const float ph = pt.y * scale;
            const float x = viewport.x + (viewport.w - pw) * 0.5f - scroll_.x;
            if (y + ph >= viewport.y - ph && y <= viewport.bottom() + ph) {
                out.push_back(makePlacement(i, x, y));
            }
            y += ph + gap;
            if (y > viewport.bottom() + viewport.h) break;
        }
        return out;
    }

    // Single page modes (FitPage, FitWidth, CustomZoom)
    const Vec2F pt = croppedPagePoints(current_page_);
    const float pw = pt.x * scale;
    const float ph = pt.y * scale;
    const float x = viewport.x + (viewport.w - pw) * 0.5f - scroll_.x;
    const float y = (ph <= viewport.h)
        ? (viewport.y + (viewport.h - ph) * 0.5f - scroll_.y)
        : (viewport.y + gap - scroll_.y);
    out.push_back(makePlacement(current_page_, x, y));
    return out;
}

std::optional<PageNormHit> PagedDocumentViewport::screenToPageNorm(Vec2F screen_pt) const {
    const auto placements = computeVisiblePlacements(bounds());
    for (const auto& pl : placements) {
        if (!pl.visible_rect.contains(screen_pt)) continue;
        if (pl.full_page_rect.w <= 1.0f || pl.full_page_rect.h <= 1.0f) continue;
        const float nx = std::clamp((screen_pt.x - pl.full_page_rect.x) / pl.full_page_rect.w, 0.0f, 1.0f);
        const float ny = std::clamp((screen_pt.y - pl.full_page_rect.y) / pl.full_page_rect.h, 0.0f, 1.0f);
        return PageNormHit{pl.page_index, {nx, ny}, screen_pt};
    }
    return std::nullopt;
}

std::optional<Vec2F> PagedDocumentViewport::pageNormToScreen(int page_index, Vec2F norm_pt) const {
    const auto placements = computeVisiblePlacements(bounds());
    for (const auto& pl : placements) {
        if (pl.page_index != page_index) continue;
        return Vec2F{
            pl.full_page_rect.x + norm_pt.x * pl.full_page_rect.w,
            pl.full_page_rect.y + norm_pt.y * pl.full_page_rect.h
        };
    }
    return std::nullopt;
}

void PagedDocumentViewport::clampScroll(RectF viewport) {
    if (viewport.empty() || page_count_ <= 0) {
        scroll_ = {0.0f, 0.0f};
        return;
    }
    if (fit_mode_ == PageFitMode::ContinuousVertical) {
        const float scale = computeScaleForViewport(viewport);
        const float gap = cfg_.page_gap_dp;
        float total_h = gap;
        for (int i = 0; i < page_count_; ++i) {
            total_h += croppedPagePoints(i).y * scale + gap;
        }
        const float max_y = std::max(0.0f, total_h - viewport.h);
        scroll_.y = std::clamp(scroll_.y, 0.0f, max_y);
        scroll_.x = std::clamp(scroll_.x, -viewport.w * 0.5f, viewport.w * 0.5f);
        return;
    }

    const float scale = computeScaleForViewport(viewport);
    const Vec2F pt = croppedPagePoints(current_page_);
    const float pw = pt.x * scale;
    const float ph = pt.y * scale;
    const float max_x = std::max(0.0f, (pw - viewport.w) * 0.5f + cfg_.page_gap_dp);
    const float max_y = (ph <= viewport.h) ? 0.0f : std::max(0.0f, ph - viewport.h + cfg_.page_gap_dp * 2.0f);
    scroll_.x = std::clamp(scroll_.x, -max_x, max_x);
    scroll_.y = std::clamp(scroll_.y, -max_y * 0.5f, max_y);
}

int PagedDocumentViewport::zoomBucketForScale(float scale) const noexcept {
    return std::max(1, static_cast<int>(std::round(scale * cfg_.dpi_scale * 16.0f)));
}

void PagedDocumentViewport::scheduleTile(const TileKey& key, const PageTileRequest& req) {
    if (!source_ || tiles_.contains(key) || in_flight_.contains(key)) return;
    if (in_flight_.size() >= std::max<size_t>(1, cfg_.max_concurrent_jobs)) return;

    auto cancel = std::make_shared<CancellationToken>();
    in_flight_.emplace(key, InFlightJob{cancel});

    auto src = source_;
    auto alive = alive_;
    PageTileRequest req_copy = req;
    TileKey key_copy = key;

    auto work = [this, alive, src, req_copy, key_copy, cancel]() mutable {
        if (!alive->load(std::memory_order_acquire) || cancel->isCancelled()) return;
        PageTileImage img = src->renderRegion(req_copy, *cancel);
        if (!alive->load(std::memory_order_acquire) || cancel->isCancelled()) return;

        {
            std::lock_guard<std::mutex> lock(ready_mutex_);
            ready_queue_.push_back(ReadyTile{key_copy, std::move(img), req_copy.is_base_page});
        }

        if (auto* ctx = context()) {
            bool expected = false;
            if (upload_scheduled_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                ctx->mainExecutor().post([this, alive]() {
                    if (!alive->load(std::memory_order_acquire)) return;
                    upload_scheduled_.store(false, std::memory_order_release);
                    flushUploads();
                });
            }
        }
    };

    if (auto* ctx = context()) {
        ctx->taskPool().submitTask(
            TaskPriority::High,
            "PageTile",
            [work](const CancellationToken&, std::function<void(TaskProgress)>) mutable {
                work();
            });
    } else {
        work();
        flushUploads();
    }
}

void PagedDocumentViewport::cancelTilesOutside(const std::unordered_map<TileKey, bool, TileKeyHash>& wanted) {
    for (auto it = in_flight_.begin(); it != in_flight_.end();) {
        if (!wanted.contains(it->first)) {
            if (it->second.cancel) it->second.cancel->cancel();
            it = in_flight_.erase(it);
        } else {
            ++it;
        }
    }
}

void PagedDocumentViewport::flushUploads() {
    std::vector<ReadyTile> batch;
    {
        std::lock_guard<std::mutex> lock(ready_mutex_);
        batch.swap(ready_queue_);
    }
    if (batch.empty()) return;

    IRenderer* renderer = context() ? context()->renderer() : nullptr;
    for (auto& ready : batch) {
        in_flight_.erase(ready.key);
        if (ready.key.doc_gen != doc_gen_) continue;
        if (!ready.image.valid()) continue;
        if (tiles_.contains(ready.key)) continue;

        TextureHandle tex = 0;
        if (renderer) {
            tex = renderer->createTextureRgba8(ready.image.width, ready.image.height, ready.image.rgba);
            if (tex == 0) continue;
        }
        const size_t bytes = static_cast<size_t>(ready.image.width) *
                             static_cast<size_t>(ready.image.height) * 4u;
        CachedTile tile;
        tile.texture = tex;
        tile.width = ready.image.width;
        tile.height = ready.image.height;
        tile.byte_size = bytes;
        tile.last_used = ++clock_;
        tile.is_base_page = ready.is_base_page;
        tiles_.emplace(ready.key, tile);
        vram_bytes_used_ += bytes;
    }

    evictIfNeeded(current_page_);
    markVisualDirty();
}

void PagedDocumentViewport::enforceVramBudgetForTest(int anchor_page) {
    evictIfNeeded(anchor_page);
}

void PagedDocumentViewport::evictIfNeeded(int anchor_page) {
    const size_t budget = effectiveBudgetBytes();
    if (vram_bytes_used_ <= budget) return;

    IRenderer* renderer = context() ? context()->renderer() : nullptr;
    while (vram_bytes_used_ > budget && !tiles_.empty()) {
        auto victim = tiles_.end();
        int worst_prio = -1;
        uint64_t oldest_use = std::numeric_limits<uint64_t>::max();

        for (auto it = tiles_.begin(); it != tiles_.end(); ++it) {
            const int prio = pagePriority(it->first.page_index, anchor_page);
            // Evict lowest-priority (highest prio number) first; break ties by LRU timestamp.
            if (prio > worst_prio || (prio == worst_prio && it->second.last_used < oldest_use)) {
                worst_prio = prio;
                oldest_use = it->second.last_used;
                victim = it;
            }
        }
        if (victim == tiles_.end()) break;
        if (victim->second.texture != 0 && renderer) {
            renderer->destroyTexture(victim->second.texture);
        }
        vram_bytes_used_ = (vram_bytes_used_ >= victim->second.byte_size)
            ? (vram_bytes_used_ - victim->second.byte_size)
            : 0;
        tiles_.erase(victim);
    }
}

const PagedDocumentViewport::CachedTile* PagedDocumentViewport::findBestBasePage(int page_index) {
    const CachedTile* best = nullptr;
    int best_area = -1;
    for (auto& [k, tile] : tiles_) {
        if (k.doc_gen != doc_gen_ || k.page_index != page_index || !tile.is_base_page) continue;
        const int area = tile.width * tile.height;
        if (area > best_area) {
            best_area = area;
            best = &tile;
        }
    }
    return best;
}

void PagedDocumentViewport::paintPageTiles(DrawList& dl, const PagePlacement& pl) {
    const RectF vp = bounds();
    if (!pl.visible_rect.intersects(vp)) return;

    // White sheet background + subtle border shadow
    dl.drawRoundedRect(pl.visible_rect, CornerRadii::all(2.0f), Color::fromHex("#FFFFFF"));

    const float px_w = std::ceil(pl.full_page_rect.w * cfg_.dpi_scale);
    const float px_h = std::ceil(pl.full_page_rect.h * cfg_.dpi_scale);
    const int max_dim = std::clamp(cfg_.max_texture_dim_px, 256, 2048);
    const int tile_px = std::clamp(cfg_.tile_size_px, 128, 1024);

    std::unordered_map<TileKey, bool, TileKeyHash> wanted;

    // 1. Always keep/request a base full-page fallback texture within max_dim (capped at 1024 for fast load)
    const float base_scale = std::min(1.0f, 1024.0f / std::max(1.0f, std::max(px_w, px_h)));
    const int base_w = std::max(16, std::min(max_dim, static_cast<int>(std::round(px_w * base_scale))));
    const int base_h = std::max(16, std::min(max_dim, static_cast<int>(std::round(px_h * base_scale))));
    TileKey base_key{doc_gen_, pl.page_index, 0, -1, -1, 1, 1};
    wanted.emplace(base_key, true);

    if (const auto* base = findBestBasePage(pl.page_index)) {
        // Draw visible crop portion of base full-page texture
        if (base->texture != 0) {
            dl.drawImage(pl.visible_rect, base->texture, 0.0f, pl.crop_norm, Color::white());
        }
        const_cast<CachedTile*>(base)->last_used = ++clock_;
    } else {
        PageTileRequest req;
        req.doc_generation = doc_gen_;
        req.page_index = pl.page_index;
        req.norm_region = {0.0f, 0.0f, 1.0f, 1.0f};
        req.pixel_width = base_w;
        req.pixel_height = base_h;
        req.is_base_page = true;
        scheduleTile(base_key, req);
    }

    // 2. If zoomed larger than a single max_dim texture, request visible 512x512 tiles
    if (px_w > static_cast<float>(max_dim) || px_h > static_cast<float>(max_dim)) {
        const int cols = std::max(1, static_cast<int>(std::ceil(px_w / static_cast<float>(tile_px))));
        const int rows = std::max(1, static_cast<int>(std::ceil(px_h / static_cast<float>(tile_px))));
        const int bucket = zoomBucketForScale(effective_scale_);

        const RectF vis = pl.visible_rect.intersected(vp);
        for (int ty = 0; ty < rows; ++ty) {
            for (int tx = 0; tx < cols; ++tx) {
                const float nx0 = static_cast<float>(tx) / static_cast<float>(cols);
                const float ny0 = static_cast<float>(ty) / static_cast<float>(rows);
                const float nx1 = static_cast<float>(tx + 1) / static_cast<float>(cols);
                const float ny1 = static_cast<float>(ty + 1) / static_cast<float>(rows);

                RectF tile_screen{
                    pl.full_page_rect.x + nx0 * pl.full_page_rect.w,
                    pl.full_page_rect.y + ny0 * pl.full_page_rect.h,
                    (nx1 - nx0) * pl.full_page_rect.w,
                    (ny1 - ny0) * pl.full_page_rect.h
                };
                if (!tile_screen.intersects(vis)) continue;

                TileKey tkey{doc_gen_, pl.page_index, bucket, tx, ty, cols, rows};
                wanted.emplace(tkey, true);

                auto it = tiles_.find(tkey);
                if (it != tiles_.end()) {
                    it->second.last_used = ++clock_;
                    if (it->second.texture != 0) {
                        dl.drawImage(tile_screen, it->second.texture, 0.0f, {0.0f, 0.0f, 1.0f, 1.0f},
                                     Color::white());
                    }
                } else {
                    PageTileRequest req;
                    req.doc_generation = doc_gen_;
                    req.page_index = pl.page_index;
                    req.norm_region = {nx0, ny0, nx1 - nx0, ny1 - ny0};
                    req.pixel_width = std::clamp(static_cast<int>(std::round((nx1 - nx0) * px_w)), 16, max_dim);
                    req.pixel_height = std::clamp(static_cast<int>(std::round((ny1 - ny0) * px_h)), 16, max_dim);
                    req.is_base_page = false;
                    scheduleTile(tkey, req);
                }
            }
        }
    }

    // Cancel off-screen requests when not in continuous multi-page pass
    if (fit_mode_ != PageFitMode::ContinuousVertical) {
        cancelTilesOutside(wanted);
    }

    // Overlay hook (annotations, stamps, jump links)
    if (onPaintPageOverlay) {
        dl.pushClip(pl.visible_rect);
        onPaintPageOverlay(dl, pl);
        dl.popClip();
    }
}

void PagedDocumentViewport::onRender(DrawList& dl, const ThemeTokens& theme) {
    const RectF vp = bounds();
    if (vp.empty()) return;

    dl.drawRoundedRect(vp, CornerRadii::all(0.0f), theme.color.bg.canvas);
    if (!source_ || page_count_ <= 0) return;

    effective_scale_ = computeScaleForViewport(vp);
    dl.pushClip(vp);

    const auto placements = computeVisiblePlacements(vp);
    for (const auto& pl : placements) {
        paintPageTiles(dl, pl);
    }

    if (onPaintViewportOverlay) {
        onPaintViewportOverlay(dl, vp);
    }

    dl.popClip();
}

void PagedDocumentViewport::onPointerEvent(PointerEvent& ev) {
    if (ev.kind == PointerEventKind::Down) {
        if (ev.button == PointerButton::Middle ||
            (ev.button == PointerButton::Left && cfg_.allow_left_drag_pan)) {
            panning_ = true;
            pan_last_pos_ = ev.pos;
        }
        if (auto hit = screenToPageNorm(ev.pos)) {
            onPageClicked.emit(*hit, ev.button);
        }
        ev.consume();
        return;
    }

    if (ev.kind == PointerEventKind::Move && panning_) {
        const Vec2F delta = ev.pos - pan_last_pos_;
        pan_last_pos_ = ev.pos;
        scroll_.x -= delta.x;
        scroll_.y -= delta.y;
        clampScroll(bounds());
        markVisualDirty();
        ev.consume();
        return;
    }

    if (ev.kind == PointerEventKind::Up) {
        panning_ = false;
    }
}

void PagedDocumentViewport::onWheelEvent(WheelEvent& ev) {
    const bool ctrl = hasMod(ev.mods, KeyMod::Ctrl);
    if (ctrl) {
        const float factor = (ev.scroll_delta.y > 0.0f) ? 1.15f : (1.0f / 1.15f);
        setZoom(zoom_ * factor, ev.pos);
        ev.consume();
        return;
    }

    if (fit_mode_ == PageFitMode::ContinuousVertical ||
        fit_mode_ == PageFitMode::FitWidth ||
        fit_mode_ == PageFitMode::CustomZoom) {
        scroll_.y -= ev.scroll_delta.y * 56.0f;
        scroll_.x -= ev.scroll_delta.x * 56.0f;
        clampScroll(bounds());
        markVisualDirty();
        ev.consume();
        return;
    }

    // In FitPage / TwoPages mode, scroll flips pages cleanly
    if (ev.scroll_delta.y < -0.1f) {
        nextPage();
        ev.consume();
    } else if (ev.scroll_delta.y > 0.1f) {
        prevPage();
        ev.consume();
    }
}

void PagedDocumentViewport::onKeyEvent(KeyEvent& ev) {
    if (!ev.pressed) return;
    switch (ev.keycode) {
        case kKeyPageDown:
        case kKeyRight:
            nextPage();
            ev.consume();
            break;
        case kKeyPageUp:
        case kKeyLeft:
            prevPage();
            ev.consume();
            break;
        case kKeyHome:
            setCurrentPage(0, true);
            ev.consume();
            break;
        case kKeyEnd:
            setCurrentPage(page_count_ - 1, true);
            ev.consume();
            break;
        default:
            break;
    }
}

} // namespace gauderio::ui
