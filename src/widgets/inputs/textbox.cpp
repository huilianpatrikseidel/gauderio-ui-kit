#include "guik/widgets/inputs/input_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/text_layout.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

// 60. Textbox
Textbox::Textbox(std::string placeholder, ApplicationContext* ctx)
    : InputControl(ctx), placeholder_(std::move(placeholder)) {
    style().height = 32.0f;
}

void Textbox::setText(std::string text, bool emit_signal) {
    doc_.setText(std::move(text), false);
    markVisualDirty();
    if (emit_signal) onValueChanged.emit(doc_.text());
}

void Textbox::onPointerEvent(PointerEvent& ev) {
    InputControl::onPointerEvent(ev);
    if (!enabled_) return;
    const bool show_clear = clearable_ && !read_only_ && !doc_.empty();
    const RectF clear_r{bounds_.right() - 26.0f, bounds_.center().y - 10.0f, 20.0f, 20.0f};
    if (ev.kind == PointerEventKind::Move) {
        const bool hov = show_clear && clear_r.contains(ev.pos);
        if (clear_hovered_ != hov) { clear_hovered_ = hov; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (clear_hovered_) { clear_hovered_ = false; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (show_clear && clear_r.contains(ev.pos)) {
            doc_.setText("", true);
            dirty_ = false;
            clear_hovered_ = false;
            onValueChanged.emit(doc_.text());
            onValueCommitted.emit(doc_.text());
            onClear.emit();
            markVisualDirty();
            ev.consume();
            return;
        }
        doc_.moveCaretEnd(false);
        markVisualDirty();
    }
}

void Textbox::onFocusChanged(bool focused, bool focus_visible) {
    const bool was_focused = focused_;
    InputControl::onFocusChanged(focused, focus_visible);
    if (was_focused && !focused && dirty_) {
        dirty_ = false;
        onValueCommitted.emit(doc_.text());
    }
}

void Textbox::onKeyEvent(KeyEvent& ev) {
    if (!enabled_ || read_only_ || !ev.pressed) return;
    const bool shift = hasMod(ev.mods, KeyMod::Shift);
    const bool ctrl = hasMod(ev.mods, KeyMod::Primary) || hasMod(ev.mods, KeyMod::Ctrl);
    if (ev.scancode == SDL_SCANCODE_BACKSPACE) { doc_.deleteBackward(); dirty_ = true; onValueChanged.emit(doc_.text()); ev.consume(); }
    else if (ev.scancode == SDL_SCANCODE_DELETE) { doc_.deleteForward(); dirty_ = true; onValueChanged.emit(doc_.text()); ev.consume(); }
    else if (ev.scancode == SDL_SCANCODE_LEFT) { doc_.moveCaretLeft(shift); ev.consume(); }
    else if (ev.scancode == SDL_SCANCODE_RIGHT) { doc_.moveCaretRight(shift); ev.consume(); }
    else if (ev.scancode == SDL_SCANCODE_HOME) { doc_.moveCaretHome(shift); ev.consume(); }
    else if (ev.scancode == SDL_SCANCODE_END) { doc_.moveCaretEnd(shift); ev.consume(); }
    else if (ctrl && ev.scancode == SDL_SCANCODE_A) { doc_.selectAll(); ev.consume(); }
    else if (ctrl && ev.scancode == SDL_SCANCODE_C) {
        const std::string sel = doc_.hasSelection() ? doc_.selectedText() : doc_.text();
        if (!sel.empty()) SDL_SetClipboardText(sel.c_str());
        ev.consume();
    } else if (ctrl && ev.scancode == SDL_SCANCODE_X) {
        const std::string sel = doc_.hasSelection() ? doc_.selectedText() : doc_.text();
        if (!sel.empty()) SDL_SetClipboardText(sel.c_str());
        if (doc_.hasSelection()) doc_.deleteBackward();
        else doc_.setText("", true);
        dirty_ = true;
        onValueChanged.emit(doc_.text());
        ev.consume();
    } else if (ctrl && ev.scancode == SDL_SCANCODE_V) {
        if (char* clip = SDL_GetClipboardText()) {
            std::string pasted(clip);
            SDL_free(clip);
            // Strip newlines for single-line input
            pasted.erase(std::remove(pasted.begin(), pasted.end(), '\r'), pasted.end());
            pasted.erase(std::remove(pasted.begin(), pasted.end(), '\n'), pasted.end());
            if (!pasted.empty()) {
                doc_.insertUtf8(pasted);
                dirty_ = true;
                onValueChanged.emit(doc_.text());
            }
        }
        ev.consume();
    }
    else if (ctrl && ev.scancode == SDL_SCANCODE_Z) { doc_.undo(); dirty_ = true; onValueChanged.emit(doc_.text()); ev.consume(); }
    else if (ctrl && ev.scancode == SDL_SCANCODE_Y) { doc_.redo(); dirty_ = true; onValueChanged.emit(doc_.text()); ev.consume(); }
    else if (ev.scancode == SDL_SCANCODE_RETURN) {
        dirty_ = false;
        onSubmit.emit(doc_.text());
        onValueCommitted.emit(doc_.text());
        ev.consume();
    }
    markVisualDirty();
}

void Textbox::onTextInput(TextInputEvent& ev) {
    if (!enabled_ || read_only_) return;
    doc_.insertUtf8(ev.utf8_text);
    dirty_ = true;
    onValueChanged.emit(doc_.text());
    markVisualDirty();
    ev.consume();
}

void Textbox::onImeComposition(ImeCompositionEvent& ev) {
    if (ev.committed) {
        doc_.commitIme(ev.preedit_utf8);
        dirty_ = true;
        onValueChanged.emit(doc_.text());
    } else {
        doc_.setImePreedit(ev.preedit_utf8, ev.cursor_start);
    }
    markVisualDirty();
    ev.consume();
}

void Textbox::onRender(DrawList& dl, const ThemeTokens& theme) {
    Color bdr = hovered_ ? theme.color.border.strong : theme.color.border.def;
    float bw = 1.0f;
    if (validation_state_ == ValidationState::Error) { bdr = theme.color.status.danger; bw = 1.5f; }
    else if (focused_) { bdr = theme.color.border.focus; bw = 1.5f; }

    dl.drawRoundedRect(bounds_, theme.radius.sm,
                       enabled_ ? theme.color.bg.input : theme.color.bg.input_disabled, bdr, bw);
    float text_x = bounds_.x + 10.0f;
    if (!leading_icon_.empty()) {
        dl.drawSvgIcon({bounds_.x + 8.0f, bounds_.center().y - 7.0f, 14.0f, 14.0f},
                       leading_icon_, theme.color.text.muted);
        text_x += 20.0f;
    }

    const bool show_clear = clearable_ && !read_only_ && !doc_.empty();
    const float right_pad = show_clear ? 28.0f : 10.0f;
    const RectF text_rect{text_x, bounds_.y, std::max(0.0f, bounds_.right() - text_x - right_pad), bounds_.h};

    dl.pushClip(text_rect);
    const bool empty = doc_.empty() && !doc_.hasImePreedit();
    const std::string shown = empty ? placeholder_ : (doc_.text() + doc_.imePreedit());
    const FontFamilyKind fam = monospace_ ? FontFamilyKind::DisplayMono : FontFamilyKind::UiSans;
    dl.drawText(text_rect, shown, empty ? theme.color.text.muted : theme.color.text.primary,
                theme.typography.size_sm, fam);

    if (focused_ && doc_.isCaretVisible()) {
        float prefix_w = 0.0f;
        const size_t caret_pos = std::min(doc_.caretByteOffset(), doc_.text().size());
        if (caret_pos > 0) {
            const std::string_view prefix(doc_.text().data(), caret_pos);
            if (ctx_ && ctx_->renderer()) {
                prefix_w = ctx_->renderer()->measureText(prefix, fam, theme.typography.size_sm, 400).x;
            } else {
                prefix_w = static_cast<float>(caret_pos) * 7.0f;
            }
        }
        const float cx = std::min(text_rect.right() - 1.0f, text_x + prefix_w);
        dl.drawLine({cx, bounds_.y + 7.0f}, {cx, bounds_.bottom() - 7.0f}, 1.5f, theme.color.border.focus);
    }
    dl.popClip();

    if (show_clear) {
        const RectF clear_r{bounds_.right() - 26.0f, bounds_.center().y - 10.0f, 20.0f, 20.0f};
        if (clear_hovered_) dl.drawRoundedRect(clear_r, theme.radius.xs, theme.color.bg.surface_hover);
        dl.drawSvgIcon(clear_r.inset(Insets::all(5.0f)), "dismiss",
                       clear_hovered_ ? theme.color.text.primary : theme.color.text.muted);
    }
}

} // namespace gauderio::ui
