#include "guik/widgets/layout/selectable_list_base.hpp"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cmath>

namespace gauderio::ui {

SelectableListBase::SelectableListBase(ApplicationContext* ctx) : VirtualScrollView(ctx) {
    clip_children_ = true;
}

void SelectableListBase::configureListMetrics(float top_inset, float row_height, size_t count) {
    list_top_inset_ = std::max(0.0f, top_inset);
    list_row_height_ = std::max(16.0f, row_height);
    setUniformItemCount(count, list_row_height_, 1);
    if (list_top_inset_ > 0.0f) {
        setContentSize({content_size_.x, content_size_.y + list_top_inset_});
    }
}

int64_t SelectableListBase::indexOfRowId(RowId id) const {
    if (id == 0) return -1;
    for (size_t i = 0; i < item_count_; ++i) {
        if (rowIdAtIndex(i) == id) return static_cast<int64_t>(i);
    }
    return -1;
}

int64_t SelectableListBase::rowIndexAtPoint(Vec2F pos) const noexcept {
    if (item_count_ == 0 || !bounds_.contains(pos)) return -1;
    if (pos.y < bounds_.y + list_top_inset_) return -1;
    const float rel_y = pos.y - (bounds_.y + list_top_inset_) + scroll_offset_.y;
    if (rel_y < 0.0f) return -1;
    const size_t idx = static_cast<size_t>(rel_y / list_row_height_);
    return (idx < item_count_) ? static_cast<int64_t>(idx) : -1;
}

void SelectableListBase::ensureRowVisible(size_t idx) {
    if (idx >= item_count_ || bounds_.h <= list_top_inset_) return;
    const float view_h = bounds_.h - list_top_inset_;
    const float top = static_cast<float>(idx) * list_row_height_;
    const float bot = top + list_row_height_;
    if (top < scroll_offset_.y) {
        setScrollOffset({scroll_offset_.x, top});
    } else if (bot > scroll_offset_.y + view_h) {
        setScrollOffset({scroll_offset_.x, std::max(0.0f, bot - view_h)});
    }
}

void SelectableListBase::pruneSelectionToCurrentItems() {
    std::unordered_set<RowId> valid;
    valid.reserve(item_count_);
    for (size_t i = 0; i < item_count_; ++i) {
        valid.insert(rowIdAtIndex(i));
    }
    std::vector<RowId> kept;
    kept.reserve(selected_ids_.size());
    for (RowId id : selected_ids_) {
        if (valid.contains(id)) kept.push_back(id);
    }
    if (!valid.contains(anchor_id_)) anchor_id_ = 0;
    const RowId kept_primary = valid.contains(selected_id_) ? selected_id_ : 0;
    applyRowSelection(std::move(kept), kept_primary, false);
}

void SelectableListBase::applyRowSelection(std::vector<RowId> ids, RowId primary_id, bool emit_signal) {
    std::vector<RowId> clean;
    std::unordered_set<RowId> clean_set;
    clean.reserve(ids.size());
    for (RowId id : ids) {
        if (id != 0 && clean_set.insert(id).second) {
            clean.push_back(id);
        }
    }
    RowId next_primary = primary_id;
    if (next_primary == 0 || !clean_set.contains(next_primary)) {
        next_primary = clean.empty() ? 0 : clean.back();
    }
    const bool primary_changed = (selected_id_ != next_primary);
    const bool set_changed = (selected_ids_ != clean);
    selected_ids_ = std::move(clean);
    selected_id_set_ = std::move(clean_set);
    selected_id_ = next_primary;

    if (primary_changed || set_changed) {
        markVisualDirty();
    }
    if (emit_signal && (primary_changed || set_changed)) {
        onPrimaryRowChanged(selected_id_, indexOfRowId(selected_id_));
        onMultiSelectionChanged.emit(selected_ids_);
    }
}

void SelectableListBase::setSelectedIds(std::vector<RowId> ids, RowId primary_id, bool emit_signal) {
    if (primary_id != 0) anchor_id_ = primary_id;
    else if (!ids.empty()) anchor_id_ = ids.front();
    else anchor_id_ = 0;
    applyRowSelection(std::move(ids), primary_id, emit_signal);
}

void SelectableListBase::selectAll(bool emit_signal) {
    if (!multi_select_ || item_count_ == 0) return;
    std::vector<RowId> all;
    all.reserve(item_count_);
    for (size_t i = 0; i < item_count_; ++i) {
        all.push_back(rowIdAtIndex(i));
    }
    const RowId keep_primary = selected_id_set_.contains(selected_id_) ? selected_id_ : all.front();
    if (anchor_id_ == 0) anchor_id_ = keep_primary;
    applyRowSelection(std::move(all), keep_primary, emit_signal);
}

void SelectableListBase::clearSelection(bool emit_signal) {
    anchor_id_ = 0;
    applyRowSelection({}, 0, emit_signal);
}

void SelectableListBase::onPointerEvent(PointerEvent& ev) {
    VirtualScrollView::onPointerEvent(ev);
    if (ev.handled) return;

    if (ev.kind == PointerEventKind::Move) {
        const int64_t nxt = rowIndexAtPoint(ev.pos);
        if (hovered_row_idx_ != nxt) {
            hovered_row_idx_ = nxt;
            markVisualDirty();
        }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_row_idx_ != -1) {
            hovered_row_idx_ = -1;
            markVisualDirty();
        }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        const int64_t idx = rowIndexAtPoint(ev.pos);
        if (idx < 0) return;

        const RowId rid = rowIdAtIndex(static_cast<size_t>(idx));
        if (!multi_select_) {
            anchor_id_ = rid;
            applyRowSelection({rid}, rid, true);
            ev.consume();
            return;
        }

        const bool shift = hasMod(ev.mods, KeyMod::Shift);
        const bool ctrl = hasMod(ev.mods, KeyMod::Primary) || hasMod(ev.mods, KeyMod::Ctrl) || hasMod(ev.mods, KeyMod::Super);
        if (shift) {
            int64_t anchor_idx = indexOfRowId(anchor_id_ != 0 ? anchor_id_ : selected_id_);
            if (anchor_idx < 0) anchor_idx = idx;
            if (anchor_id_ == 0) anchor_id_ = rowIdAtIndex(static_cast<size_t>(anchor_idx));
            const int64_t lo = std::min(anchor_idx, idx);
            const int64_t hi = std::max(anchor_idx, idx);
            std::vector<RowId> next_ids;
            std::unordered_set<RowId> seen;
            if (ctrl) {
                next_ids = selected_ids_;
                for (RowId id : next_ids) seen.insert(id);
            }
            for (int64_t k = lo; k <= hi; ++k) {
                const RowId kid = rowIdAtIndex(static_cast<size_t>(k));
                if (seen.insert(kid).second) next_ids.push_back(kid);
            }
            applyRowSelection(std::move(next_ids), rid, true);
        } else if (ctrl) {
            std::vector<RowId> next_ids = selected_ids_;
            auto it = std::find(next_ids.begin(), next_ids.end(), rid);
            RowId next_primary = rid;
            if (it != next_ids.end()) {
                next_ids.erase(it);
                next_primary = next_ids.empty() ? 0 : next_ids.back();
            } else {
                next_ids.push_back(rid);
            }
            anchor_id_ = rid;
            applyRowSelection(std::move(next_ids), next_primary, true);
        } else {
            anchor_id_ = rid;
            applyRowSelection({rid}, rid, true);
        }
        ev.consume();
    }
}

void SelectableListBase::onKeyEvent(KeyEvent& ev) {
    if (!ev.pressed || item_count_ == 0) return;
    const bool shift = hasMod(ev.mods, KeyMod::Shift);
    const bool ctrl = hasMod(ev.mods, KeyMod::Primary) || hasMod(ev.mods, KeyMod::Ctrl) || hasMod(ev.mods, KeyMod::Super);

    if (multi_select_ && ctrl && ev.scancode == SDL_SCANCODE_A) {
        selectAll(true);
        ev.consume();
        return;
    }

    const int64_t cur = indexOfRowId(selected_id_);
    const int64_t page = std::max<int64_t>(1, static_cast<int64_t>(
        std::max(1.0f, (bounds_.h - list_top_inset_) / std::max(1.0f, list_row_height_))) - 1);
    const int64_t max_idx = static_cast<int64_t>(item_count_) - 1;
    int64_t next = -1;

    switch (ev.scancode) {
        case SDL_SCANCODE_UP:
            next = (cur < 0) ? 0 : std::max<int64_t>(0, cur - 1);
            break;
        case SDL_SCANCODE_DOWN:
            next = (cur < 0) ? 0 : std::min<int64_t>(max_idx, cur + 1);
            break;
        case SDL_SCANCODE_PAGEUP:
            next = (cur < 0) ? 0 : std::max<int64_t>(0, cur - page);
            break;
        case SDL_SCANCODE_PAGEDOWN:
            next = (cur < 0) ? 0 : std::min<int64_t>(max_idx, cur + page);
            break;
        case SDL_SCANCODE_HOME:
            next = 0;
            break;
        case SDL_SCANCODE_END:
            next = max_idx;
            break;
        default:
            break;
    }

    if (next < 0 || next > max_idx) return;
    const RowId rid = rowIdAtIndex(static_cast<size_t>(next));
    if (multi_select_ && shift) {
        int64_t anchor_idx = indexOfRowId(anchor_id_ != 0 ? anchor_id_ : selected_id_);
        if (anchor_idx < 0) anchor_idx = next;
        if (anchor_id_ == 0) anchor_id_ = rowIdAtIndex(static_cast<size_t>(anchor_idx));
        const int64_t lo = std::min(anchor_idx, next);
        const int64_t hi = std::max(anchor_idx, next);
        std::vector<RowId> ids;
        ids.reserve(static_cast<size_t>(hi - lo + 1));
        for (int64_t k = lo; k <= hi; ++k) {
            ids.push_back(rowIdAtIndex(static_cast<size_t>(k)));
        }
        applyRowSelection(std::move(ids), rid, true);
    } else {
        anchor_id_ = rid;
        applyRowSelection({rid}, rid, true);
    }
    ensureRowVisible(static_cast<size_t>(next));
    ev.consume();
}

void SelectableListBase::drawRowHighlight(DrawList& dl, const ThemeTokens& theme, RectF rect,
                                          bool selected, bool primary, bool hovered, bool odd_stripe,
                                          bool rounded_bar) {
    if (selected) {
        if (rounded_bar) {
            dl.drawRoundedRectWithAccentBar(
                rect, CornerRadii::all(theme.radius.xs),
                theme.color.bg.surface_selected,
                primary ? theme.color.accent.primary : theme.color.border.accent_subtle,
                primary ? 2.0f : 1.5f);
        } else {
            dl.drawRoundedRect(rect, 0.0f, theme.color.bg.surface_selected);
            dl.drawRoundedRect({rect.x, rect.bottom() - 2.0f, rect.w, 2.0f}, 0.0f,
                               primary ? theme.color.accent.primary : theme.color.border.accent_subtle);
        }
    } else if (hovered) {
        dl.drawRoundedRect(rect, rounded_bar ? theme.radius.xs : 0.0f, theme.color.bg.surface_hover);
    } else if (odd_stripe) {
        dl.drawRoundedRect(rect, 0.0f, theme.color.bg.surface.withAlpha(0.35f));
    }
}

} // namespace gauderio::ui
