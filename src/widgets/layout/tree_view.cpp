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

// 24. TreeView
TreeView::TreeView(ApplicationContext* ctx) : SelectableListBase(ctx) {}

void TreeView::setNodes(std::vector<TreeNode> nodes) {
    nodes_ = std::move(nodes);
    configureListMetrics(0.0f, 26.0f, nodes_.size());
    pruneSelectionToCurrentItems();
    markVisualDirty();
}

RowId TreeView::rowIdAtIndex(size_t idx) const {
    return (idx < nodes_.size()) ? nodes_[idx].id : 0;
}

void TreeView::onPrimaryRowChanged(RowId id, int64_t /*idx*/) {
    onSelectionChanged.emit(id);
}

void TreeView::onPointerEvent(PointerEvent& ev) {
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        const int64_t idx = rowIndexAtPoint(ev.pos);
        if (idx >= 0 && static_cast<size_t>(idx) < nodes_.size()) {
            auto& node = nodes_[static_cast<size_t>(idx)];
            const float indent = 10.0f + static_cast<float>(node.depth) * 16.0f;
            if (node.expandable && ev.pos.x >= bounds_.x + indent - 4.0f &&
                ev.pos.x <= bounds_.x + indent + 18.0f) {
                node.expanded = !node.expanded;
                markVisualDirty();
            }
        }
    }
    SelectableListBase::onPointerEvent(ev);
}

void TreeView::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    dl.pushClip(bounds_);
    const auto vis = visibleRange(1);
    for (size_t i = vis.first_index; i < vis.last_index; ++i) {
        const auto& n = nodes_[i];
        const float y = bounds_.y + itemOffsetY(i) - scroll_offset_.y;
        const RectF r{bounds_.x, y, bounds_.w, 26.0f};
        const bool sel = isRowSelected(n.id);
        const bool primary = (n.id == selected_id_);
        const bool hov = (!sel && static_cast<int64_t>(i) == hovered_row_idx_);
        drawRowHighlight(dl, theme, r, sel, primary, hov, false, false);

        const float indent = 10.0f + static_cast<float>(n.depth) * 16.0f;
        const float sec_w = n.secondary_col.empty() ? 0.0f : 84.0f;
        const float main_w = std::max(10.0f, r.w - indent - 10.0f - sec_w);
        dl.drawText({r.x + indent, r.y, main_w, r.h},
                    (n.expandable ? (n.expanded ? "▾ " : "▸ ") : "  ") + n.label,
                    (sel || hov) ? theme.color.text.primary : theme.color.text.secondary, theme.typography.size_sm);
        if (!n.secondary_col.empty()) {
            dl.drawText({r.right() - sec_w - 8.0f, r.y, sec_w, r.h}, n.secondary_col,
                        theme.color.text.muted, theme.typography.size_xs,
                        FontFamilyKind::DisplayMono, 400, TextAlignH::Right, TextAlignV::Middle);
        }
    }
    dl.popClip();
}

} // namespace gauderio::ui
