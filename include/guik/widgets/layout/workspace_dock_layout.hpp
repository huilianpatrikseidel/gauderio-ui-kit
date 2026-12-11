#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "guik/core/signal.hpp"
#include "guik/widgets/inputs/input_widgets.hpp"
#include "guik/widgets/layout/layout_widgets.hpp"

namespace gauderio::ui {

/// Studio multi-pane dock layout:
/// - Optional left sidebar (e.g. Presets)
/// - Central main viewport host
/// - Optional right tabbed dock (e.g. Properties Inspector / Project Explorer / UI Assets)
/// - Optional bottom resizable, collapsible tabbed dock with integrated fullscreen Focus Mode!
/// Zero hardcoded colors or styles; all borders, tabs, splitter handles and spacing come from ThemeTokens.
class WorkspaceDockLayout : public Widget {
public:
    explicit WorkspaceDockLayout(ApplicationContext* ctx = nullptr);

    [[nodiscard]] Container* leftHost() const noexcept { return left_host_; }
    [[nodiscard]] Widget* centerHost() const noexcept { return center_host_; }

    void setLeftVisible(bool visible);
    void setLeftWidth(float w_dp);
    [[nodiscard]] bool isLeftVisible() const noexcept { return left_visible_; }

    Container* addRightTab(std::string id, std::string title);
    void setRightVisible(bool visible);
    void setRightWidth(float w_dp);
    void setRightTabVisible(std::string_view id, bool visible);
    void setActiveRightTab(std::string_view id);
    [[nodiscard]] bool isRightVisible() const noexcept { return right_visible_; }
    [[nodiscard]] const std::string& activeRightTabId() const noexcept { return active_right_id_; }

    Container* addBottomTab(std::string id, std::string title, bool expandable = true);
    void setBottomVisible(bool visible);
    void setBottomHeight(float h_dp);
    void setBottomCollapsed(bool collapsed);
    void setBottomTabVisible(std::string_view id, bool visible);
    void setBottomTabExpandable(std::string_view id, bool expandable);
    void setBottomExpandable(bool expandable);
    void setActiveBottomTab(std::string_view id);
    [[nodiscard]] bool isBottomVisible() const noexcept { return bottom_visible_; }
    [[nodiscard]] bool isBottomCollapsed() const noexcept { return bottom_collapsed_; }
    [[nodiscard]] bool isBottomExpandable() const noexcept;
    [[nodiscard]] const std::string& activeBottomTabId() const noexcept { return active_bottom_id_; }

    void setFocusMode(bool enabled);
    [[nodiscard]] bool isFocusMode() const noexcept { return focus_mode_; }

    Signal<std::string_view> onRightTabChanged;
    Signal<std::string_view> onBottomTabChanged;
    Signal<bool> onBottomCollapsedChanged;
    Signal<bool> onFocusModeChanged;

private:
    struct DockTabEntry {
        std::string id;
        std::string title;
        Container* host{nullptr};
        bool visible{true};
        bool expandable{false};
    };

    void rebuildRightTabBar();
    void rebuildBottomTabBar();
    void syncPaneLayout();

    Container* left_host_{nullptr};
    Widget* mid_col_{nullptr};
    Widget* center_host_{nullptr};
    Splitter* bottom_splitter_{nullptr};
    Container* bottom_panel_{nullptr};
    Widget* bottom_bar_{nullptr};
    TabBar* bottom_tabbar_{nullptr};
    Button* collapse_btn_{nullptr};
    Button* focus_btn_{nullptr};
    Widget* bottom_content_host_{nullptr};

    Container* right_panel_{nullptr};
    TabBar* right_tabbar_{nullptr};
    Widget* right_content_host_{nullptr};

    std::vector<DockTabEntry> right_tabs_;
    std::vector<DockTabEntry> bottom_tabs_;
    std::string active_right_id_;
    std::string active_bottom_id_;

    bool left_visible_{true};
    bool right_visible_{true};
    bool bottom_visible_{true};
    bool bottom_collapsed_{false};
    bool bottom_expandable_{true};
    bool focus_mode_{false};

    float left_width_{200.0f};
    float right_width_{300.0f};
    float bottom_height_{300.0f};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
