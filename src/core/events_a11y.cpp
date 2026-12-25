#include "guik/core/a11y/accessibility_bridge.hpp"
#include "guik/core/events.hpp"
#include "guik/core/primitives/widget.hpp"

#include <algorithm>

namespace gauderio::ui {

void FocusManager::setFocused(WeakRef<Widget> widget, bool via_keyboard) {
    Widget* prev = focused_.get();
    Widget* next = widget.get();
    if (prev == next && focus_visible_ == via_keyboard) return;
    if (prev && prev != next) {
        prev->onFocusChanged(false, false);
    }
    focused_ = std::move(widget);
    focus_visible_ = via_keyboard;
    if (next) {
        next->onFocusChanged(true, via_keyboard);
    }
    if (prev != next) {
        onFocusWidgetChanged.emit(next);
    }
}

void FocusManager::clearFocus() {
    Widget* prev = focused_.get();
    if (prev) {
        prev->onFocusChanged(false, false);
    }
    focused_.reset();
    focus_visible_ = false;
    if (prev) {
        onFocusWidgetChanged.emit(nullptr);
    }
}

bool FocusManager::isTextInputFocused() const noexcept {
    Widget* w = focused_.get();
    return w && w->acceptsTextInput();
}

RectF FocusManager::activeImeRect() const noexcept {
    Widget* w = focused_.get();
    return (w && w->acceptsTextInput()) ? w->bounds() : RectF{};
}

static void collectFocusable(Widget* w, std::vector<Widget*>& out) {
    if (!w || !w->visible()) return;
    if (w->isFocusable()) out.push_back(w);
    if (!w->hitTestChildren()) return;
    for (const auto& c : w->children()) {
        collectFocusable(c.get(), out);
    }
}

bool FocusManager::moveFocus(Widget* root, bool reverse) {
    if (!root) return false;
    std::vector<Widget*> list;
    collectFocusable(root, list);
    if (list.empty()) return false;

    Widget* cur = focused_.get();
    auto it = std::find(list.begin(), list.end(), cur);
    size_t next_idx = 0;
    if (it == list.end()) {
        next_idx = reverse ? (list.size() - 1) : 0;
    } else {
        const size_t idx = static_cast<size_t>(it - list.begin());
        next_idx = reverse ? ((idx + list.size() - 1) % list.size()) : ((idx + 1) % list.size());
    }
    setFocused(list[next_idx]->weakSelf(), /*via_keyboard=*/true);
    return true;
}

static Widget* hitTestActivePopups(Widget* node, Vec2F point) {
    if (!node || !node->visible()) return nullptr;
    if (node->hitTestChildren()) {
        const auto& kids = node->children();
        for (auto it = kids.rbegin(); it != kids.rend(); ++it) {
            if (Widget* hit = hitTestActivePopups(it->get(), point)) {
                return hit;
            }
        }
    }
    if (node->hasActivePopup() && node->hitTestSelf(point)) {
        return node;
    }
    return nullptr;
}

static Widget* hitTestNormal(Widget* node, Vec2F point) {
    if (!node || !node->visible()) return nullptr;
    if (node->clipChildren() && !node->bounds().contains(point)) return nullptr;

    if (node->hitTestChildren()) {
        // Reverse iteration so top-most (last painted) children/overlays win hit testing
        const auto& kids = node->children();
        for (auto it = kids.rbegin(); it != kids.rend(); ++it) {
            if (Widget* hit = hitTestNormal(it->get(), point)) {
                return hit;
            }
        }
    }
    return node->hitTestSelf(point) ? node : nullptr;
}

Widget* EventRouter::hitTest(Widget* root, Vec2F point) {
    if (!root || !root->visible()) return nullptr;
    if (Widget* popup_hit = hitTestActivePopups(root, point)) {
        return popup_hit;
    }
    return hitTestNormal(root, point);
}

std::vector<WeakRef<Widget>> EventRouter::buildAncestorChain(Widget* target) {
    std::vector<WeakRef<Widget>> chain;
    for (Widget* cur = target; cur != nullptr; cur = cur->parent()) {
        chain.push_back(cur->weakSelf());
    }
    std::reverse(chain.begin(), chain.end()); // root -> ... -> target
    return chain;
}

bool EventRouter::dispatchPointer(Widget* root, PointerEvent& ev) {
    Widget* target = captured_.get();
    if (!target) {
        target = hitTest(root, ev.pos);
    }

    // Hover Leave / Enter tracking
    Widget* prev_hover = hovered_.get();
    if (ev.kind == PointerEventKind::Move && target != prev_hover) {
        WeakRef<Widget> next_hover = target ? target->weakSelf() : WeakRef<Widget>{};
        if (prev_hover) {
            PointerEvent leave_ev = ev;
            leave_ev.kind = PointerEventKind::Leave;
            leave_ev.phase = EventPhase::Target;
            prev_hover->onPointerEvent(leave_ev);
        }
        hovered_ = next_hover;
        target = next_hover.get();
        if (target) {
            PointerEvent enter_ev = ev;
            enter_ev.kind = PointerEventKind::Enter;
            enter_ev.phase = EventPhase::Target;
            target->onPointerEvent(enter_ev);
            target = next_hover.get();
        }
    }

    if (!target) {
        if (ev.kind == PointerEventKind::Down) focus_.clearFocus();
        if (ev.kind == PointerEventKind::Up &&
            (captured_button_ == PointerButton::None || ev.button == captured_button_)) {
            releasePointerCapture();
        }
        return false;
    }

    const WeakRef<Widget> target_ref = target->weakSelf();
    const bool release_capture_on_exit =
        (ev.kind == PointerEventKind::Up &&
         (captured_button_ == PointerButton::None || ev.button == captured_button_));

    if (ev.kind == PointerEventKind::Down) {
        if (ev.button == PointerButton::Left) {
            captured_ = target_ref;
            captured_button_ = PointerButton::Left;
        }
        Widget* focus_candidate = target;
        while (focus_candidate && !focus_candidate->isFocusable()) {
            focus_candidate = focus_candidate->parent();
        }
        if (focus_candidate) {
            focus_.setFocused(focus_candidate->weakSelf(), /*via_keyboard=*/false);
        } else {
            focus_.clearFocus();
        }
        target = target_ref.get();
        if (!target) return false;
    }

    const auto chain = buildAncestorChain(target);
    // 1. Capture Phase (root -> parent)
    for (size_t i = 0; i + 1 < chain.size(); ++i) {
        Widget* w = chain[i].get();
        if (!w) continue;
        ev.phase = EventPhase::Capture;
        w->onPointerEvent(ev);
        if (ev.stop_propagation) {
            if (release_capture_on_exit) releasePointerCapture();
            return ev.handled;
        }
    }
    // 2. Target Phase
    if (Widget* cur_target = target_ref.get()) {
        ev.phase = EventPhase::Target;
        cur_target->onPointerEvent(ev);
        if (ev.stop_propagation) {
            if (release_capture_on_exit) releasePointerCapture();
            return ev.handled;
        }
    }
    // 3. Bubble Phase (parent -> root)
    for (size_t i = chain.size() - 1; i > 0; --i) {
        Widget* w = chain[i - 1].get();
        if (!w) continue;
        ev.phase = EventPhase::Bubble;
        w->onPointerEvent(ev);
        if (ev.stop_propagation) break;
    }
    if (release_capture_on_exit) {
        releasePointerCapture();
    }
    return ev.handled;
}

bool EventRouter::dispatchWheel(Widget* root, WheelEvent& ev) {
    Widget* target = hitTest(root, ev.pos);
    if (!target) return false;
    const auto chain = buildAncestorChain(target);
    for (size_t i = chain.size(); i > 0; --i) {
        Widget* w = chain[i - 1].get();
        if (!w) continue;
        ev.phase = (i == chain.size()) ? EventPhase::Target : EventPhase::Bubble;
        w->onWheelEvent(ev);
        if (ev.stop_propagation) break;
    }
    return ev.handled;
}

static Widget* findActivePopupWidget(Widget* node) {
    if (!node || !node->visible()) return nullptr;
    const auto& kids = node->children();
    for (auto it = kids.rbegin(); it != kids.rend(); ++it) {
        if (Widget* hit = findActivePopupWidget(it->get())) {
            return hit;
        }
    }
    return node->hasActivePopup() ? node : nullptr;
}

static OverlayBase* findTopmostOpenOverlay(Widget* node) {
    if (!node || !node->visible()) return nullptr;
    const auto& kids = node->children();
    for (auto it = kids.rbegin(); it != kids.rend(); ++it) {
        if (OverlayBase* ov = findTopmostOpenOverlay(it->get())) {
            return ov;
        }
    }
    if (auto* ov = dynamic_cast<OverlayBase*>(node); ov && ov->isOpen()) {
        return ov;
    }
    return nullptr;
}

static bool isDescendantOrSelf(Widget* candidate, Widget* ancestor) noexcept {
    for (Widget* cur = candidate; cur != nullptr; cur = cur->parent()) {
        if (cur == ancestor) return true;
    }
    return false;
}

bool EventRouter::dispatchKey(Widget* root, KeyEvent& ev) {
    // 1. If an active inline popup (e.g. open DropdownList) is open, let it handle Escape first.
    if (Widget* popup = findActivePopupWidget(root)) {
        ev.phase = EventPhase::Target;
        popup->onKeyEvent(ev);
        if (ev.handled || ev.stop_propagation) return ev.handled;
    }

    // 2. If a modal/menu OverlayBase (AboutDialog, Dialog, ExpandableMenu) is open on top,
    // ensure key events (like Escape or Enter) reach it even when focus is null or outside the overlay.
    OverlayBase* top_overlay = findTopmostOpenOverlay(root);
    Widget* target = focus_.focusedWidget();
    if (top_overlay && (!target || !isDescendantOrSelf(target, top_overlay))) {
        target = top_overlay;
    }
    if (!target) target = root;
    if (!target) return false;
    const auto chain = buildAncestorChain(target);
    const WeakRef<Widget> target_ref = target->weakSelf();
    for (size_t i = 0; i + 1 < chain.size(); ++i) {
        Widget* w = chain[i].get();
        if (!w) continue;
        ev.phase = EventPhase::Capture;
        w->onKeyEvent(ev);
        if (ev.stop_propagation) return ev.handled;
    }
    if (Widget* cur_target = target_ref.get()) {
        ev.phase = EventPhase::Target;
        cur_target->onKeyEvent(ev);
        if (ev.stop_propagation) return ev.handled;
    }
    for (size_t i = chain.size() - 1; i > 0; --i) {
        Widget* w = chain[i - 1].get();
        if (!w) continue;
        ev.phase = EventPhase::Bubble;
        w->onKeyEvent(ev);
        if (ev.stop_propagation) break;
    }
    return ev.handled;
}

bool EventRouter::dispatchTextInput(TextInputEvent& ev) {
    Widget* target = focus_.focusedWidget();
    if (!target || !target->acceptsTextInput()) return false;
    ev.phase = EventPhase::Target;
    target->onTextInput(ev);
    return ev.handled;
}

bool EventRouter::dispatchIme(ImeCompositionEvent& ev) {
    Widget* target = focus_.focusedWidget();
    if (!target || !target->acceptsTextInput()) return false;
    ev.phase = EventPhase::Target;
    target->onImeComposition(ev);
    return ev.handled;
}

bool EventRouter::dispatchFileDrop(Widget* root, FileDropEvent& ev) {
    Widget* target = hitTest(root, ev.pos);
    if (!target) target = root;
    if (!target) return false;
    const auto chain = buildAncestorChain(target);
    for (size_t i = chain.size(); i > 0; --i) {
        Widget* w = chain[i - 1].get();
        if (!w) continue;
        ev.phase = (i == chain.size()) ? EventPhase::Target : EventPhase::Bubble;
        w->onFileDrop(ev);
        if (ev.stop_propagation) break;
    }
    return ev.handled;
}

void AccessibilityBridge::rebuildFromRoot(Widget* root, WidgetId focused_id) {
    nodes_.clear();
    focused_id_ = focused_id;
    root_id_ = root ? root->id() : 0;
    if (root) collectRecursive(root);
}

void AccessibilityBridge::collectRecursive(Widget* w) {
    if (!w || !w->visible()) return;
    A11yNode node = w->buildA11yNode();
    for (const auto& c : w->children()) {
        if (c && c->visible()) {
            node.children.push_back(c->id());
            collectRecursive(c.get());
        }
    }
    nodes_[node.id] = std::move(node);
}

} // namespace gauderio::ui
