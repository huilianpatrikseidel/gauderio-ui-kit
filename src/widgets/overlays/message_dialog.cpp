#include "guik/widgets/overlays/overlay_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/splash_card.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/core/window/window_components.hpp"
#include "overlays_internal.hpp"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

// 32a. MessageDialog
MessageDialog::MessageDialog(ApplicationContext* ctx) : Dialog({}, ctx) {
    setDialogSize(480.0f, 224.0f);
}

void MessageDialog::showMessage(std::string title, std::string body,
                                MessageButtons buttons, MessageSeverity severity,
                                std::function<void(MessageButton)> callback) {
    title_ = std::move(title);
    body_ = std::move(body);
    buttons_ = buttons;
    severity_ = severity;
    one_shot_cb_ = std::move(callback);
    secondary_label_.clear();
    secondary_btn_ = MessageButton::None;
    cancel_btn_ = MessageButton::None;
    secondary_hovered_ = false;

    switch (buttons_) {
        case MessageButtons::Ok:
            confirm_btn_ = MessageButton::Ok;
            setButtons("OK", "");
            break;
        case MessageButtons::OkCancel:
            confirm_btn_ = MessageButton::Ok;
            cancel_btn_ = MessageButton::Cancel;
            setButtons("OK", "Cancel");
            break;
        case MessageButtons::YesNo:
            confirm_btn_ = MessageButton::Yes;
            cancel_btn_ = MessageButton::No;
            setButtons("Yes", "No");
            break;
        case MessageButtons::SaveDiscardCancel:
            confirm_btn_ = MessageButton::Save;
            secondary_btn_ = MessageButton::Discard;
            cancel_btn_ = MessageButton::Cancel;
            secondary_label_ = "Discard";
            setButtons("Save", "Cancel");
            break;
    }
    open();
}

RectF MessageDialog::secondaryButtonRect(RectF box) const noexcept {
    if (secondary_label_.empty()) return {};
    return {box.x + 18.0f, box.bottom() - 44.0f, 100.0f, 30.0f};
}

void MessageDialog::triggerButton(MessageButton btn) {
    auto cb = std::move(one_shot_cb_);
    one_shot_cb_ = nullptr;
    close();
    if (cb) cb(btn);
    onButtonClicked.emit(btn);
}

void MessageDialog::onKeyEvent(KeyEvent& ev) {
    if (!open_ || !ev.pressed) return;
    if (ev.scancode == SDL_SCANCODE_ESCAPE && close_on_backdrop_) {
        triggerButton(cancel_btn_ != MessageButton::None ? cancel_btn_ : MessageButton::Cancel);
        ev.consume();
        return;
    }
    if (ev.scancode == SDL_SCANCODE_RETURN || ev.scancode == SDL_SCANCODE_KP_ENTER) {
        triggerButton(confirm_btn_);
        ev.consume();
        return;
    }
    Dialog::onKeyEvent(ev);
}

void MessageDialog::onPointerEvent(PointerEvent& ev) {
    if (!open_) return;
    const RectF box = dialogRect();
    const RectF sec_r = secondaryButtonRect(box);
    const RectF ok_r = confirmButtonRect(box);
    const RectF can_r = cancelButtonRect(box);

    if (ev.kind == PointerEventKind::Move) {
        const bool sh = !sec_r.empty() && sec_r.contains(ev.pos);
        if (secondary_hovered_ != sh) { secondary_hovered_ = sh; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (secondary_hovered_) { secondary_hovered_ = false; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (!sec_r.empty() && sec_r.contains(ev.pos)) {
            triggerButton(secondary_btn_);
            ev.consume();
            return;
        }
        if (!ok_r.empty() && ok_r.contains(ev.pos)) {
            triggerButton(confirm_btn_);
            ev.consume();
            return;
        }
        if (!can_r.empty() && can_r.contains(ev.pos)) {
            triggerButton(cancel_btn_);
            ev.consume();
            return;
        }
    }
    Dialog::onPointerEvent(ev);
}

void MessageDialog::onRender(DrawList& dl, const ThemeTokens& theme) {
    Dialog::onRender(dl, theme);
    if (!open_ && anim_progress_ <= 0.01f) return;
    const float p = open_ ? std::max(0.08f, std::clamp(anim_progress_, 0.0f, 1.0f))
                          : std::clamp(anim_progress_, 0.0f, 1.0f);
    RectF box = dialogRect();
    if (!open_) box.y += (1.0f - p) * 8.0f;

    // Semantic top severity bar
    if (severity_ != MessageSeverity::Info) {
        const Color sev_col = (severity_ == MessageSeverity::Danger)
                                  ? theme.color.status.danger
                                  : theme.color.status.warning;
        dl.drawRoundedRect({box.x + 18.0f, box.y + 4.0f, box.w - 36.0f, 3.0f}, 1.5f, sev_col.withAlpha(p));
    }
}

void MessageDialog::onRenderOverlay(DrawList& dl, const ThemeTokens& theme) {
    Dialog::onRenderOverlay(dl, theme);
    if (!open_ && anim_progress_ <= 0.01f) return;
    const float p = open_ ? std::max(0.08f, std::clamp(anim_progress_, 0.0f, 1.0f))
                          : std::clamp(anim_progress_, 0.0f, 1.0f);
    RectF box = dialogRect();
    if (!open_) box.y += (1.0f - p) * 8.0f;

    const RectF sec_r = secondaryButtonRect(box);
    if (!sec_r.empty()) {
        const Color sbg = secondary_hovered_ ? theme.color.status.danger : theme.color.bg.surface;
        const Color sfg = secondary_hovered_ ? theme.color.status.on_danger : theme.color.status.danger;
        dl.drawRoundedRect(sec_r, theme.radius.sm, sbg.withAlpha(sbg.a * p),
                           theme.color.status.danger.withAlpha(0.75f * p), 1.0f);
        dl.drawText(sec_r, secondary_label_, sfg.withAlpha(p), theme.typography.size_sm,
                    FontFamilyKind::UiSans, 600, TextAlignH::Center, TextAlignV::Middle);
    }
}

} // namespace gauderio::ui
