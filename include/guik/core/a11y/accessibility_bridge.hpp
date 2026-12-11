#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "guik/core/types.hpp"

namespace gauderio::ui {

class Widget;

/// Semantic roles mirroring AccessKit / WAI-ARIA / Windows UIA / macOS NSAccessibility.
enum class A11yRole : uint16_t {
    Unknown = 0,
    Window,
    Group,
    Label,
    Button,
    ToggleButton,
    CheckBox,
    RadioButton,
    Slider,
    SpinButton,
    TextInput,
    ComboBox,
    ListBox,
    ListItem,
    Menu,
    MenuBar,
    MenuItem,
    TabList,
    Tab,
    Table,
    Tree,
    TreeItem,
    Dialog,
    Alert,
    ProgressIndicator,
    Meter,
    ScrollBar,
    Image,
    Link,
    Toolbar,
    Status,
    Splitter,
    Canvas
};

struct A11yNode {
    WidgetId id{0};
    A11yRole role{A11yRole::Group};
    std::string name;
    std::string description;
    std::string value_text;
    std::optional<double> numeric_value;
    std::optional<double> min_value;
    std::optional<double> max_value;
    RectF bounds{};
    bool disabled{false};
    bool checked{false};
    bool selected{false};
    bool expanded{false};
    bool focusable{false};
    std::vector<WidgetId> children;
};

enum class A11yAction : uint8_t {
    Focus = 0,
    Click,
    Increment,
    Decrement,
    SetValue,
    Collapse,
    Expand
};

/// Maintains the live semantic accessibility tree for SDF-drawn widgets (AccessKit contract).
class AccessibilityBridge {
public:
    void rebuildFromRoot(Widget* root, WidgetId focused_id);

    [[nodiscard]] const A11yNode* findNode(WidgetId id) const noexcept {
        auto it = nodes_.find(id);
        return (it != nodes_.end()) ? &it->second : nullptr;
    }

    [[nodiscard]] size_t nodeCount() const noexcept { return nodes_.size(); }
    [[nodiscard]] WidgetId rootId() const noexcept { return root_id_; }
    [[nodiscard]] WidgetId focusedId() const noexcept { return focused_id_; }

    /// Invoked by OS screen readers (Narrator / NVDA / VoiceOver / Orca via AccessKit).
    void setActionHandler(std::function<void(WidgetId, A11yAction, double)> handler) {
        action_handler_ = std::move(handler);
    }

    void triggerAction(WidgetId id, A11yAction action, double numeric_arg = 0.0) {
        if (action_handler_) action_handler_(id, action, numeric_arg);
    }

private:
    void collectRecursive(Widget* w);

    WidgetId root_id_{0};
    WidgetId focused_id_{0};
    std::unordered_map<WidgetId, A11yNode> nodes_;
    std::function<void(WidgetId, A11yAction, double)> action_handler_;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
