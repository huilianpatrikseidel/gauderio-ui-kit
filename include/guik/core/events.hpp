#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "guik/core/command_undo.hpp"
#include "guik/core/signal.hpp"
#include "guik/core/types.hpp"
#include "guik/core/weak_ref.hpp"

namespace gauderio::ui {

class Widget;

enum class EventPhase : uint8_t {
    Capture = 0,
    Target,
    Bubble
};

enum class PointerButton : uint8_t {
    None = 0,
    Left,
    Middle,
    Right,
    X1,
    X2
};

enum class PointerEventKind : uint8_t {
    Move = 0,
    Down,
    Up,
    Enter,
    Leave
};

struct UiEventBase {
    EventPhase phase{EventPhase::Target};
    bool handled{false};
    bool stop_propagation{false};
    uint64_t timestamp_ns{0};

    void consume() noexcept {
        handled = true;
        stop_propagation = true;
    }
};

struct PointerEvent : UiEventBase {
    PointerEventKind kind{PointerEventKind::Move};
    PointerButton button{PointerButton::None};
    Vec2F pos{};        // Logical window coordinates
    Vec2F delta{};      // Relative motion (used for Knob infinite drag)
    uint8_t click_count{1};
    KeyMod mods{KeyMod::None};
};

struct WheelEvent : UiEventBase {
    Vec2F pos{};
    Vec2F scroll_delta{}; // Positive Y = scroll up
    KeyMod mods{KeyMod::None};
};

struct KeyEvent : UiEventBase {
    bool pressed{true};
    bool repeat{false};
    uint32_t scancode{0}; // Physical SDL_Scancode
    uint32_t keycode{0};  // Logical SDL_Keycode
    KeyMod mods{KeyMod::None};
};

struct TextInputEvent : UiEventBase {
    std::string utf8_text;
};

struct ImeCompositionEvent : UiEventBase {
    std::string preedit_utf8;
    int32_t cursor_start{0};
    int32_t selection_length{0};
    bool committed{false};
};

struct FileDropEvent : UiEventBase {
    Vec2F pos{};
    std::vector<std::string> paths;
};

/// Manages keyboard focus ring, Tab/Shift+Tab navigation, and FocusVisible heuristic
/// (shows focus outline on keyboard navigation, hides on casual mouse click).
class FocusManager {
public:
    void setFocused(WeakRef<Widget> widget, bool via_keyboard = false);
    void clearFocus();

    [[nodiscard]] Widget* focusedWidget() const noexcept { return focused_.get(); }
    [[nodiscard]] WeakRef<Widget> focusedRef() const noexcept { return focused_; }
    [[nodiscard]] bool isFocusVisible() const noexcept { return focus_visible_; }
    [[nodiscard]] bool isTextInputFocused() const noexcept;

    /// Moves focus forward or backward through focusable widgets in root tree.
    bool moveFocus(Widget* root, bool reverse);

    /// Reports the logical caret/input rect for SDL_SetTextInputArea (IME positioning).
    [[nodiscard]] RectF activeImeRect() const noexcept;

    Signal<Widget*> onFocusWidgetChanged;

private:
    WeakRef<Widget> focused_;
    bool focus_visible_{false};
};

/// Implements W3C/DOM-style Capture -> Target -> Bubble event routing + pointer capture & hover tracking.
class EventRouter {
public:
    explicit EventRouter(FocusManager& focus_manager) : focus_(focus_manager) {}

    bool dispatchPointer(Widget* root, PointerEvent& ev);
    bool dispatchWheel(Widget* root, WheelEvent& ev);
    bool dispatchKey(Widget* root, KeyEvent& ev);
    bool dispatchTextInput(TextInputEvent& ev);
    bool dispatchIme(ImeCompositionEvent& ev);
    bool dispatchFileDrop(Widget* root, FileDropEvent& ev);

    void setPointerCapture(WeakRef<Widget> widget) {
        captured_ = std::move(widget);
        captured_button_ = PointerButton::None;
    }
    void releasePointerCapture() {
        captured_.reset();
        captured_button_ = PointerButton::None;
    }
    [[nodiscard]] Widget* pointerCaptureWidget() const noexcept { return captured_.get(); }
    [[nodiscard]] Widget* hoveredWidget() const noexcept { return hovered_.get(); }

    [[nodiscard]] static Widget* hitTest(Widget* root, Vec2F point);
    [[nodiscard]] static std::vector<WeakRef<Widget>> buildAncestorChain(Widget* target);

private:
    FocusManager& focus_;
    WeakRef<Widget> hovered_;
    WeakRef<Widget> captured_;
    PointerButton captured_button_{PointerButton::None};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
