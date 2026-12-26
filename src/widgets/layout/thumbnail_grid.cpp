#include "guik/widgets/layout/async_thumbnail_cache.hpp"
#include "guik/widgets/layout/layout_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/render/offscreen_renderer.hpp"
#include "layout_internal.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

// 25. ThumbnailGrid (2D Grid / 1D Filmstrip Virtualized Media View with Multi-Select, Marquee Drag, and Keyboard Nav)
ThumbnailGrid::ThumbnailGrid(ApplicationContext* ctx) : VirtualScrollView(ctx) {
    clip_children_ = true;
    auto_content_size_ = false;
}

ThumbnailGrid::~ThumbnailGrid() {
    if (thumb_cache_) {
        thumb_cache_->detachGrid(this);
        thumb_cache_ = nullptr;
    }
}

std::string ThumbnailGrid::effectiveThumbKey(const ThumbnailItem& item) {
    return item.thumbnail_key.empty() ? item.thumbnail_path : item.thumbnail_key;
}

void ThumbnailGrid::setThumbnailCache(AsyncThumbnailCache* cache) {
    if (thumb_cache_ == cache) return;
    if (thumb_cache_) thumb_cache_->detachGrid(this);
    thumb_cache_ = cache;
    if (thumb_cache_) {
        thumb_cache_->attachGrid(this);
        for (auto& it : items_) {
            const std::string key = effectiveThumbKey(it);
            if (!key.empty()) {
                const auto hit = thumb_cache_->lookup(key);
                if (hit.texture != 0) {
                    it.texture = hit.texture;
                    it.texture_size = hit.pixel_size;
                }
            }
        }
        const auto vis = computeVisibleRange();
        requestRangeFromCache(vis.first_index, vis.last_index);
    }
    markVisualDirty();
}

void ThumbnailGrid::applyCachedThumbnail(std::string_view key, uint64_t id,
                                         TextureHandle tex, Vec2I pixel_size) {
    const int32_t idx = indexOfId(id);
    if (idx >= 0 && static_cast<size_t>(idx) < items_.size()) {
        auto& it = items_[static_cast<size_t>(idx)];
        const std::string eff = effectiveThumbKey(it);
        if (key.empty() || eff == key) {
            it.texture = tex;
            it.texture_size = pixel_size;
            markVisualDirty();
            return;
        }
    }
    if (!key.empty()) {
        bool changed = false;
        for (auto& it : items_) {
            if (effectiveThumbKey(it) == key) {
                it.texture = tex;
                it.texture_size = pixel_size;
                changed = true;
            }
        }
        if (changed) markVisualDirty();
    }
}

void ThumbnailGrid::appendActiveThumbnailKeys(std::unordered_set<std::string>& out_keys) const {
    if (items_.empty()) return;
    const auto vis = computeVisibleRange();
    const size_t overscan = thumb_cache_ ? thumb_cache_->config().overscan_items : 0;
    const size_t first = (vis.first_index > overscan) ? (vis.first_index - overscan) : 0;
    const size_t last = std::min(items_.size(), vis.last_index + overscan);
    for (size_t i = first; i < last; ++i) {
        const std::string key = effectiveThumbKey(items_[i]);
        if (!key.empty()) out_keys.insert(key);
    }
}

void ThumbnailGrid::requestRangeFromCache(size_t first, size_t last) {
    if (!thumb_cache_ || items_.empty()) return;
    const size_t overscan = thumb_cache_->config().overscan_items;
    const size_t lo = (first > overscan) ? (first - overscan) : 0;
    const size_t hi = std::min(items_.size(), last + overscan);
    float dpi = 1.0f;
    if (ctx_ && !ctx_->windows().windows().empty() && ctx_->windows().windows().front()) {
        dpi = ctx_->windows().windows().front()->effectiveDpiScale();
    }
    const int32_t dim = thumb_cache_->targetThumbPx(cell_w_, cell_h_, dpi);
    // Request visible items with high priority (LIFO: push from end to start so `first` pops first).
    for (size_t i = hi; i > lo; --i) {
        const auto& it = items_[i - 1];
        const std::string key = effectiveThumbKey(it);
        if (key.empty() || it.texture != 0) continue;
        const bool is_vis = ((i - 1) >= first && (i - 1) < last);
        ThumbnailRequest req{};
        req.key = key;
        req.file_path = it.thumbnail_path;
        req.max_width = dim;
        req.max_height = dim;
        req.user_id = it.id;
        req.sub_index = it.thumbnail_sub_index;
        thumb_cache_->request(req, is_vis);
    }
}

void ThumbnailGrid::setLayoutMode(ThumbnailLayoutMode mode) {
    if (layout_mode_ == mode) return;
    layout_mode_ = mode;
    if (layout_mode_ == ThumbnailLayoutMode::Filmstrip) {
        setScrollXEnabled(true);
        setScrollYEnabled(false);
    } else {
        setScrollXEnabled(false);
        setScrollYEnabled(true);
    }
    setScrollOffset({0.0f, 0.0f});
    recomputeGridMetrics();
    markLayoutDirty();
    markVisualDirty();
}

void ThumbnailGrid::applyStyleToYoga() {
    VirtualScrollView::applyStyleToYoga();
    if (yg_node_ && layout_mode_ == ThumbnailLayoutMode::Filmstrip &&
        style_.height < 0.0f && style_.flex_grow <= 0.0f) {
        YGNodeStyleSetHeight(yg_node_, std::max(84.0f, cell_h_ + 20.0f));
    }
}

size_t ThumbnailGrid::computeColumns() const noexcept {
    if (layout_mode_ == ThumbnailLayoutMode::Filmstrip) {
        return std::max<size_t>(1, items_.size());
    }
    const float avail = std::max(cell_w_, bounds_.w - 16.0f);
    return std::max<size_t>(1, static_cast<size_t>((avail + cell_gap_) / (cell_w_ + cell_gap_)));
}

float ThumbnailGrid::effectiveCellHeight() const noexcept {
    if (layout_mode_ == ThumbnailLayoutMode::Filmstrip && bounds_.h > 0.0f) {
        return std::min(cell_h_, std::max(44.0f, bounds_.h - 16.0f));
    }
    return cell_h_;
}

void ThumbnailGrid::recomputeGridMetrics() {
    if (layout_mode_ == ThumbnailLayoutMode::Filmstrip) {
        const float step_x = cell_w_ + cell_gap_;
        const float content_w = items_.empty()
            ? 0.0f
            : (16.0f + static_cast<float>(items_.size()) * step_x - cell_gap_);
        item_count_ = items_.size();
        columns_ = std::max<size_t>(1, items_.size());
        setContentSize({content_w, bounds_.h});
        return;
    }
    const size_t cols = computeColumns();
    setUniformItemCount(items_.size(), cell_h_ + cell_gap_, cols);
}

int32_t ThumbnailGrid::indexOfId(uint64_t id) const noexcept {
    if (id == 0) return -1;
    const auto it = id_to_index_.find(id);
    return (it != id_to_index_.end()) ? static_cast<int32_t>(it->second) : -1;
}

Vec2F ThumbnailGrid::screenToContent(Vec2F pos) const noexcept {
    return {pos.x - bounds_.x + scroll_offset_.x, pos.y - bounds_.y + scroll_offset_.y};
}

RectF ThumbnailGrid::tileContentRect(size_t idx) const noexcept {
    const float step_x = cell_w_ + cell_gap_;
    if (layout_mode_ == ThumbnailLayoutMode::Filmstrip) {
        return {8.0f + static_cast<float>(idx) * step_x, 6.0f, cell_w_, effectiveCellHeight()};
    }
    const size_t cols = computeColumns();
    const size_t r = idx / cols;
    const size_t c = idx % cols;
    const float step_y = cell_h_ + cell_gap_;
    return {8.0f + static_cast<float>(c) * step_x, 8.0f + static_cast<float>(r) * step_y, cell_w_, cell_h_};
}

int32_t ThumbnailGrid::hitTile(Vec2F pos) const noexcept {
    if (items_.empty() || !bounds_.contains(pos)) return -1;
    const float step_x = cell_w_ + cell_gap_;
    const float rx = pos.x - (bounds_.x + 8.0f) + scroll_offset_.x;
    if (layout_mode_ == ThumbnailLayoutMode::Filmstrip) {
        const float eff_h = effectiveCellHeight();
        const float ry = pos.y - (bounds_.y + 6.0f);
        if (rx < 0.0f || ry < 0.0f || ry > eff_h) return -1;
        const size_t idx = static_cast<size_t>(rx / step_x);
        if (idx >= items_.size()) return -1;
        if ((rx - static_cast<float>(idx) * step_x) > cell_w_) return -1;
        return static_cast<int32_t>(idx);
    }
    const size_t cols = computeColumns();
    const float step_y = cell_h_ + cell_gap_;
    const float ry = pos.y - (bounds_.y + 8.0f) + scroll_offset_.y;
    if (rx < 0.0f || ry < 0.0f) return -1;
    const size_t c = static_cast<size_t>(rx / step_x);
    const size_t r = static_cast<size_t>(ry / step_y);
    if (c >= cols) return -1;
    const float lx = rx - static_cast<float>(c) * step_x;
    const float ly = ry - static_cast<float>(r) * step_y;
    if (lx > cell_w_ || ly > cell_h_) return -1;
    const size_t idx = r * cols + c;
    return (idx < items_.size()) ? static_cast<int32_t>(idx) : -1;
}

VisibleRange ThumbnailGrid::computeVisibleRange() const noexcept {
    if (layout_mode_ == ThumbnailLayoutMode::Filmstrip) {
        if (items_.empty() || bounds_.w <= 0.0f) return {};
        const float step_x = cell_w_ + cell_gap_;
        const size_t first = static_cast<size_t>(std::max(0.0f, std::floor((scroll_offset_.x - 8.0f) / step_x)));
        const size_t last = std::min(items_.size(),
                                     static_cast<size_t>(std::ceil((scroll_offset_.x + bounds_.w) / step_x)) + 1);
        return {first, last, 6.0f};
    }
    return visibleRange(1);
}

void ThumbnailGrid::ensureIndexVisible(size_t idx) {
    if (idx >= items_.size()) return;
    if (layout_mode_ == ThumbnailLayoutMode::Filmstrip) {
        if (bounds_.w <= 0.0f) return;
        const float step_x = cell_w_ + cell_gap_;
        const float x0 = 8.0f + static_cast<float>(idx) * step_x;
        const float x1 = x0 + cell_w_;
        if (x0 < scroll_offset_.x) {
            setScrollOffset({std::max(0.0f, x0 - 8.0f), scroll_offset_.y});
        } else if (x1 > scroll_offset_.x + bounds_.w - 8.0f) {
            setScrollOffset({std::max(0.0f, x1 - bounds_.w + 16.0f), scroll_offset_.y});
        }
        return;
    }
    if (bounds_.h <= 0.0f) return;
    const size_t cols = computeColumns();
    const size_t row = idx / cols;
    const float step_y = cell_h_ + cell_gap_;
    const float top = 8.0f + static_cast<float>(row) * step_y;
    const float bot = top + cell_h_;
    if (top < scroll_offset_.y) {
        setScrollOffset({scroll_offset_.x, std::max(0.0f, top - 8.0f)});
    } else if (bot > scroll_offset_.y + bounds_.h - 8.0f) {
        setScrollOffset({scroll_offset_.x, std::max(0.0f, bot - bounds_.h + 8.0f)});
    }
}

void ThumbnailGrid::scrollToId(uint64_t id) {
    const int32_t idx = indexOfId(id);
    if (idx >= 0) {
        ensureIndexVisible(static_cast<size_t>(idx));
    }
}

void ThumbnailGrid::applySelectionState(std::vector<uint64_t> ids, uint64_t primary_id, bool emit_signal) {
    std::vector<uint64_t> clean;
    std::unordered_set<uint64_t> clean_set;
    clean.reserve(ids.size());
    for (uint64_t id : ids) {
        if (id != 0 && clean_set.insert(id).second) {
            clean.push_back(id);
        }
    }
    uint64_t next_primary = primary_id;
    if (next_primary == 0 || !clean_set.contains(next_primary)) {
        next_primary = clean.empty() ? 0 : clean.back();
    }
    const bool changed = (selected_id_ != next_primary) || (selected_ids_ != clean);
    selected_ids_ = std::move(clean);
    selected_id_set_ = std::move(clean_set);
    selected_id_ = next_primary;
    if (changed) {
        markVisualDirty();
    }
    if (emit_signal && changed) {
        onSelectionChanged.emit(selected_id_);
        onMultiSelectionChanged.emit(selected_ids_);
    }
}

void ThumbnailGrid::setItems(std::vector<ThumbnailItem> items) {
    items_ = std::move(items);
    id_to_index_.clear();
    id_to_index_.reserve(items_.size());
    for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].id != 0) id_to_index_[items_[i].id] = i;
        if (thumb_cache_ && items_[i].texture == 0) {
            const std::string key = effectiveThumbKey(items_[i]);
            if (!key.empty()) {
                const auto hit = thumb_cache_->lookup(key);
                if (hit.texture != 0) {
                    items_[i].texture = hit.texture;
                    items_[i].texture_size = hit.pixel_size;
                }
            }
        }
    }
    last_vis_first_ = 0;
    last_vis_last_ = 0;
    drag_candidate_ = false;
    marquee_selecting_ = false;
    marquee_additive_ = false;
    reorder_candidate_ = false;
    reorder_dragging_ = false;
    reorder_pending_collapse_id_ = 0;
    reorder_moved_ids_.clear();
    reorder_moved_set_.clear();
    pre_drag_selection_.clear();

    std::vector<uint64_t> kept;
    kept.reserve(selected_ids_.size());
    for (uint64_t id : selected_ids_) {
        if (id_to_index_.contains(id)) kept.push_back(id);
    }
    if (!id_to_index_.contains(anchor_id_)) anchor_id_ = 0;
    const uint64_t kept_primary = id_to_index_.contains(selected_id_) ? selected_id_ : 0;
    applySelectionState(std::move(kept), kept_primary, false);
    recomputeGridMetrics();
    if (thumb_cache_ && !items_.empty()) {
        const auto vis = computeVisibleRange();
        const size_t prefetch_last = (vis.last_index > 0) ? vis.last_index : std::min<size_t>(items_.size(), 16);
        requestRangeFromCache(vis.first_index, prefetch_last);
    }
    markVisualDirty();
}

void ThumbnailGrid::setItemTexture(uint64_t id, TextureHandle tex, Vec2I pixel_size) {
    const int32_t idx = indexOfId(id);
    if (idx < 0 || static_cast<size_t>(idx) >= items_.size()) return;
    auto& it = items_[static_cast<size_t>(idx)];
    it.texture = tex;
    if (pixel_size.x > 0 && pixel_size.y > 0) it.texture_size = pixel_size;
    markVisualDirty();
}

void ThumbnailGrid::setTileSize(float sz) {
    const float s = std::max(56.0f, sz);
    cell_w_ = s;
    cell_h_ = s + 22.0f;
    recomputeGridMetrics();
    if (thumb_cache_ && !items_.empty()) {
        const auto vis = computeVisibleRange();
        const size_t prefetch_last = (vis.last_index > 0) ? vis.last_index : std::min<size_t>(items_.size(), 16);
        requestRangeFromCache(vis.first_index, prefetch_last);
    }
    markVisualDirty();
}

void ThumbnailGrid::setCellSize(float cell_w, float cell_h) {
    cell_w_ = std::max(56.0f, cell_w);
    cell_h_ = std::max(52.0f, cell_h);
    recomputeGridMetrics();
    if (thumb_cache_ && !items_.empty()) {
        const auto vis = computeVisibleRange();
        const size_t prefetch_last = (vis.last_index > 0) ? vis.last_index : std::min<size_t>(items_.size(), 16);
        requestRangeFromCache(vis.first_index, prefetch_last);
    }
    markVisualDirty();
}

void ThumbnailGrid::setSelectedId(uint64_t id, bool emit_signal) {
    anchor_id_ = (id != 0) ? id : 0;
    std::vector<uint64_t> ids;
    if (id != 0) ids.push_back(id);
    applySelectionState(std::move(ids), id, emit_signal);
}

void ThumbnailGrid::setSelectedIds(std::vector<uint64_t> ids, uint64_t primary_id, bool emit_signal) {
    if (primary_id != 0) anchor_id_ = primary_id;
    else if (!ids.empty()) anchor_id_ = ids.front();
    else anchor_id_ = 0;
    applySelectionState(std::move(ids), primary_id, emit_signal);
}

void ThumbnailGrid::selectAll(bool emit_signal) {
    if (!multi_select_ || items_.empty()) return;
    std::vector<uint64_t> all;
    all.reserve(items_.size());
    for (const auto& it : items_) all.push_back(it.id);
    const uint64_t keep_primary = selected_id_set_.contains(selected_id_) ? selected_id_ : all.front();
    if (anchor_id_ == 0) anchor_id_ = keep_primary;
    applySelectionState(std::move(all), keep_primary, emit_signal);
}

void ThumbnailGrid::clearSelection(bool emit_signal) {
    anchor_id_ = 0;
    applySelectionState({}, 0, emit_signal);
}

std::string ThumbnailGrid::tooltipForPoint(Vec2F pos) const {
    if (marquee_selecting_ || reorder_dragging_) return {};
    const int32_t idx = hitTile(pos);
    if (idx >= 0 && static_cast<size_t>(idx) < items_.size()) {
        const auto& tip = items_[static_cast<size_t>(idx)].tooltip_text;
        if (!tip.empty()) return tip;
    }
    return tooltipText();
}

void ThumbnailGrid::computeReorderTarget(Vec2F pos,
                                         size_t& out_slot,
                                         size_t& out_row,
                                         size_t& out_col_edge) const noexcept {
    if (items_.empty()) {
        out_slot = 0;
        out_row = 0;
        out_col_edge = 0;
        return;
    }
    const Vec2F content = screenToContent(pos);
    const float step_x = cell_w_ + cell_gap_;
    const float cx = content.x - 8.0f;
    if (layout_mode_ == ThumbnailLayoutMode::Filmstrip) {
        const int64_t edge = std::clamp<int64_t>(
            static_cast<int64_t>(std::round(cx / step_x)),
            0, static_cast<int64_t>(items_.size()));
        out_slot = static_cast<size_t>(edge);
        out_row = 0;
        out_col_edge = out_slot;
        return;
    }
    const size_t cols = computeColumns();
    const size_t total_rows = std::max<size_t>(1, (items_.size() + cols - 1) / cols);
    const float step_y = cell_h_ + cell_gap_;
    const float cy = content.y - 8.0f;
    const int64_t r = std::clamp<int64_t>(
        static_cast<int64_t>(std::floor(cy / step_y)),
        0, static_cast<int64_t>(total_rows) - 1);
    const int64_t c_edge = std::clamp<int64_t>(
        static_cast<int64_t>(std::round(cx / step_x)),
        0, static_cast<int64_t>(cols));
    out_row = static_cast<size_t>(r);
    out_col_edge = static_cast<size_t>(c_edge);
    out_slot = std::min(items_.size(), out_row * cols + out_col_edge);
}

bool ThumbnailGrid::commitReorder(const std::vector<uint64_t>& moved_ids, size_t raw_insert_idx) {
    if (moved_ids.empty() || items_.size() < 2) return false;
    std::unordered_set<uint64_t> moved_set(moved_ids.begin(), moved_ids.end());

    const size_t clamped_raw = std::min(raw_insert_idx, items_.size());
    size_t moved_before = 0;
    for (size_t i = 0; i < clamped_raw; ++i) {
        if (moved_set.contains(items_[i].id)) ++moved_before;
    }

    std::vector<ThumbnailItem> moved_items;
    std::vector<ThumbnailItem> remaining;
    moved_items.reserve(moved_ids.size());
    remaining.reserve(items_.size());
    for (auto& it : items_) {
        if (moved_set.contains(it.id)) moved_items.push_back(it);
        else remaining.push_back(it);
    }
    if (moved_items.empty() || remaining.empty()) return false;

    const size_t insert_at = std::min(clamped_raw - moved_before, remaining.size());
    std::vector<ThumbnailItem> reordered;
    reordered.reserve(items_.size());
    reordered.insert(reordered.end(), remaining.begin(), remaining.begin() + static_cast<ptrdiff_t>(insert_at));
    reordered.insert(reordered.end(), moved_items.begin(), moved_items.end());
    reordered.insert(reordered.end(), remaining.begin() + static_cast<ptrdiff_t>(insert_at), remaining.end());

    bool changed = (reordered.size() == items_.size());
    if (changed) {
        bool any_diff = false;
        for (size_t i = 0; i < items_.size(); ++i) {
            if (reordered[i].id != items_[i].id) {
                any_diff = true;
                break;
            }
        }
        changed = any_diff;
    }
    if (!changed) return false;

    std::vector<uint64_t> emitted_ids;
    emitted_ids.reserve(moved_items.size());
    for (const auto& m : moved_items) emitted_ids.push_back(m.id);

    items_ = std::move(reordered);
    id_to_index_.clear();
    id_to_index_.reserve(items_.size());
    for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].id != 0) id_to_index_[items_[i].id] = i;
        if (thumb_cache_ && items_[i].texture == 0) {
            const std::string key = effectiveThumbKey(items_[i]);
            if (!key.empty()) {
                const auto hit = thumb_cache_->lookup(key);
                if (hit.texture != 0) {
                    items_[i].texture = hit.texture;
                    items_[i].texture_size = hit.pixel_size;
                }
            }
        }
    }
    recomputeGridMetrics();
    if (thumb_cache_ && !items_.empty()) {
        const auto vis = computeVisibleRange();
        const size_t prefetch_last = (vis.last_index > 0) ? vis.last_index : std::min<size_t>(items_.size(), 16);
        requestRangeFromCache(vis.first_index, prefetch_last);
    }
    markVisualDirty();
    onItemsReordered.emit(emitted_ids, clamped_raw);
    return true;
}

void ThumbnailGrid::syncBoundsFromYoga(Vec2F parent_origin) {
    VirtualScrollView::syncBoundsFromYoga(parent_origin);
    recomputeGridMetrics();
}

void ThumbnailGrid::onPointerEvent(PointerEvent& ev) {
    VirtualScrollView::onPointerEvent(ev);
    if (ev.handled) return;

    if (ev.kind == PointerEventKind::Move) {
        if (reorder_candidate_) {
            const float dx = ev.pos.x - drag_start_pos_.x;
            const float dy = ev.pos.y - drag_start_pos_.y;
            if (!reorder_dragging_ && (dx * dx + dy * dy) >= 25.0f) {
                reorder_dragging_ = true;
            }
            if (reorder_dragging_) {
                if (layout_mode_ == ThumbnailLayoutMode::Filmstrip) {
                    if (bounds_.w > 64.0f) {
                        if (ev.pos.x < bounds_.x + 24.0f && scroll_offset_.x > 0.0f) {
                            setScrollOffset({scroll_offset_.x - 14.0f, scroll_offset_.y});
                        } else if (ev.pos.x > bounds_.right() - 24.0f) {
                            setScrollOffset({scroll_offset_.x + 14.0f, scroll_offset_.y});
                        }
                    }
                } else if (bounds_.h > 64.0f) {
                    if (ev.pos.y < bounds_.y + 24.0f && scroll_offset_.y > 0.0f) {
                        setScrollOffset({scroll_offset_.x, scroll_offset_.y - 14.0f});
                    } else if (ev.pos.y > bounds_.bottom() - 24.0f) {
                        setScrollOffset({scroll_offset_.x, scroll_offset_.y + 14.0f});
                    }
                }
                computeReorderTarget(ev.pos, reorder_insert_idx_, reorder_bar_row_, reorder_bar_col_);
                markVisualDirty();
                ev.consume();
                return;
            }
        }
        if (multi_select_ && drag_candidate_) {
            const float dx = ev.pos.x - drag_start_pos_.x;
            const float dy = ev.pos.y - drag_start_pos_.y;
            if (!marquee_selecting_ && (dx * dx + dy * dy) >= 25.0f) {
                marquee_selecting_ = true;
            }
            if (marquee_selecting_) {
                if (layout_mode_ == ThumbnailLayoutMode::Filmstrip) {
                    if (bounds_.w > 64.0f) {
                        if (ev.pos.x < bounds_.x + 24.0f && scroll_offset_.x > 0.0f) {
                            setScrollOffset({scroll_offset_.x - 14.0f, scroll_offset_.y});
                        } else if (ev.pos.x > bounds_.right() - 24.0f) {
                            setScrollOffset({scroll_offset_.x + 14.0f, scroll_offset_.y});
                        }
                    }
                } else if (bounds_.h > 64.0f) {
                    if (ev.pos.y < bounds_.y + 24.0f && scroll_offset_.y > 0.0f) {
                        setScrollOffset({scroll_offset_.x, scroll_offset_.y - 14.0f});
                    } else if (ev.pos.y > bounds_.bottom() - 24.0f) {
                        setScrollOffset({scroll_offset_.x, scroll_offset_.y + 14.0f});
                    }
                }
                drag_end_content_ = screenToContent(ev.pos);
                const float mx0 = std::min(drag_start_content_.x, drag_end_content_.x);
                const float my0 = std::min(drag_start_content_.y, drag_end_content_.y);
                const float mx1 = std::max(drag_start_content_.x, drag_end_content_.x);
                const float my1 = std::max(drag_start_content_.y, drag_end_content_.y);

                std::vector<uint64_t> next_ids;
                std::unordered_set<uint64_t> seen;
                if (marquee_additive_) {
                    next_ids = pre_drag_selection_;
                    for (uint64_t id : next_ids) seen.insert(id);
                }

                uint64_t last_hit = 0;
                if (!items_.empty()) {
                    const size_t cols = computeColumns();
                    const float step_x = cell_w_ + cell_gap_;
                    const float step_y = cell_h_ + cell_gap_;
                    const size_t total_rows = (layout_mode_ == ThumbnailLayoutMode::Filmstrip)
                        ? 1
                        : ((items_.size() + cols - 1) / cols);
                    const int64_t c_lo = std::clamp<int64_t>(
                        static_cast<int64_t>(std::floor((mx0 - 8.0f) / step_x)),
                        0, static_cast<int64_t>(cols) - 1);
                    const int64_t c_hi = std::clamp<int64_t>(
                        static_cast<int64_t>(std::floor((mx1 - 8.0f) / step_x)),
                        0, static_cast<int64_t>(cols) - 1);
                    const int64_t r_lo = std::clamp<int64_t>(
                        static_cast<int64_t>(std::floor((my0 - 8.0f) / step_y)),
                        0, static_cast<int64_t>(total_rows) - 1);
                    const int64_t r_hi = std::clamp<int64_t>(
                        static_cast<int64_t>(std::floor((my1 - 8.0f) / step_y)),
                        0, static_cast<int64_t>(total_rows) - 1);

                    for (int64_t r = r_lo; r <= r_hi; ++r) {
                        for (int64_t c = c_lo; c <= c_hi; ++c) {
                            const size_t idx = static_cast<size_t>(r) * cols + static_cast<size_t>(c);
                            if (idx >= items_.size()) break;
                            const RectF tr = tileContentRect(idx);
                            if (tr.right() < mx0 || tr.x > mx1 || tr.bottom() < my0 || tr.y > my1) continue;
                            const uint64_t tid = items_[idx].id;
                            if (seen.insert(tid).second) next_ids.push_back(tid);
                            last_hit = tid;
                        }
                    }
                }
                if (anchor_id_ == 0 && !next_ids.empty()) anchor_id_ = next_ids.front();
                applySelectionState(std::move(next_ids), last_hit, true);
                markVisualDirty();
                ev.consume();
                return;
            }
        }
        const int32_t nxt = hitTile(ev.pos);
        if (hovered_idx_ != nxt) { hovered_idx_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        const int32_t idx = hitTile(ev.pos);
        const bool shift = hasMod(ev.mods, KeyMod::Shift);
        const bool ctrl = hasMod(ev.mods, KeyMod::Primary) || hasMod(ev.mods, KeyMod::Ctrl) || hasMod(ev.mods, KeyMod::Super);

        // Hybrid interaction: dragging directly from a thumbnail reorders; dragging from empty space marquees.
        if (reorder_enabled_ && idx >= 0 && !shift && !ctrl) {
            const uint64_t tid = items_[static_cast<size_t>(idx)].id;
            reorder_candidate_ = (items_.size() > 1);
            reorder_dragging_ = false;
            reorder_moved_ids_.clear();
            reorder_moved_set_.clear();
            reorder_pending_collapse_id_ = 0;
            drag_candidate_ = false;
            marquee_selecting_ = false;
            drag_start_pos_ = ev.pos;
            drag_start_content_ = screenToContent(ev.pos);
            drag_end_content_ = drag_start_content_;

            if (multi_select_ && selected_ids_.size() > 1 && isSelected(tid)) {
                reorder_pending_collapse_id_ = tid;
                for (const auto& it : items_) {
                    if (isSelected(it.id)) {
                        reorder_moved_ids_.push_back(it.id);
                        reorder_moved_set_.insert(it.id);
                    }
                }
            } else {
                anchor_id_ = tid;
                pre_drag_selection_.clear();
                applySelectionState({tid}, tid, true);
                reorder_moved_ids_.push_back(tid);
                reorder_moved_set_.insert(tid);
            }
            ev.consume();
            return;
        }

        if (!multi_select_) {
            if (idx >= 0) {
                const uint64_t tid = items_[static_cast<size_t>(idx)].id;
                anchor_id_ = tid;
                applySelectionState({tid}, tid, true);
                ev.consume();
            }
            return;
        }

        pre_drag_selection_ = selected_ids_;
        drag_candidate_ = !shift;
        marquee_selecting_ = false;
        marquee_additive_ = ctrl;
        reorder_candidate_ = false;
        reorder_dragging_ = false;
        reorder_pending_collapse_id_ = 0;
        reorder_moved_ids_.clear();
        reorder_moved_set_.clear();
        drag_start_pos_ = ev.pos;
        drag_start_content_ = screenToContent(ev.pos);
        drag_end_content_ = drag_start_content_;

        if (idx >= 0) {
            const uint64_t tid = items_[static_cast<size_t>(idx)].id;
            if (shift) {
                int32_t anchor_idx = indexOfId(anchor_id_ != 0 ? anchor_id_ : selected_id_);
                if (anchor_idx < 0) anchor_idx = idx;
                if (anchor_id_ == 0) anchor_id_ = items_[static_cast<size_t>(anchor_idx)].id;
                const int32_t lo = std::min(anchor_idx, idx);
                const int32_t hi = std::max(anchor_idx, idx);
                std::vector<uint64_t> next_ids;
                std::unordered_set<uint64_t> seen;
                if (ctrl) {
                    next_ids = selected_ids_;
                    for (uint64_t id : next_ids) seen.insert(id);
                }
                for (int32_t k = lo; k <= hi; ++k) {
                    const uint64_t kid = items_[static_cast<size_t>(k)].id;
                    if (seen.insert(kid).second) next_ids.push_back(kid);
                }
                applySelectionState(std::move(next_ids), tid, true);
            } else if (ctrl) {
                std::vector<uint64_t> next_ids = selected_ids_;
                auto it = std::find(next_ids.begin(), next_ids.end(), tid);
                uint64_t next_primary = tid;
                if (it != next_ids.end()) {
                    next_ids.erase(it);
                    next_primary = next_ids.empty() ? 0 : next_ids.back();
                } else {
                    next_ids.push_back(tid);
                }
                anchor_id_ = tid;
                pre_drag_selection_ = next_ids;
                applySelectionState(std::move(next_ids), next_primary, true);
            } else {
                anchor_id_ = tid;
                pre_drag_selection_.clear();
                applySelectionState({tid}, tid, true);
            }
            ev.consume();
        } else {
            if (!shift && !ctrl) {
                anchor_id_ = 0;
                pre_drag_selection_.clear();
                applySelectionState({}, 0, true);
            }
            ev.consume();
        }
    } else if (ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left) {
        if (reorder_candidate_ || reorder_dragging_) {
            const bool was_reorder = reorder_dragging_;
            const size_t insert_idx = reorder_insert_idx_;
            const uint64_t collapse_id = reorder_pending_collapse_id_;
            const auto moved = std::move(reorder_moved_ids_);
            reorder_candidate_ = false;
            reorder_dragging_ = false;
            reorder_pending_collapse_id_ = 0;
            reorder_moved_ids_.clear();
            reorder_moved_set_.clear();

            if (was_reorder) {
                commitReorder(moved, insert_idx);
                markVisualDirty();
                ev.consume();
                return;
            }
            if (collapse_id != 0) {
                anchor_id_ = collapse_id;
                applySelectionState({collapse_id}, collapse_id, true);
                ev.consume();
                return;
            }
        }
        if (drag_candidate_ || marquee_selecting_) {
            const bool was_marquee = marquee_selecting_;
            drag_candidate_ = false;
            marquee_selecting_ = false;
            if (was_marquee) {
                markVisualDirty();
                ev.consume();
            }
        }
    }
}

void ThumbnailGrid::onKeyEvent(KeyEvent& ev) {
    if (!enabled_ || !ev.pressed) return;
    const bool shift = hasMod(ev.mods, KeyMod::Shift);
    const bool ctrl = hasMod(ev.mods, KeyMod::Primary) || hasMod(ev.mods, KeyMod::Ctrl) || hasMod(ev.mods, KeyMod::Super);
    const bool alt = hasMod(ev.mods, KeyMod::Alt);

    if (ev.scancode == SDL_SCANCODE_ESCAPE && reorder_dragging_) {
        reorder_dragging_ = false;
        reorder_candidate_ = false;
        reorder_pending_collapse_id_ = 0;
        reorder_moved_ids_.clear();
        reorder_moved_set_.clear();
        markVisualDirty();
        ev.consume();
        return;
    }

    if (multi_select_ && ev.scancode == SDL_SCANCODE_ESCAPE && marquee_selecting_) {
        marquee_selecting_ = false;
        drag_candidate_ = false;
        applySelectionState(pre_drag_selection_, selected_id_, true);
        markVisualDirty();
        ev.consume();
        return;
    }

    if (alt && reorder_enabled_ && !selected_ids_.empty() && items_.size() > 1) {
        const size_t cols = computeColumns();
        int32_t delta = 0;
        if (ev.scancode == SDL_SCANCODE_LEFT) delta = -1;
        else if (ev.scancode == SDL_SCANCODE_RIGHT) delta = 1;
        else if (layout_mode_ == ThumbnailLayoutMode::Grid && ev.scancode == SDL_SCANCODE_UP) delta = -static_cast<int32_t>(cols);
        else if (layout_mode_ == ThumbnailLayoutMode::Grid && ev.scancode == SDL_SCANCODE_DOWN) delta = static_cast<int32_t>(cols);
        if (delta != 0) {
            std::vector<uint64_t> moved;
            int32_t first_idx = -1;
            int32_t last_idx = -1;
            for (size_t i = 0; i < items_.size(); ++i) {
                if (isSelected(items_[i].id)) {
                    moved.push_back(items_[i].id);
                    if (first_idx < 0) first_idx = static_cast<int32_t>(i);
                    last_idx = static_cast<int32_t>(i);
                }
            }
            if (!moved.empty()) {
                const int32_t anchor = (delta < 0) ? first_idx : (last_idx + 1);
                const size_t target = static_cast<size_t>(
                    std::clamp<int32_t>(anchor + delta, 0, static_cast<int32_t>(items_.size())));
                if (commitReorder(moved, target)) {
                    const int32_t focus_idx = indexOfId(selected_id_);
                    if (focus_idx >= 0) ensureIndexVisible(static_cast<size_t>(focus_idx));
                }
            }
            ev.consume();
            return;
        }
    }

    if (multi_select_ && ctrl && ev.scancode == SDL_SCANCODE_A) {
        selectAll(true);
        ev.consume();
        return;
    }

    if (items_.empty()) return;
    const size_t cols = computeColumns();
    int32_t cur = indexOfId(selected_id_);
    int32_t next = -1;

    switch (ev.scancode) {
        case SDL_SCANCODE_LEFT:
            next = (cur < 0) ? 0 : std::max<int32_t>(0, cur - 1);
            break;
        case SDL_SCANCODE_RIGHT:
            next = (cur < 0) ? 0 : std::min<int32_t>(static_cast<int32_t>(items_.size()) - 1, cur + 1);
            break;
        case SDL_SCANCODE_UP:
            if (layout_mode_ == ThumbnailLayoutMode::Grid) {
                next = (cur < 0) ? 0 : std::max<int32_t>(0, cur - static_cast<int32_t>(cols));
            }
            break;
        case SDL_SCANCODE_DOWN:
            if (layout_mode_ == ThumbnailLayoutMode::Grid) {
                next = (cur < 0) ? 0 : std::min<int32_t>(static_cast<int32_t>(items_.size()) - 1, cur + static_cast<int32_t>(cols));
            }
            break;
        case SDL_SCANCODE_HOME:
            next = 0;
            break;
        case SDL_SCANCODE_END:
            next = static_cast<int32_t>(items_.size()) - 1;
            break;
        default:
            break;
    }

    if (next >= 0 && next < static_cast<int32_t>(items_.size())) {
        const uint64_t tid = items_[static_cast<size_t>(next)].id;
        if (multi_select_ && shift) {
            int32_t anchor_idx = indexOfId(anchor_id_ != 0 ? anchor_id_ : selected_id_);
            if (anchor_idx < 0) anchor_idx = next;
            if (anchor_id_ == 0) anchor_id_ = items_[static_cast<size_t>(anchor_idx)].id;
            const int32_t lo = std::min(anchor_idx, next);
            const int32_t hi = std::max(anchor_idx, next);
            std::vector<uint64_t> ids;
            ids.reserve(static_cast<size_t>(hi - lo + 1));
            for (int32_t k = lo; k <= hi; ++k) ids.push_back(items_[static_cast<size_t>(k)].id);
            applySelectionState(std::move(ids), tid, true);
        } else {
            anchor_id_ = tid;
            applySelectionState({tid}, tid, true);
        }
        ensureIndexVisible(static_cast<size_t>(next));
        ev.consume();
    }
}

void ThumbnailGrid::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float bg_rad = (layout_mode_ == ThumbnailLayoutMode::Filmstrip) ? 0.0f : theme.radius.sm;
    dl.drawRoundedRect(bounds_, bg_rad, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    dl.pushClip(bounds_);

    const auto vis = computeVisibleRange();
    const bool vis_changed = (vis.first_index != last_vis_first_ || vis.last_index != last_vis_last_);
    if (vis_changed) {
        last_vis_first_ = vis.first_index;
        last_vis_last_ = vis.last_index;
        if (ctx_) {
            const WeakRef<Widget> self = weakSelf();
            const size_t f = vis.first_index;
            const size_t l = vis.last_index;
            ctx_->mainExecutor().post([self, f, l]() {
                if (auto* grid = dynamic_cast<ThumbnailGrid*>(self.get())) {
                    grid->requestRangeFromCache(f, l);
                    grid->onVisibleRangeChanged.emit(f, l);
                }
            });
        }
    }

    const bool is_strip = (layout_mode_ == ThumbnailLayoutMode::Filmstrip);
    const float eff_h = effectiveCellHeight();
    const float text_area_h = (eff_h >= 165.0f) ? 56.0f : (is_strip ? 18.0f : 26.0f);
    const float pad_inner = is_strip ? 4.0f : 6.0f;
    const float art_h = std::max(28.0f, eff_h - text_area_h - pad_inner * 2.0f);
    const float tile_rad = is_strip ? theme.radius.xs : theme.radius.sm;

    for (size_t i = vis.first_index; i < vis.last_index; ++i) {
        const auto& item = items_[i];
        const RectF cr = tileContentRect(i);
        const float tx = bounds_.x + cr.x - scroll_offset_.x;
        const float ty = bounds_.y + cr.y - scroll_offset_.y;
        const RectF tile{tx, ty, cr.w, cr.h};
        if (tile.right() < bounds_.x || tile.x > bounds_.right() ||
            tile.bottom() < bounds_.y || tile.y > bounds_.bottom()) {
            continue;
        }

        const bool sel = isSelected(item.id);
        const bool primary = (item.id == selected_id_);
        const bool hov = (!sel && static_cast<int32_t>(i) == hovered_idx_);
        const bool ghost = (reorder_dragging_ && reorder_moved_set_.contains(item.id));
        if (ghost) dl.pushOpacity(0.45f);
        dl.drawRoundedRect(tile, tile_rad,
                           sel ? theme.color.bg.surface_selected
                               : (hov ? theme.color.bg.surface_hover : theme.color.bg.surface),
                           sel ? (primary ? theme.color.accent.primary : theme.color.border.accent_subtle)
                               : (hov ? theme.color.border.strong : theme.color.border.subtle),
                           sel ? (primary ? 2.0f : 1.5f) : 1.0f);

        const RectF art{tx + pad_inner, ty + pad_inner, cr.w - pad_inner * 2.0f, art_h};
        const Color art_bg = theme.is_dark
            ? item.placeholder_tint.value_or(theme.color.bg.surface_elevated)
            : theme.color.bg.surface_subtle;
        if (item.texture != 0) {
            RectF draw_r = art;
            if (item.texture_size.x > 0 && item.texture_size.y > 0) {
                const float aspect = static_cast<float>(item.texture_size.x) / static_cast<float>(item.texture_size.y);
                const float box_aspect = art.w / std::max(1.0f, art.h);
                if (aspect > box_aspect) {
                    const float h = art.w / aspect;
                    draw_r = {art.x, art.y + (art.h - h) * 0.5f, art.w, h};
                } else {
                    const float w = art.h * aspect;
                    draw_r = {art.x + (art.w - w) * 0.5f, art.y, w, art.h};
                }
            }
            dl.drawRoundedRect(art, theme.radius.xs, theme.is_dark ? art_bg.withAlpha(0.45f) : art_bg);
            dl.drawImage(draw_r, item.texture, theme.radius.xs);
        } else {
            dl.drawRoundedRect(art, theme.radius.xs, art_bg);
            if (item.is_video && !is_strip) {
                dl.drawSvgIcon({art.center().x - 12.0f, art.center().y - 16.0f, 24.0f, 24.0f},
                               "video", theme.color.text.muted);
                if (!item.placeholder_ext.empty()) {
                    dl.drawText({art.x, art.center().y + 10.0f, art.w, 16.0f}, item.placeholder_ext,
                                theme.color.text.muted, theme.typography.size_xs, FontFamilyKind::DisplayMono,
                                600, TextAlignH::Center, TextAlignV::Middle);
                }
            } else if (!item.placeholder_ext.empty()) {
                dl.drawText(art, item.placeholder_ext, theme.color.text.muted,
                            is_strip ? 9.5f : theme.typography.size_xs,
                            FontFamilyKind::DisplayMono, 600, TextAlignH::Center, TextAlignV::Middle);
            }
        }

        if (item.show_play_indicator && item.texture != 0 && !is_strip) {
            const RectF play_bg{art.x + 6.0f, art.bottom() - 26.0f, 20.0f, 20.0f};
            dl.drawCircle(play_bg.center(), 10.0f, Color::fromRgba8(0, 0, 0, 170));
            dl.drawSvgIcon(play_bg.inset(Insets::all(5.0f)), "play", Color::white());
        }

        if (item.show_geo_dot) {
            const float r_dot = is_strip ? 5.5f : 8.0f;
            const float gx = (item.show_play_indicator && item.texture != 0 && !is_strip)
                ? (art.x + 32.0f) : (art.x + (is_strip ? 9.0f : 14.0f));
            const float gy = art.bottom() - (is_strip ? 9.0f : 14.0f);
            dl.drawCircle({gx, gy}, r_dot, theme.color.status.info);
            dl.drawCircle({gx, gy}, is_strip ? 2.0f : 3.0f, theme.color.status.on_info);
        }

        if (!item.left_badge_text.empty() && !is_strip) {
            const float lw = std::max(28.0f, static_cast<float>(item.left_badge_text.size()) * 6.5f + 8.0f);
            const RectF lb{art.x + 4.0f, art.y + 4.0f, lw, 16.0f};
            dl.drawRoundedRect(lb, theme.radius.xs, Color::fromRgba8(0, 0, 0, 175),
                               Color::fromRgba8(255, 255, 255, 90), 1.0f);
            dl.drawText(lb, item.left_badge_text, Color::white(), 8.5f, FontFamilyKind::DisplayMono, 700,
                        TextAlignH::Center, TextAlignV::Middle);
        }

        if (!item.badge_text.empty()) {
            const float bw = is_strip
                ? std::max(20.0f, static_cast<float>(item.badge_text.size()) * 5.6f + 6.0f)
                : std::max(24.0f, static_cast<float>(item.badge_text.size()) * 6.4f + 10.0f);
            const float bh = is_strip ? 13.0f : 16.0f;
            const RectF rb{art.right() - bw - (is_strip ? 2.0f : 4.0f), art.y + (is_strip ? 2.0f : 4.0f), bw, bh};
            dl.drawRoundedRect(rb, is_strip ? 2.0f : theme.radius.xs, item.badge_bg.value_or(theme.color.accent.primary));
            dl.drawText(rb, item.badge_text, item.badge_fg.value_or(theme.color.accent.on_primary),
                        is_strip ? 7.5f : 8.5f, FontFamilyKind::DisplayMono, 700, TextAlignH::Center, TextAlignV::Middle);
        }

        if (multi_select_ && sel) {
            const float sz = is_strip ? 13.0f : 16.0f;
            const float pad_chk = is_strip ? 3.0f : 4.0f;
            const RectF chk_r{art.right() - sz - pad_chk, art.bottom() - sz - pad_chk, sz, sz};
            dl.drawCircle(chk_r.center(), sz * 0.5f, theme.color.accent.primary);
            dl.drawSvgIcon(chk_r.inset(Insets::all(is_strip ? 2.5f : 3.0f)), "check", theme.color.accent.on_primary);
        }

        const float text_y = art.bottom() + (is_strip ? 2.0f : 4.0f);
        const float text_w = std::max(8.0f, cr.w - pad_inner * 2.0f);
        const RectF name_r{tx + pad_inner, text_y, text_w, is_strip ? 15.0f : 18.0f};
        dl.pushClip(tile.inset(Insets::all(2.0f)));
        if (text_area_h >= 50.0f) {
            const std::string elided_name = elideLayoutTextMiddle(
                ctx_, item.filename, text_w, FontFamilyKind::UiSans,
                theme.typography.size_xs + 1.0f, theme.typography.weight_medium);
            dl.drawText(name_r, elided_name, theme.color.text.primary, theme.typography.size_xs + 1.0f,
                        FontFamilyKind::UiSans, theme.typography.weight_medium, TextAlignH::Left, TextAlignV::Middle);
            if (!item.secondary_text.empty()) {
                const bool sec_is_fname = item.secondary_text.find('.') != std::string::npos &&
                                          item.secondary_text.find("unchanged") == std::string::npos &&
                                          item.secondary_text.find("inalterado") == std::string::npos;
                const std::string elided_sec = sec_is_fname
                    ? elideLayoutTextMiddle(ctx_, item.secondary_text, text_w, FontFamilyKind::UiSans, theme.typography.size_xs, 400)
                    : elideLayoutTextTail(ctx_, item.secondary_text, text_w, FontFamilyKind::UiSans, theme.typography.size_xs, 400);
                dl.drawText({tx + pad_inner, text_y + 18.0f, text_w, 16.0f}, elided_sec,
                            item.secondary_color.value_or(theme.color.text.secondary),
                            theme.typography.size_xs, FontFamilyKind::UiSans, 400, TextAlignH::Left, TextAlignV::Middle);
            }
            if (!item.tertiary_text.empty()) {
                const std::string elided_ter = elideLayoutTextTail(
                    ctx_, item.tertiary_text, text_w, FontFamilyKind::UiSans, theme.typography.size_xs - 0.5f, 400);
                dl.drawText({tx + pad_inner, text_y + 34.0f, text_w, 15.0f}, elided_ter,
                            theme.color.text.muted, theme.typography.size_xs - 0.5f,
                            FontFamilyKind::UiSans, 400, TextAlignH::Left, TextAlignV::Middle);
            }
        } else if (is_strip) {
            const std::string elided_name = elideLayoutTextMiddle(
                ctx_, item.filename, text_w, FontFamilyKind::UiSans, 9.5f, sel ? 600 : 400);
            dl.drawText(name_r, elided_name,
                        sel ? theme.color.text.primary : theme.color.text.secondary,
                        9.5f, FontFamilyKind::UiSans, sel ? 600 : 400, TextAlignH::Center, TextAlignV::Middle);
        } else {
            const std::string elided_name = elideLayoutTextMiddle(
                ctx_, item.filename, text_w, FontFamilyKind::DisplayMono, 10.0f, 400);
            dl.drawText(name_r, elided_name, theme.color.text.secondary, 10.0f,
                        FontFamilyKind::DisplayMono, 400, TextAlignH::Center, TextAlignV::Middle);
        }
        dl.popClip();
        if (ghost) dl.popOpacity();
    }

    if (reorder_dragging_ && !items_.empty()) {
        const float step_x = cell_w_ + cell_gap_;
        const float ix = bounds_.x + 8.0f + static_cast<float>(reorder_bar_col_) * step_x - cell_gap_ * 0.5f - scroll_offset_.x;
        const float iy = (layout_mode_ == ThumbnailLayoutMode::Filmstrip)
            ? (bounds_.y + 6.0f)
            : (bounds_.y + 8.0f + static_cast<float>(reorder_bar_row_) * (cell_h_ + cell_gap_) - scroll_offset_.y);
        const float ih = (layout_mode_ == ThumbnailLayoutMode::Filmstrip) ? eff_h : cell_h_;
        const RectF bar{ix - 1.5f, iy + 2.0f, 3.0f, std::max(8.0f, ih - 4.0f)};
        dl.drawRoundedRect(bar, 1.5f, theme.color.accent.primary);
        dl.drawCircle({ix, bar.y}, 3.5f, theme.color.accent.primary);
        dl.drawCircle({ix, bar.bottom()}, 3.5f, theme.color.accent.primary);
    }

    if (marquee_selecting_) {
        const float sx0 = bounds_.x + std::min(drag_start_content_.x, drag_end_content_.x) - scroll_offset_.x;
        const float sy0 = bounds_.y + std::min(drag_start_content_.y, drag_end_content_.y) - scroll_offset_.y;
        const float sx1 = bounds_.x + std::max(drag_start_content_.x, drag_end_content_.x) - scroll_offset_.x;
        const float sy1 = bounds_.y + std::max(drag_start_content_.y, drag_end_content_.y) - scroll_offset_.y;
        const RectF box{sx0, sy0, std::max(1.0f, sx1 - sx0), std::max(1.0f, sy1 - sy0)};
        dl.drawRoundedRect(box, 2.0f, theme.color.accent.primary.withAlpha(0.16f),
                           theme.color.accent.primary, 1.5f);
    }

    dl.popClip();
    if (vis_changed && !ctx_) {
        onVisibleRangeChanged.emit(vis.first_index, vis.last_index);
    }
}

} // namespace gauderio::ui
