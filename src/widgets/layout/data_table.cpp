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

// 23. DataTable / PropertyGrid (100k+ Virtualized Rows!)
DataTable::DataTable(ApplicationContext* ctx) : SelectableListBase(ctx) {}

void DataTable::setRows(std::vector<TableRow> rows) {
    rows_ = std::move(rows);
    virtual_provider_ = nullptr;
    configureListMetrics(header_height_, row_height_, rows_.size());
    pruneSelectionToCurrentItems();
    markVisualDirty();
}

void DataTable::setVirtualRowProvider(size_t total_rows, std::function<TableRow(size_t)> provider) {
    rows_.clear();
    virtual_provider_ = std::move(provider);
    configureListMetrics(header_height_, row_height_, total_rows);
    pruneSelectionToCurrentItems();
    markVisualDirty();
}

RowId DataTable::rowIdAtIndex(size_t idx) const {
    if (idx >= item_count_) return 0;
    return virtual_provider_ ? virtual_provider_(idx).id : rows_[idx].id;
}

void DataTable::onPrimaryRowChanged(RowId id, int64_t /*idx*/) {
    onSelectionChanged.emit(id);
}

void DataTable::setSelectedRow(RowId id, bool emit_signal) {
    anchor_id_ = id;
    std::vector<RowId> ids;
    if (id != 0) ids.push_back(id);
    applyRowSelection(std::move(ids), id, emit_signal);
}

void DataTable::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    dl.pushClip(bounds_);

    // Compute responsive column widths so all columns fit cleanly inside bounds_.w without horizontal overflow
    float total_req_w = 0.0f;
    for (const auto& col : columns_) total_req_w += std::max(40.0f, col.width);
    const float avail_table_w = std::max(120.0f, bounds_.w - 20.0f);
    const float col_scale = (total_req_w > 1.0f) ? (avail_table_w / total_req_w) : 1.0f;

    std::vector<float> eff_widths;
    eff_widths.reserve(columns_.size());
    for (const auto& col : columns_) {
        eff_widths.push_back(std::max(36.0f, col.width * col_scale));
    }

    // Header bar
    const RectF hdr{bounds_.x, bounds_.y, bounds_.w, header_height_};
    dl.drawRoundedRect(hdr, CornerRadii::top(theme.radius.sm), theme.color.bg.surface_elevated);
    dl.drawLine({hdr.x, hdr.bottom()}, {hdr.right(), hdr.bottom()}, 1.0f, theme.color.border.subtle);

    float cx = bounds_.x + 10.0f;
    for (size_t c = 0; c < columns_.size(); ++c) {
        const float cw = eff_widths[c];
        const RectF hcell{cx, hdr.y, std::max(4.0f, cw - 10.0f), hdr.h};
        const std::string htxt = elideLayoutTextTail(ctx_, columns_[c].title, hcell.w,
                                                     FontFamilyKind::UiSans, theme.typography.size_xs,
                                                     theme.typography.weight_semibold);
        dl.pushClip(hcell);
        dl.drawText(hcell, htxt, theme.color.text.muted,
                    theme.typography.size_xs, FontFamilyKind::UiSans, theme.typography.weight_semibold);
        dl.popClip();
        cx += cw;
    }

    // Virtualized visible rows only — O(visible_rows) even for 100,000+ rows!
    const RectF body{bounds_.x, bounds_.y + header_height_, bounds_.w, std::max(0.0f, bounds_.h - header_height_)};
    dl.pushClip(body);
    const auto vis = visibleRange(1);
    for (size_t i = vis.first_index; i < vis.last_index; ++i) {
        const TableRow row = virtual_provider_ ? virtual_provider_(i) : rows_[i];
        const float y = body.y + itemOffsetY(i) - scroll_offset_.y;
        const RectF rr{body.x, y, body.w, row_height_};
        const bool sel = isRowSelected(row.id);
        const bool primary = (row.id == selected_id_);
        const bool hov = (!sel && static_cast<int64_t>(i) == hovered_row_idx_);
        drawRowHighlight(dl, theme, rr, sel, primary, hov, (i % 2 == 1), false);

        float rx = bounds_.x + 10.0f;
        for (size_t c = 0; c < columns_.size() && c < row.cells.size(); ++c) {
            const float cw = eff_widths[c];
            const RectF cell_r{rx, rr.y, std::max(4.0f, cw - 12.0f), rr.h};
            const FontFamilyKind fam = columns_[c].monospace ? FontFamilyKind::DisplayMono : FontFamilyKind::UiSans;
            const int weight = sel ? 600 : 400;
            const bool is_filename_col = (c == 0 || c == 1) && row.cells[c].find('.') != std::string::npos;
            const std::string ctxt = is_filename_col
                ? elideLayoutTextMiddle(ctx_, row.cells[c], cell_r.w, fam, theme.typography.size_xs, weight)
                : elideLayoutTextTail(ctx_, row.cells[c], cell_r.w, fam, theme.typography.size_xs, weight);
            dl.pushClip(cell_r);
            dl.drawText(cell_r, ctxt,
                        sel ? theme.color.text.primary : theme.color.text.secondary,
                        theme.typography.size_xs, fam, weight);
            dl.popClip();
            rx += cw;
        }
    }
    dl.popClip();
    dl.popClip();
}

} // namespace gauderio::ui
