#include "guik/widgets/layout/workspace_dock_layout.hpp"

#include <algorithm>

namespace gauderio::ui {

WorkspaceDockLayout::WorkspaceDockLayout(ApplicationContext* ctx) : Widget(ctx) {
    style().direction = FlexDirection::Row;
    style().flex_grow = 1.0f;

    // 1. Left sidebar
    left_host_ = emplaceChild<Container>(ctx);
    left_host_->setVariant(ContainerVariant::Subtle);
    left_host_->style().direction = FlexDirection::Column;
    left_host_->style().width = left_width_;
    left_host_->style().flex_shrink = 0.0f;

    // 2. Center column (Main Viewport + Bottom Resizable/Collapsible Dock)
    mid_col_ = emplaceChild<Widget>(ctx);
    mid_col_->style().direction = FlexDirection::Column;
    mid_col_->style().flex_grow = 1.0f;
    mid_col_->style().min_width = 240.0f;

    center_host_ = mid_col_->emplaceChild<Widget>(ctx);
    center_host_->style().direction = FlexDirection::Column;
    center_host_->style().flex_grow = 1.0f;
    center_host_->style().min_height = 80.0f;

    bottom_splitter_ = mid_col_->emplaceChild<Splitter>(/*vertical=*/true, ctx);
    bottom_splitter_->setRatioBounds(0.20f, 0.85f);
    bottom_splitter_->setTooltipText("Drag to resize dock height");
    bottom_splitter_->onRatioChanged.connect([this](float r) {
        if (bottom_collapsed_ || focus_mode_ || !mid_col_) return;
        const float total_h = mid_col_->bounds().h;
        if (total_h > 120.0f) {
            const float max_h = std::min(480.0f, std::max(180.0f, total_h - 120.0f));
            bottom_height_ = std::clamp(total_h * (1.0f - r), 180.0f, max_h);
            syncPaneLayout();
        }
    });

    bottom_panel_ = mid_col_->emplaceChild<Container>(ctx);
    bottom_panel_->setVariant(ContainerVariant::Surface);
    bottom_panel_->style().direction = FlexDirection::Column;
    bottom_panel_->style().flex_shrink = 0.0f;

    bottom_bar_ = bottom_panel_->emplaceChild<Widget>(ctx);
    bottom_bar_->style().direction = FlexDirection::Row;
    bottom_bar_->style().align_items = AlignItems::Center;
    bottom_bar_->style().height = 34.0f;
    bottom_bar_->setPadding(SpacingToken::None, SpacingToken::Sm);
    bottom_bar_->setGap(SpacingToken::Xs);

    collapse_btn_ = bottom_bar_->emplaceChild<Button>("v", ButtonVariant::Ghost, ctx);
    collapse_btn_->style().min_width = 28.0f;
    collapse_btn_->style().width = 28.0f;
    collapse_btn_->style().height = 26.0f;
    collapse_btn_->setTooltipText("Collapse / Expand bottom dock");
    collapse_btn_->onClick.connect([this]() { setBottomCollapsed(!bottom_collapsed_); });

    bottom_tabbar_ = bottom_bar_->emplaceChild<TabBar>(ctx);
    bottom_tabbar_->style().flex_grow = 1.0f;
    bottom_tabbar_->onSelectionChanged.connect([this](size_t vis_idx) {
        size_t seen = 0;
        for (const auto& t : bottom_tabs_) {
            if (!t.visible) continue;
            if (seen == vis_idx) {
                if (bottom_collapsed_) setBottomCollapsed(false);
                setActiveBottomTab(t.id);
                return;
            }
            ++seen;
        }
    });

    focus_btn_ = bottom_bar_->emplaceChild<Button>("Expand", ButtonVariant::Ghost, ctx);
    focus_btn_->style().height = 26.0f;
    focus_btn_->style().min_width = 72.0f;
    focus_btn_->setTooltipText("Expand this panel (F11)");
    focus_btn_->onClick.connect([this]() { setFocusMode(!focus_mode_); });

    bottom_content_host_ = bottom_panel_->emplaceChild<Widget>(ctx);
    bottom_content_host_->style().direction = FlexDirection::Column;
    bottom_content_host_->style().flex_grow = 1.0f;

    // 3. Right tabbed dock
    right_panel_ = emplaceChild<Container>(ctx);
    right_panel_->setVariant(ContainerVariant::Subtle);
    right_panel_->style().direction = FlexDirection::Column;
    right_panel_->style().width = right_width_;
    right_panel_->style().flex_shrink = 0.0f;

    right_tabbar_ = right_panel_->emplaceChild<TabBar>(ctx);
    right_tabbar_->onSelectionChanged.connect([this](size_t vis_idx) {
        size_t seen = 0;
        for (const auto& t : right_tabs_) {
            if (!t.visible) continue;
            if (seen == vis_idx) {
                setActiveRightTab(t.id);
                return;
            }
            ++seen;
        }
    });

    right_content_host_ = right_panel_->emplaceChild<Widget>(ctx);
    right_content_host_->style().direction = FlexDirection::Column;
    right_content_host_->style().flex_grow = 1.0f;

    syncPaneLayout();
}

void WorkspaceDockLayout::setLeftVisible(bool visible) {
    left_visible_ = visible;
    syncPaneLayout();
}

void WorkspaceDockLayout::setLeftWidth(float w_dp) {
    left_width_ = std::clamp(w_dp, 140.0f, 420.0f);
    syncPaneLayout();
}

Container* WorkspaceDockLayout::addRightTab(std::string id, std::string title) {
    auto* host = right_content_host_->emplaceChild<Container>(ctx_);
    host->style().direction = FlexDirection::Column;
    host->style().flex_grow = 1.0f;
    host->setVisible(false);
    right_tabs_.push_back({std::move(id), std::move(title), host, true});
    if (active_right_id_.empty()) active_right_id_ = right_tabs_.back().id;
    rebuildRightTabBar();
    return host;
}

void WorkspaceDockLayout::setRightVisible(bool visible) {
    right_visible_ = visible;
    syncPaneLayout();
}

void WorkspaceDockLayout::setRightWidth(float w_dp) {
    right_width_ = std::clamp(w_dp, 200.0f, 520.0f);
    syncPaneLayout();
}

void WorkspaceDockLayout::setRightTabVisible(std::string_view id, bool visible) {
    for (auto& t : right_tabs_) {
        if (t.id == id) { t.visible = visible; break; }
    }
    rebuildRightTabBar();
}

void WorkspaceDockLayout::setActiveRightTab(std::string_view id) {
    bool found = false;
    for (const auto& t : right_tabs_) {
        if (t.id == id && t.visible) { found = true; break; }
    }
    if (!found) return;
    active_right_id_ = std::string(id);
    rebuildRightTabBar();
    onRightTabChanged.emit(active_right_id_);
}

Container* WorkspaceDockLayout::addBottomTab(std::string id, std::string title, bool expandable) {
    auto* host = bottom_content_host_->emplaceChild<Container>(ctx_);
    host->style().direction = FlexDirection::Column;
    host->style().flex_grow = 1.0f;
    host->setVisible(false);
    bottom_tabs_.push_back({std::move(id), std::move(title), host, true, expandable});
    if (active_bottom_id_.empty()) active_bottom_id_ = bottom_tabs_.back().id;
    rebuildBottomTabBar();
    return host;
}

void WorkspaceDockLayout::setBottomVisible(bool visible) {
    bottom_visible_ = visible;
    if (!visible && focus_mode_) {
        focus_mode_ = false;
        onFocusModeChanged.emit(false);
    }
    syncPaneLayout();
}

void WorkspaceDockLayout::setBottomHeight(float h_dp) {
    bottom_height_ = std::clamp(h_dp, 180.0f, 480.0f);
    syncPaneLayout();
}

void WorkspaceDockLayout::setBottomCollapsed(bool collapsed) {
    if (bottom_collapsed_ == collapsed) return;
    bottom_collapsed_ = collapsed;
    if (bottom_collapsed_ && focus_mode_) {
        focus_mode_ = false;
        onFocusModeChanged.emit(false);
    }
    syncPaneLayout();
    onBottomCollapsedChanged.emit(bottom_collapsed_);
}

void WorkspaceDockLayout::setBottomTabVisible(std::string_view id, bool visible) {
    for (auto& t : bottom_tabs_) {
        if (t.id == id) { t.visible = visible; break; }
    }
    rebuildBottomTabBar();
    if (!isBottomExpandable() && focus_mode_) {
        focus_mode_ = false;
        onFocusModeChanged.emit(false);
    }
    syncPaneLayout();
}

void WorkspaceDockLayout::setBottomTabExpandable(std::string_view id, bool expandable) {
    for (auto& t : bottom_tabs_) {
        if (t.id == id) { t.expandable = expandable; break; }
    }
    if (!isBottomExpandable() && focus_mode_) {
        focus_mode_ = false;
        onFocusModeChanged.emit(false);
    }
    syncPaneLayout();
}

void WorkspaceDockLayout::setBottomExpandable(bool expandable) {
    bottom_expandable_ = expandable;
    if (!isBottomExpandable() && focus_mode_) {
        focus_mode_ = false;
        onFocusModeChanged.emit(false);
    }
    syncPaneLayout();
}

bool WorkspaceDockLayout::isBottomExpandable() const noexcept {
    if (!bottom_expandable_) return false;
    for (const auto& t : bottom_tabs_) {
        if (t.id == active_bottom_id_) return t.expandable;
    }
    return false;
}

void WorkspaceDockLayout::setActiveBottomTab(std::string_view id) {
    bool found = false;
    for (const auto& t : bottom_tabs_) {
        if (t.id == id && t.visible) { found = true; break; }
    }
    if (!found) return;
    active_bottom_id_ = std::string(id);
    if (!isBottomExpandable() && focus_mode_) {
        focus_mode_ = false;
        onFocusModeChanged.emit(false);
    }
    rebuildBottomTabBar();
    syncPaneLayout();
    onBottomTabChanged.emit(active_bottom_id_);
}

void WorkspaceDockLayout::setFocusMode(bool enabled) {
    if ((!bottom_visible_ || !isBottomExpandable()) && enabled) return;
    if (focus_mode_ == enabled) return;
    focus_mode_ = enabled;
    if (focus_mode_) bottom_collapsed_ = false;
    syncPaneLayout();
    onFocusModeChanged.emit(focus_mode_);
}

void WorkspaceDockLayout::rebuildRightTabBar() {
    std::vector<std::string> labels;
    size_t active_vis_idx = 0;
    bool active_still_visible = false;
    for (const auto& t : right_tabs_) {
        if (!t.visible) continue;
        if (t.id == active_right_id_) {
            active_vis_idx = labels.size();
            active_still_visible = true;
        }
        labels.push_back(t.title);
    }
    if (!active_still_visible && !labels.empty()) {
        for (const auto& t : right_tabs_) {
            if (t.visible) { active_right_id_ = t.id; break; }
        }
        active_vis_idx = 0;
    }
    if (right_tabbar_) {
        right_tabbar_->setTabs(std::move(labels));
        right_tabbar_->setActiveIndex(active_vis_idx, false);
    }
    for (auto& t : right_tabs_) {
        if (t.host) t.host->setVisible(t.visible && t.id == active_right_id_);
    }
    markLayoutDirty();
    markVisualDirty();
}

void WorkspaceDockLayout::rebuildBottomTabBar() {
    std::vector<std::string> labels;
    size_t active_vis_idx = 0;
    bool active_still_visible = false;
    for (const auto& t : bottom_tabs_) {
        if (!t.visible) continue;
        if (t.id == active_bottom_id_) {
            active_vis_idx = labels.size();
            active_still_visible = true;
        }
        labels.push_back(t.title);
    }
    if (!active_still_visible && !labels.empty()) {
        for (const auto& t : bottom_tabs_) {
            if (t.visible) { active_bottom_id_ = t.id; break; }
        }
        active_vis_idx = 0;
    }
    if (bottom_tabbar_) {
        bottom_tabbar_->setTabs(std::move(labels));
        bottom_tabbar_->setActiveIndex(active_vis_idx, false);
    }
    for (auto& t : bottom_tabs_) {
        if (t.host) t.host->setVisible(t.visible && t.id == active_bottom_id_);
    }
    markLayoutDirty();
    markVisualDirty();
}

void WorkspaceDockLayout::syncPaneLayout() {
    if (left_host_) {
        left_host_->setVisible(left_visible_ && !focus_mode_);
        left_host_->style().width = left_width_;
    }
    if (right_panel_) {
        right_panel_->setVisible(right_visible_ && !focus_mode_);
        right_panel_->style().width = right_width_;
    }
    if (center_host_) {
        center_host_->setVisible(!focus_mode_);
    }
    if (bottom_splitter_) {
        bottom_splitter_->setVisible(bottom_visible_ && !bottom_collapsed_ && !focus_mode_);
    }
    if (bottom_panel_) {
        bottom_panel_->setVisible(bottom_visible_);
        if (focus_mode_) {
            bottom_panel_->style().height = -1.0f;
            bottom_panel_->style().flex_grow = 1.0f;
        } else if (bottom_collapsed_) {
            bottom_panel_->style().flex_grow = 0.0f;
            bottom_panel_->style().height = 34.0f;
        } else {
            bottom_panel_->style().flex_grow = 0.0f;
            bottom_panel_->style().height = bottom_height_;
        }
    }
    if (bottom_content_host_) {
        bottom_content_host_->setVisible(bottom_visible_ && !bottom_collapsed_);
    }
    if (collapse_btn_) {
        collapse_btn_->setVisible(!focus_mode_);
        collapse_btn_->setLabel(bottom_collapsed_ ? "^" : "v");
    }
    if (focus_btn_) {
        const bool can_expand = bottom_visible_ && isBottomExpandable();
        focus_btn_->setVisible(can_expand);
        focus_btn_->setLabel(focus_mode_ ? "Restore" : "Expand");
        focus_btn_->setTooltipText(focus_mode_ ? "Restore split view (F11)" : "Maximize this panel (F11)");
    }
    markLayoutDirty();
    markVisualDirty();
}

} // namespace gauderio::ui
