#include "guik/widgets/overlays/overlay_widgets.hpp"
#include "guik/core/application.hpp"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cmath>
#include <sstream>

namespace gauderio::ui {

// 31. Overlay
Overlay::Overlay(ApplicationContext* ctx) : OverlayBase(ctx) {
    style().position_absolute = true;
    setVisible(false);
}

void Overlay::applyStyleToYoga() {
    OverlayBase::applyStyleToYoga();
    if (!yg_node_) return;
    // Pin full-window overlays to all 4 edges of their parent so Yoga gives them 100% size
    YGNodeStyleSetPositionType(yg_node_, YGPositionTypeAbsolute);
    YGNodeStyleSetPosition(yg_node_, YGEdgeLeft, 0.0f);
    YGNodeStyleSetPosition(yg_node_, YGEdgeTop, 0.0f);
    YGNodeStyleSetPosition(yg_node_, YGEdgeRight, 0.0f);
    YGNodeStyleSetPosition(yg_node_, YGEdgeBottom, 0.0f);
    YGNodeStyleSetWidthAuto(yg_node_);
    YGNodeStyleSetHeightAuto(yg_node_);
}

void Overlay::syncBoundsFromYoga(Vec2F parent_origin) {
    if (!visible_ || !open_) {
        bounds_ = {};
        return;
    }
    if (parent_ && !parent_->bounds().empty()) {
        bounds_ = parent_->bounds();
        for (auto& c : children_) {
            c->syncBoundsFromYoga({bounds_.x, bounds_.y});
        }
    } else {
        OverlayBase::syncBoundsFromYoga(parent_origin);
    }
}

void Overlay::onPointerEvent(PointerEvent& ev) {
    if (open_ && close_on_backdrop_ && ev.kind == PointerEventKind::Down && ev.phase == EventPhase::Target) {
        close();
        ev.consume();
    }
}

void Overlay::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    if (show_backdrop_) {
        dl.drawBackdropBlur(bounds_, {}, theme.effect.backdrop_blur_md, theme.color.bg.scrim, blur_policy_);
    }
}

// 32. Dialog
Dialog::Dialog(std::string title, ApplicationContext* ctx) : Overlay(ctx), title_(std::move(title)) {
    body_host_ = emplaceChild<Widget>(ctx);
    body_host_->style().direction = FlexDirection::Column;
    body_host_->style().gap = 8.0f;
    body_host_->style().position_absolute = true;
    body_host_->setClipChildren(true);
}

Dialog::~Dialog() {
    if (anim_id_ != 0 && ctx_) {
        ctx_->animations().cancel(anim_id_);
        anim_id_ = 0;
    }
}

void Dialog::open() {
    if (open_) return;
    open_ = true;
    setVisible(true);
    if (body_host_) body_host_->setVisible(true);
    if (ctx_ && !ctx_->tokens().motion.reduced_motion) {
        if (anim_id_ != 0) ctx_->animations().cancel(anim_id_);
        auto weak = weakSelf();
        anim_id_ = ctx_->animations().startTween(
            anim_progress_, 1.0f, 180.0f, Easing::EaseOutCubic,
            [weak](float v) {
                if (auto* self = static_cast<Dialog*>(weak.get())) {
                    self->anim_progress_ = v;
                    self->markVisualDirty();
                }
            });
    } else {
        if (anim_id_ != 0 && ctx_) {
            ctx_->animations().cancel(anim_id_);
            anim_id_ = 0;
        }
        anim_progress_ = 1.0f;
    }
    markVisualDirty();
    onOpenChanged.emit(true);
}

void Dialog::close() {
    if (!open_) return;
    bool allow = true;
    onBeforeClose.emit(allow);
    if (!allow) return;
    open_ = false;
    hovered_btn_ = -1;
    if (body_host_) body_host_->setVisible(false);
    if (ctx_ && !ctx_->tokens().motion.reduced_motion && anim_progress_ > 0.01f) {
        if (anim_id_ != 0) ctx_->animations().cancel(anim_id_);
        auto weak = weakSelf();
        anim_id_ = ctx_->animations().startTween(
            anim_progress_, 0.0f, 145.0f, Easing::EaseInOutCubic,
            [weak](float v) {
                if (auto* self = static_cast<Dialog*>(weak.get())) {
                    self->anim_progress_ = v;
                    self->markVisualDirty();
                }
            },
            [weak]() {
                if (auto* self = static_cast<Dialog*>(weak.get())) {
                    self->anim_id_ = 0;
                    if (!self->open_) {
                        self->anim_progress_ = 0.0f;
                        self->setVisible(false);
                        self->markVisualDirty();
                    }
                }
            });
    } else {
        if (anim_id_ != 0 && ctx_) {
            ctx_->animations().cancel(anim_id_);
            anim_id_ = 0;
        }
        anim_progress_ = 0.0f;
        setVisible(false);
    }
    markVisualDirty();
    onOpenChanged.emit(false);
}

bool Dialog::hitTestSelf(Vec2F point) const noexcept {
    return visible_ && open_ && bounds_.contains(point);
}

RectF Dialog::dialogRect() const noexcept {
    const float max_w = std::max(120.0f, bounds_.w - 40.0f);
    const float max_h = std::max(120.0f, bounds_.h - 40.0f);
    const float dw = std::min(dialog_w_, max_w);
    const float dh = std::min(dialog_h_, max_h);
    return {bounds_.x + (bounds_.w - dw) * 0.5f, bounds_.y + (bounds_.h - dh) * 0.5f, dw, dh};
}

RectF Dialog::confirmButtonRect(RectF box) const noexcept {
    if (confirm_label_.empty()) return {};
    return {box.right() - 118.0f, box.bottom() - 44.0f, 100.0f, 30.0f};
}

RectF Dialog::cancelButtonRect(RectF box) const noexcept {
    if (cancel_label_.empty()) return {};
    const float right_x = confirm_label_.empty() ? (box.right() - 18.0f) : (box.right() - 126.0f);
    return {right_x - 100.0f, box.bottom() - 44.0f, 100.0f, 30.0f};
}

void Dialog::applyStyleToYoga() {
    if (body_host_) {
        const bool has_btns = !confirm_label_.empty() || !cancel_label_.empty();
        const RectF box = !bounds_.empty() ? dialogRect() : RectF{0.0f, 0.0f, dialog_w_, dialog_h_};
        const float body_w = std::max(60.0f, box.w - 36.0f);
        const float body_h = std::max(20.0f, box.h - 48.0f - (has_btns ? 62.0f : 18.0f));
        body_host_->style().position_absolute = true;
        body_host_->style().pos_left = 0.0f;
        body_host_->style().pos_top = 0.0f;
        body_host_->style().width = body_w;
        body_host_->style().height = body_h;
        body_host_->style().max_height = body_h;
        for (auto& c : body_host_->children()) {
            if (c) {
                c->style().min_height = 0.0f;
                c->style().max_height = body_h;
            }
        }
    }
    Overlay::applyStyleToYoga();
}

void Dialog::syncBoundsFromYoga(Vec2F parent_origin) {
    if (!visible_ || (!open_ && anim_progress_ <= 0.01f)) {
        bounds_ = {};
        return;
    }
    if (parent_ && !parent_->bounds().empty()) {
        bounds_ = parent_->bounds();
    } else {
        OverlayBase::syncBoundsFromYoga(parent_origin);
    }
    if (!open_ || !body_host_) return;
    const RectF box = dialogRect();
    // body_host_ and all its descendants were already laid out cleanly by Yoga in the root pass!
    // Position body_host_ inside the centered modal card below the title header.
    body_host_->syncBoundsFromYoga({box.x + 18.0f, box.y + 46.0f});
}

void Dialog::onKeyEvent(KeyEvent& ev) {
    if (!open_ || !ev.pressed) return;
    if (ev.scancode == SDL_SCANCODE_ESCAPE && close_on_backdrop_) {
        onConfirmed.emit(false);
        close();
        ev.consume();
    }
}

void Dialog::onPointerEvent(PointerEvent& ev) {
    if (!open_) return;
    const RectF box = dialogRect();
    const RectF ok_r = confirmButtonRect(box);
    const RectF can_r = cancelButtonRect(box);

    if (ev.kind == PointerEventKind::Move) {
        int h = -1;
        if (!ok_r.empty() && ok_r.contains(ev.pos)) h = 1;
        else if (!can_r.empty() && can_r.contains(ev.pos)) h = 0;
        if (hovered_btn_ != h) { hovered_btn_ = h; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_btn_ != -1) { hovered_btn_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (!ok_r.empty() && ok_r.contains(ev.pos)) {
            onConfirmed.emit(true);
            ev.consume();
            return;
        }
        if (!can_r.empty() && can_r.contains(ev.pos)) {
            onConfirmed.emit(false);
            close();
            ev.consume();
            return;
        }
        if (!box.contains(ev.pos) && ev.phase == EventPhase::Target) {
            if (close_on_backdrop_) close();
            ev.consume();
            return;
        }
        if (ev.phase == EventPhase::Target) {
            ev.consume(); // Block clicks from bleeding into widgets underneath the modal!
        }
    }
}

void Dialog::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_ && anim_progress_ <= 0.01f) return;
    const float p = open_ ? std::max(0.08f, std::clamp(anim_progress_, 0.0f, 1.0f))
                          : std::clamp(anim_progress_, 0.0f, 1.0f);
    if (show_backdrop_) {
        dl.drawBackdropBlur(bounds_, {}, theme.effect.backdrop_blur_md,
                            theme.color.bg.scrim.withAlpha(theme.color.bg.scrim.a * p), blur_policy_);
    }
    RectF box = dialogRect();
    if (!open_) {
        box.y += (1.0f - p) * 8.0f;
    }
    dl.drawShadow(box, CornerRadii::all(theme.radius.lg), theme.elevation.lg_blur,
                  {0.0f, theme.elevation.lg_offset_y * p},
                  theme.elevation.shadow_color.withAlpha(theme.elevation.shadow_color.a * p));
    dl.drawRoundedRect(box, theme.radius.lg,
                       theme.color.bg.surface_elevated.withAlpha(theme.color.bg.surface_elevated.a * p),
                       theme.color.border.accent_subtle.withAlpha(theme.color.border.accent_subtle.a * p), 1.0f);
    dl.drawText({box.x + 18.0f, box.y + 14.0f, box.w - 36.0f, 24.0f}, title_,
                theme.color.accent.primary.withAlpha(p), theme.typography.size_md, FontFamilyKind::UiSans, 600);
    if (!body_.empty()) {
        // Render multi-line body with automatic word-wrap to dialog width
        const float avail_w = std::max(40.0f, box.w - 36.0f);
        auto measureW = [&](std::string_view sv) -> float {
            if (ctx_ && ctx_->renderer() && !sv.empty()) {
                const auto m = ctx_->renderer()->measureText(sv, FontFamilyKind::UiSans, theme.typography.size_sm, 400);
                if (m.x > 0.5f) return m.x;
            }
            return static_cast<float>(sv.size()) * (theme.typography.size_sm * 0.54f);
        };
        std::vector<std::string> lines;
        size_t start = 0;
        while (start <= body_.size()) {
            size_t nl = body_.find('\n', start);
            std::string para = (nl == std::string::npos) ? body_.substr(start) : body_.substr(start, nl - start);
            if (para.empty() || measureW(para) <= avail_w) {
                lines.push_back(std::move(para));
            } else {
                std::istringstream iss(para);
                std::string word, cur;
                while (iss >> word) {
                    std::string cand = cur.empty() ? word : (cur + " " + word);
                    if (!cur.empty() && measureW(cand) > avail_w) {
                        lines.push_back(cur);
                        cur = word;
                    } else {
                        cur = std::move(cand);
                    }
                }
                if (!cur.empty()) lines.push_back(std::move(cur));
            }
            if (nl == std::string::npos) break;
            start = nl + 1;
        }
        float y = box.y + 46.0f;
        for (const auto& line : lines) {
            if (y > box.bottom() - 52.0f) break;
            if (!line.empty()) {
                dl.drawText({box.x + 18.0f, y, avail_w, 18.0f}, line,
                            theme.color.text.secondary.withAlpha(p), theme.typography.size_sm, FontFamilyKind::UiSans, 400,
                            TextAlignH::Left, TextAlignV::Top);
            }
            y += line.empty() ? 10.0f : 19.0f;
        }
    }
}

void Dialog::onRenderOverlay(DrawList& dl, const ThemeTokens& theme) {
    if (!open_ && anim_progress_ <= 0.01f) return;
    const float p = open_ ? std::max(0.08f, std::clamp(anim_progress_, 0.0f, 1.0f))
                          : std::clamp(anim_progress_, 0.0f, 1.0f);
    RectF box = dialogRect();
    if (!open_) box.y += (1.0f - p) * 8.0f;

    const RectF can_r = cancelButtonRect(box);
    const RectF ok_r = confirmButtonRect(box);
    if (!can_r.empty() || !ok_r.empty()) {
        const float footer_h = 56.0f;
        const RectF footer{box.x + 1.0f, box.bottom() - footer_h, std::max(10.0f, box.w - 2.0f), footer_h - 1.0f};
        dl.drawRoundedRect(footer, CornerRadii::bottom(std::max(0.0f, theme.radius.lg - 1.0f)),
                           theme.color.bg.surface_elevated.withAlpha(p));
        dl.drawLine({footer.x, footer.y}, {footer.right(), footer.y},
                    1.0f, theme.color.border.subtle.withAlpha(theme.color.border.subtle.a * p));
    }

    if (!can_r.empty()) {
        const Color cbg = hovered_btn_ == 0 ? theme.color.bg.surface_hover : theme.color.bg.surface;
        dl.drawRoundedRect(can_r, theme.radius.sm, cbg.withAlpha(cbg.a * p),
                           theme.color.border.def.withAlpha(theme.color.border.def.a * p), 1.0f);
        dl.drawText(can_r, cancel_label_, theme.color.text.primary.withAlpha(p), theme.typography.size_sm,
                    FontFamilyKind::UiSans, 500, TextAlignH::Center, TextAlignV::Middle);
    }
    if (!ok_r.empty()) {
        const Color obg = hovered_btn_ == 1 ? theme.color.accent.primary_hover : theme.color.accent.primary;
        dl.drawRoundedRect(ok_r, theme.radius.sm, obg.withAlpha(obg.a * p));
        dl.drawText(ok_r, confirm_label_, theme.color.accent.on_primary.withAlpha(p), theme.typography.size_sm,
                    FontFamilyKind::UiSans, 600, TextAlignH::Center, TextAlignV::Middle);
    }
}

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

// 32b. AboutDialog (Splash-Aesthetic Brand Modal with Procedural GPU Shader Backdrop!)
AboutDialog::AboutDialog(ApplicationContext* ctx) : Overlay(ctx) {}

AboutDialog::~AboutDialog() {
    stopBackdropAnimation();
    if (anim_id_ != 0 && ctx_) {
        ctx_->animations().cancel(anim_id_);
        anim_id_ = 0;
    }
}

void AboutDialog::startBackdropAnimation() {
    stopBackdropAnimation();
    if (!ctx_ || ctx_->tokens().motion.reduced_motion ||
        desc_.backdrop_pattern == SplashBackdropPattern::None ||
        desc_.backdrop_motion_speed <= 0.0f) {
        return;
    }
    auto weak = weakSelf();
    const float speed = std::max(0.05f, desc_.backdrop_motion_speed);
    const float start_t = shader_time_sec_;
    backdrop_anim_id_ = ctx_->animations().startTween(
        start_t, start_t + 3600.0f, (3600.0f / speed) * 1000.0f, Easing::Linear,
        [weak](float t) {
            if (auto* self = static_cast<AboutDialog*>(weak.get())) {
                self->shader_time_sec_ = t;
                self->markVisualDirty();
            }
        },
        [weak]() {
            if (auto* self = static_cast<AboutDialog*>(weak.get())) {
                self->backdrop_anim_id_ = 0;
                if (self->open_) self->startBackdropAnimation();
            }
        },
        /*decorative=*/true);
}

void AboutDialog::stopBackdropAnimation() {
    if (backdrop_anim_id_ != 0 && ctx_) {
        ctx_->animations().cancel(backdrop_anim_id_);
        backdrop_anim_id_ = 0;
    }
}

void AboutDialog::open() {
    if (open_) return;
    open_ = true;
    close_hovered_ = false;
    setVisible(true);
    startBackdropAnimation();
    if (ctx_ && !ctx_->tokens().motion.reduced_motion) {
        if (anim_id_ != 0) ctx_->animations().cancel(anim_id_);
        auto weak = weakSelf();
        anim_id_ = ctx_->animations().startTween(
            anim_progress_, 1.0f, 185.0f, Easing::EaseOutCubic,
            [weak](float v) {
                if (auto* self = static_cast<AboutDialog*>(weak.get())) {
                    self->anim_progress_ = v;
                    self->markVisualDirty();
                }
            });
    } else {
        if (anim_id_ != 0 && ctx_) {
            ctx_->animations().cancel(anim_id_);
            anim_id_ = 0;
        }
        anim_progress_ = 1.0f;
    }
    markVisualDirty();
    onOpenChanged.emit(true);
}

void AboutDialog::close() {
    if (!open_) return;
    bool allow = true;
    onBeforeClose.emit(allow);
    if (!allow) return;
    open_ = false;
    close_hovered_ = false;
    stopBackdropAnimation();
    if (ctx_ && !ctx_->tokens().motion.reduced_motion && anim_progress_ > 0.01f) {
        if (anim_id_ != 0) ctx_->animations().cancel(anim_id_);
        auto weak = weakSelf();
        anim_id_ = ctx_->animations().startTween(
            anim_progress_, 0.0f, 145.0f, Easing::EaseInOutCubic,
            [weak](float v) {
                if (auto* self = static_cast<AboutDialog*>(weak.get())) {
                    self->anim_progress_ = v;
                    self->markVisualDirty();
                }
            },
            [weak]() {
                if (auto* self = static_cast<AboutDialog*>(weak.get())) {
                    self->anim_id_ = 0;
                    if (!self->open_) {
                        self->anim_progress_ = 0.0f;
                        self->setVisible(false);
                        self->markVisualDirty();
                    }
                }
            });
    } else {
        if (anim_id_ != 0 && ctx_) {
            ctx_->animations().cancel(anim_id_);
            anim_id_ = 0;
        }
        anim_progress_ = 0.0f;
        setVisible(false);
    }
    markVisualDirty();
    onOpenChanged.emit(false);
}

bool AboutDialog::hitTestSelf(Vec2F point) const noexcept {
    return visible_ && open_ && bounds_.contains(point);
}

RectF AboutDialog::cardRect() const noexcept {
    const float max_w = std::max(260.0f, bounds_.w - 40.0f);
    const float max_h = std::max(220.0f, bounds_.h - 40.0f);
    const float cw = std::min(536.0f, max_w);
    const float ch = std::min(312.0f, max_h);
    return {bounds_.x + (bounds_.w - cw) * 0.5f, bounds_.y + (bounds_.h - ch) * 0.5f, cw, ch};
}

RectF AboutDialog::closeButtonRect(RectF card) const noexcept {
    const float band_h = 92.0f;
    const float band_y = card.bottom() - band_h;
    return {card.right() - 122.0f, band_y + 31.0f, 92.0f, 30.0f};
}

void AboutDialog::syncBoundsFromYoga(Vec2F parent_origin) {
    if (!visible_ || (!open_ && anim_progress_ <= 0.01f)) {
        bounds_ = {};
        return;
    }
    if (parent_ && !parent_->bounds().empty()) {
        bounds_ = parent_->bounds();
    } else {
        OverlayBase::syncBoundsFromYoga(parent_origin);
    }
}

void AboutDialog::onKeyEvent(KeyEvent& ev) {
    if (!open_ || !ev.pressed) return;
    if (ev.scancode == SDL_SCANCODE_ESCAPE || ev.scancode == SDL_SCANCODE_RETURN) {
        close();
        ev.consume();
    }
}

void AboutDialog::onPointerEvent(PointerEvent& ev) {
    if (!open_) return;
    const RectF card = cardRect();
    const RectF close_r = closeButtonRect(card);
    if (ev.kind == PointerEventKind::Move) {
        const bool hov = close_r.contains(ev.pos);
        if (close_hovered_ != hov) {
            close_hovered_ = hov;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Leave) {
        if (close_hovered_) {
            close_hovered_ = false;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (close_r.contains(ev.pos) || (!card.contains(ev.pos) && close_on_backdrop_)) {
            close();
        }
        ev.consume();
    }
}

void AboutDialog::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_ && anim_progress_ <= 0.01f) return;
    const float p = open_ ? std::max(0.08f, std::clamp(anim_progress_, 0.0f, 1.0f))
                          : std::clamp(anim_progress_, 0.0f, 1.0f);
    if (show_backdrop_) {
        dl.drawBackdropBlur(bounds_, {}, theme.effect.backdrop_blur_md,
                            theme.color.bg.scrim.withAlpha(theme.color.bg.scrim.a * p), blur_policy_);
    }

    RectF card = cardRect();
    card.y += (1.0f - p) * (open_ ? 10.0f : 8.0f);
    const float rad = theme.radius.card;
    const CornerRadii radii = CornerRadii::all(rad);

    // 1. Elevation shadow + solid base card (exact SplashWindow DNA, opaque so background cards never bleed through!)
    dl.drawShadow(card, radii, theme.elevation.lg_blur, {0.0f, theme.elevation.lg_offset_y * p},
                  theme.elevation.shadow_color.withAlpha(theme.elevation.shadow_color.a * p));
    const Color base_bg = theme.is_dark ? Color::fromRgba8(18, 19, 23, 255)
                                        : Color::fromRgba8(250, 252, 255, 255);
    dl.drawRoundedRect(card, radii, base_bg.withAlpha(p));

    // 2. Procedural GPU Shader Animated Background (matches SplashWindow & Accent OKLCH hue!)
    if (desc_.backdrop_pattern != SplashBackdropPattern::None) {
        dl.drawSplashBackdrop(card, radii, theme.color.accent.primary.withAlpha(p),
                              desc_.backdrop_pattern, shader_time_sec_, !theme.is_dark);
    }

    // 3. Top 2dp Accent Hairline clipped cleanly inside the SDF rounded corners
    dl.drawRoundedRectWithAccentBar(card, radii, Color::transparent(),
                                    theme.color.accent.primary.withAlpha(0.90f * p), 0.0f, 2.0f);

    // 4. Lowered Typographic Block (Lowercase Jost Brand + Subtitle + Borderless Space Mono Version/Engine)
    const float band_h = 92.0f;
    const float band_y = card.bottom() - band_h;
    dl.drawText({card.x + 30.0f, band_y - 112.0f, card.w - 60.0f, 36.0f}, desc_.app_name,
                theme.color.accent.primary.withAlpha(p), 29.0f, FontFamilyKind::UiSans,
                theme.typography.weight_semibold, TextAlignH::Left, TextAlignV::Middle);
    if (!desc_.subtitle.empty()) {
        dl.drawText({card.x + 30.0f, band_y - 74.0f, card.w - 60.0f, 22.0f}, desc_.subtitle,
                    theme.color.text.secondary.withAlpha(p), 13.5f, FontFamilyKind::UiSans,
                    theme.typography.weight_regular, TextAlignH::Left, TextAlignV::Middle);
    }
    const float ver_w = std::clamp(static_cast<float>(desc_.version_text.size()) * 7.6f + 12.0f, 64.0f, 170.0f);
    if (!desc_.version_text.empty()) {
        dl.drawText({card.x + 30.0f, band_y - 42.0f, ver_w, 18.0f}, desc_.version_text,
                    theme.color.text.primary.withAlpha(p), 11.5f, FontFamilyKind::DisplayMono,
                    theme.typography.weight_bold, TextAlignH::Left, TextAlignV::Middle);
    }
    if (!desc_.engine_tag.empty()) {
        const float eng_x = card.x + 30.0f + (desc_.version_text.empty() ? 0.0f : ver_w + 8.0f);
        dl.drawText({eng_x, band_y - 42.0f, std::max(40.0f, card.right() - 30.0f - eng_x), 18.0f},
                    desc_.engine_tag, theme.color.text.muted.withAlpha(p), 11.0f,
                    FontFamilyKind::DisplayMono, theme.typography.weight_regular,
                    TextAlignH::Left, TextAlignV::Middle);
    }

    // 5. Bottom Frosted Info Band + Copyright / License + Close Button
    const Color band_bg = theme.is_dark ? Color::fromRgba8(13, 14, 18, 220)
                                        : Color::fromRgba8(244, 246, 250, 234);
    dl.drawRoundedRect({card.x, band_y, card.w, band_h}, CornerRadii::bottom(rad),
                       band_bg.withAlpha(band_bg.a * p));
    dl.drawLine({card.x, band_y}, {card.right(), band_y}, 1.0f,
                theme.color.border.subtle.withAlpha(theme.color.border.subtle.a * p));

    const float info_w = std::max(80.0f, card.w - 172.0f);
    if (!desc_.copyright_text.empty()) {
        dl.drawText({card.x + 30.0f, band_y + 22.0f, info_w, 20.0f}, desc_.copyright_text,
                    theme.color.text.primary.withAlpha(p), 12.0f, FontFamilyKind::UiSans,
                    theme.typography.weight_medium, TextAlignH::Left, TextAlignV::Middle);
    }
    if (!desc_.license_text.empty()) {
        dl.drawText({card.x + 30.0f, band_y + 46.0f, info_w, 18.0f}, desc_.license_text,
                    theme.color.text.muted.withAlpha(p), 10.5f, FontFamilyKind::DisplayMono,
                    theme.typography.weight_regular, TextAlignH::Left, TextAlignV::Middle);
    }

    const RectF close_r = closeButtonRect(card);
    const Color btn_bg = close_hovered_ ? theme.color.accent.primary_hover : theme.color.accent.primary;
    dl.drawRoundedRect(close_r, theme.radius.sm, btn_bg.withAlpha(btn_bg.a * p));
    dl.drawText(close_r, desc_.close_label.empty() ? std::string("Close") : desc_.close_label,
                theme.color.accent.on_primary.withAlpha(p), theme.typography.size_sm,
                FontFamilyKind::UiSans, theme.typography.weight_semibold,
                TextAlignH::Center, TextAlignV::Middle);

    // 6. Subtle Accent Card Outline
    dl.drawRoundedRect(card.inset(Insets::all(0.5f)), radii, Color::transparent(),
                       theme.color.border.accent_subtle.withAlpha(theme.color.border.accent_subtle.a * p), 1.0f);
}

// 33. Lightbox
void Lightbox::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    Overlay::onRender(dl, theme);
    const RectF frame = bounds_.inset(Insets::all(40.0f));
    if (texture_ != 0) dl.drawImage(frame, texture_, theme.radius.md);
    else dl.drawRoundedRect(frame, theme.radius.md, theme.color.bg.surface, theme.color.border.subtle, 1.0f);
    if (!caption_.empty()) {
        dl.drawText({frame.x, frame.bottom() + 8.0f, frame.w, 22.0f}, caption_,
                    theme.color.text.primary, theme.typography.size_sm, FontFamilyKind::UiSans, 500, TextAlignH::Center);
    }
}

// 34-36: Popup, PopupTip, Tooltip
void Popup::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    dl.drawShadow(bounds_, CornerRadii::all(theme.radius.md), theme.elevation.md_blur, {0.0f, 6.0f},
                  theme.elevation.shadow_color);
    dl.drawRoundedRect(bounds_, theme.radius.md, theme.color.bg.surface_elevated, theme.color.border.def, 1.0f);
}

PopupTip::PopupTip(std::string title, std::string body, ApplicationContext* ctx)
    : Popup(ctx), title_(std::move(title)), body_(std::move(body)) {}

void PopupTip::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    Popup::onRender(dl, theme);
    dl.drawText({bounds_.x + 12.0f, bounds_.y + 8.0f, bounds_.w - 24.0f, 20.0f}, title_,
                theme.color.text.primary, theme.typography.size_sm, FontFamilyKind::UiSans, 600);
    dl.drawText({bounds_.x + 12.0f, bounds_.y + 30.0f, bounds_.w - 24.0f, bounds_.h - 38.0f}, body_,
                theme.color.text.secondary, theme.typography.size_xs);
}

Tooltip::Tooltip(std::string text, ApplicationContext* ctx) : OverlayBase(ctx), text_(std::move(text)) {}

void Tooltip::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.tooltip, theme.color.border.subtle, 1.0f);
    dl.drawText(bounds_, text_, Color::white(), theme.typography.size_xs, FontFamilyKind::UiSans,
                500, TextAlignH::Center, TextAlignV::Middle);
}

// 37-42: ExpandableMenu, Megamenu, PieMenu
ExpandableMenu::ExpandableMenu(ApplicationContext* ctx) : MenuBase(ctx) {
    style().position_absolute = true;
    setVisible(false);
}

ExpandableMenu::~ExpandableMenu() {
    if (anim_id_ != 0 && ctx_) {
        ctx_->animations().cancel(anim_id_);
        anim_id_ = 0;
    }
}

void ExpandableMenu::openAt(Vec2F anchor_pos, float min_width, bool cross_switch) {
    anchor_pos_ = anchor_pos;
    min_width_ = std::max(140.0f, min_width);
    anchored_ = true;
    hovered_index_ = -1;
    if (open_) {
        // Cross-switching directly between adjacent TitleBar menus: crisp subtle pulse without closing!
        if (ctx_ && !ctx_->tokens().motion.reduced_motion) {
            if (anim_id_ != 0) ctx_->animations().cancel(anim_id_);
            anim_progress_ = cross_switch ? 0.55f : 0.0f;
            auto weak = weakSelf();
            anim_id_ = ctx_->animations().startTween(
                anim_progress_, 1.0f, cross_switch ? 110.0f : 160.0f, Easing::EaseOutCubic,
                [weak](float v) {
                    if (auto* self = static_cast<ExpandableMenu*>(weak.get())) {
                        self->anim_progress_ = v;
                        self->markVisualDirty();
                    }
                });
        } else {
            anim_progress_ = 1.0f;
        }
        markVisualDirty();
        return;
    }
    if (cross_switch) anim_progress_ = 0.55f;
    open();
}

void ExpandableMenu::open() {
    if (open_) return;
    open_ = true;
    setVisible(true);
    if (ctx_ && !ctx_->tokens().motion.reduced_motion) {
        if (anim_id_ != 0) ctx_->animations().cancel(anim_id_);
        auto weak = weakSelf();
        const float dur_ms = (anim_progress_ > 0.4f) ? 110.0f : 160.0f;
        anim_id_ = ctx_->animations().startTween(
            anim_progress_, 1.0f, dur_ms, Easing::EaseOutCubic,
            [weak](float v) {
                if (auto* self = static_cast<ExpandableMenu*>(weak.get())) {
                    self->anim_progress_ = v;
                    self->markVisualDirty();
                }
            });
    } else {
        if (anim_id_ != 0 && ctx_) {
            ctx_->animations().cancel(anim_id_);
            anim_id_ = 0;
        }
        anim_progress_ = 1.0f;
    }
    markVisualDirty();
    onOpenChanged.emit(true);
}

void ExpandableMenu::close() {
    if (!open_) return;
    bool allow = true;
    onBeforeClose.emit(allow);
    if (!allow) return;
    open_ = false;
    hovered_index_ = -1;
    if (ctx_ && !ctx_->tokens().motion.reduced_motion && anim_progress_ > 0.01f) {
        if (anim_id_ != 0) ctx_->animations().cancel(anim_id_);
        auto weak = weakSelf();
        anim_id_ = ctx_->animations().startTween(
            anim_progress_, 0.0f, 135.0f, Easing::EaseInOutCubic,
            [weak](float v) {
                if (auto* self = static_cast<ExpandableMenu*>(weak.get())) {
                    self->anim_progress_ = v;
                    self->markVisualDirty();
                }
            },
            [weak]() {
                if (auto* self = static_cast<ExpandableMenu*>(weak.get())) {
                    self->anim_id_ = 0;
                    if (!self->open_) {
                        self->anim_progress_ = 0.0f;
                        self->setVisible(false);
                        self->markVisualDirty();
                    }
                }
            });
    } else {
        if (anim_id_ != 0 && ctx_) {
            ctx_->animations().cancel(anim_id_);
            anim_id_ = 0;
        }
        anim_progress_ = 0.0f;
        setVisible(false);
    }
    markVisualDirty();
    onOpenChanged.emit(false);
}

bool ExpandableMenu::hitTestSelf(Vec2F point) const noexcept {
    return visible_ && open_ && bounds_.contains(point);
}

void ExpandableMenu::applyStyleToYoga() {
    MenuBase::applyStyleToYoga();
    if (!yg_node_ || !anchored_) return;
    YGNodeStyleSetPositionType(yg_node_, YGPositionTypeAbsolute);
    YGNodeStyleSetPosition(yg_node_, YGEdgeLeft, 0.0f);
    YGNodeStyleSetPosition(yg_node_, YGEdgeTop, 0.0f);
    YGNodeStyleSetPosition(yg_node_, YGEdgeRight, 0.0f);
    YGNodeStyleSetPosition(yg_node_, YGEdgeBottom, 0.0f);
    YGNodeStyleSetWidthAuto(yg_node_);
    YGNodeStyleSetHeightAuto(yg_node_);
}

void ExpandableMenu::syncBoundsFromYoga(Vec2F parent_origin) {
    if (!visible_ || (!open_ && anim_progress_ <= 0.01f)) {
        bounds_ = {};
        return;
    }
    if (anchored_ && parent_ && !parent_->bounds().empty()) {
        bounds_ = parent_->bounds();
        for (auto& c : children_) {
            c->syncBoundsFromYoga({bounds_.x, bounds_.y});
        }
    } else {
        MenuBase::syncBoundsFromYoga(parent_origin);
    }
}

RectF ExpandableMenu::menuRect() const noexcept {
    if (!anchored_) return bounds_;
    float total_h = 12.0f;
    float est_w = min_width_;
    for (const auto& it : items_) {
        if (it.is_separator) {
            total_h += 9.0f;
            continue;
        }
        total_h += 28.0f;
        const float lw = static_cast<float>(it.label.size()) * 7.2f +
                         (it.shortcut_text.empty() ? 28.0f : static_cast<float>(it.shortcut_text.size()) * 6.8f + 48.0f);
        est_w = std::max(est_w, std::min(360.0f, lw));
    }
    float x = anchor_pos_.x;
    float y = anchor_pos_.y;
    if (!bounds_.empty()) {
        if (x + est_w > bounds_.right() - 8.0f) x = std::max(bounds_.x + 8.0f, bounds_.right() - est_w - 8.0f);
        if (y + total_h > bounds_.bottom() - 8.0f) y = std::max(bounds_.y + 8.0f, bounds_.bottom() - total_h - 8.0f);
    }
    return {x, y, est_w, total_h};
}

int32_t ExpandableMenu::hitItemIndex(Vec2F pos) const noexcept {
    const RectF box = menuRect();
    if (!box.contains(pos)) return -1;
    float y = box.y + 6.0f;
    for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].is_separator) {
            y += 9.0f;
            continue;
        }
        if (pos.y >= y && pos.y < y + 28.0f) {
            return items_[i].enabled ? static_cast<int32_t>(i) : -1;
        }
        y += 28.0f;
    }
    return -1;
}

void ExpandableMenu::onPointerEvent(PointerEvent& ev) {
    if (!open_) return;
    const RectF box = menuRect();
    if (ev.kind == PointerEventKind::Move) {
        if (!box.contains(ev.pos)) {
            if (hovered_index_ != -1) {
                hovered_index_ = -1;
                markVisualDirty();
            }
            onOutsideMove.emit(ev.pos);
            return;
        }
        const int32_t idx = hitItemIndex(ev.pos);
        if (hovered_index_ != idx) {
            hovered_index_ = idx;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Leave) {
        if (hovered_index_ != -1) { hovered_index_ = -1; markVisualDirty(); }
        return;
    }
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (!box.contains(ev.pos)) {
            const Vec2F clickPos = ev.pos;
            close();
            onOutsideClick.emit(clickPos);
            ev.consume();
            return;
        }
        const int32_t idx = hitItemIndex(ev.pos);
        if (idx >= 0 && idx < static_cast<int32_t>(items_.size())) {
            triggerItem(static_cast<size_t>(idx));
        }
        ev.consume();
    }
}

void ExpandableMenu::onKeyEvent(KeyEvent& ev) {
    if (!open_ || !ev.pressed) return;
    if (ev.scancode == SDL_SCANCODE_ESCAPE) {
        close();
        ev.consume();
    }
}

void ExpandableMenu::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_ && anim_progress_ <= 0.01f) return;
    const float p = open_ ? std::max(0.08f, std::clamp(anim_progress_, 0.0f, 1.0f))
                          : std::clamp(anim_progress_, 0.0f, 1.0f);
    const RectF full_box = menuRect();
    const float cur_h = std::max(4.0f, full_box.h * p);
    const RectF box{full_box.x, full_box.y, full_box.w, cur_h};

    dl.drawShadow(box, CornerRadii::all(theme.radius.md), theme.elevation.md_blur, {0.0f, 8.0f * p},
                  theme.elevation.shadow_color.withAlpha(theme.elevation.shadow_color.a * p));
    dl.drawRoundedRect(box, theme.radius.md,
                       theme.color.bg.surface_elevated.withAlpha(0.15f + 0.85f * p),
                       theme.color.border.def.withAlpha(theme.color.border.def.a * p), 1.0f);

    dl.pushClip({box.x + 1.0f, box.y + 1.0f, std::max(0.0f, box.w - 2.0f), std::max(0.0f, box.h - 2.0f)});
    const float slide_y = -(1.0f - p) * 4.0f;
    float y = box.y + 6.0f + slide_y;
    for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].is_separator) {
            dl.drawLine({box.x + 8.0f, y + 4.0f}, {box.right() - 8.0f, y + 4.0f},
                        1.0f, theme.color.border.subtle.withAlpha(theme.color.border.subtle.a * p));
            y += 9.0f;
            continue;
        }
        const RectF row{box.x + 6.0f, y, box.w - 12.0f, 26.0f};
        if (items_[i].enabled && static_cast<int32_t>(i) == hovered_index_) {
            dl.drawRoundedRect(row, theme.radius.xs,
                               theme.color.bg.surface_hover.withAlpha(theme.color.bg.surface_hover.a * p));
        }
        if (items_[i].checked) {
            dl.drawCircle({row.x + 8.0f, row.center().y}, 3.0f, theme.color.accent.primary.withAlpha(p));
        }
        const float text_x = row.x + (items_[i].checked ? 18.0f : 10.0f);
        const float shortcut_w = items_[i].shortcut_text.empty() ? 8.0f : 82.0f;
        const Color label_col = items_[i].enabled ? theme.color.text.primary : theme.color.text.disabled;
        dl.drawText({text_x, row.y, std::max(40.0f, row.right() - text_x - shortcut_w), row.h}, items_[i].label,
                    label_col.withAlpha(label_col.a * p), theme.typography.size_sm);
        if (!items_[i].shortcut_text.empty()) {
            dl.drawText({row.right() - 78.0f, row.y, 70.0f, row.h}, items_[i].shortcut_text,
                        theme.color.text.muted.withAlpha(theme.color.text.muted.a * p), 10.5f,
                        FontFamilyKind::DisplayMono, 400, TextAlignH::Right);
        }
        y += 28.0f;
    }
    dl.popClip();
}

void Megamenu::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    dl.drawRoundedRect(bounds_, theme.radius.md, theme.color.bg.surface_elevated, theme.color.border.def, 1.0f);
    const float cw = bounds_.w / std::max<size_t>(1, headers_.size());
    for (size_t i = 0; i < headers_.size(); ++i) {
        dl.drawText({bounds_.x + i * cw + 12.0f, bounds_.y + 10.0f, cw - 20.0f, 20.0f},
                    headers_[i], theme.color.accent.primary, theme.typography.size_xs, FontFamilyKind::UiSans, 600);
    }
}

void PieMenu::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    const float rad = std::min(bounds_.w, bounds_.h) * 0.45f;
    dl.drawCircle(bounds_.center(), rad, theme.color.bg.surface_elevated, theme.color.border.accent_subtle, 1.2f);
}

// 43-44: SideSheet & BottomSheet
SideSheet::SideSheet(std::string title, ApplicationContext* ctx) : Overlay(ctx), title_(std::move(title)) {}

void SideSheet::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    Overlay::onRender(dl, theme);
    const RectF s{bounds_.right() - sheet_w_, bounds_.y, sheet_w_, bounds_.h};
    dl.drawRoundedRect(s, 0.0f, theme.color.bg.surface_elevated, theme.color.border.subtle, 1.0f);
    dl.drawText({s.x + 18.0f, s.y + 16.0f, s.w - 36.0f, 24.0f}, title_,
                theme.color.text.primary, theme.typography.size_md, FontFamilyKind::UiSans, 600);
}

BottomSheet::BottomSheet(std::string title, ApplicationContext* ctx) : Overlay(ctx), title_(std::move(title)) {}

void BottomSheet::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    Overlay::onRender(dl, theme);
    const RectF s{bounds_.x, bounds_.bottom() - sheet_h_, bounds_.w, sheet_h_};
    dl.drawRoundedRect(s, CornerRadii::top(theme.radius.lg), theme.color.bg.surface_elevated,
                       theme.color.border.subtle, 1.0f);
    dl.drawText({s.x + 18.0f, s.y + 14.0f, s.w - 36.0f, 24.0f}, title_,
                theme.color.text.primary, theme.typography.size_md, FontFamilyKind::UiSans, 600);
}

// 45. Snackbar
Snackbar::Snackbar(std::string message, std::string action_label, ApplicationContext* ctx)
    : OverlayBase(ctx), message_(std::move(message)), action_label_(std::move(action_label)) {
    open_ = true;
    style().height = 44.0f;
}

void Snackbar::setMessage(std::string msg, std::string action) {
    message_ = std::move(msg);
    action_label_ = std::move(action);
    markVisualDirty();
}

void Snackbar::onPointerEvent(PointerEvent& ev) {
    const RectF btn{bounds_.right() - 92.0f, bounds_.y + 8.0f, 82.0f, bounds_.h - 16.0f};
    if (ev.kind == PointerEventKind::Move) {
        const bool h = !action_label_.empty() && btn.contains(ev.pos);
        if (action_hovered_ != h) { action_hovered_ = h; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (action_hovered_) { action_hovered_ = false; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && !action_label_.empty()) {
        if (btn.contains(ev.pos)) { onActionClick.emit(); ev.consume(); }
    }
}

void Snackbar::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    dl.drawRoundedRect(bounds_, theme.radius.md, theme.color.bg.surface_elevated, theme.color.border.def, 1.0f);
    dl.drawCircle({bounds_.x + 18.0f, bounds_.center().y}, 4.5f, theme.color.status.success);
    dl.drawText({bounds_.x + 32.0f, bounds_.y, bounds_.w - 134.0f, bounds_.h}, message_,
                theme.color.text.primary, theme.typography.size_sm);
    if (!action_label_.empty()) {
        const RectF btn{bounds_.right() - 92.0f, bounds_.y + 8.0f, 82.0f, bounds_.h - 16.0f};
        dl.drawRoundedRect(btn, theme.radius.sm,
                           action_hovered_ ? theme.color.accent.primary_hover : theme.color.accent.primary);
        dl.drawText(btn, action_label_, theme.color.accent.on_primary, theme.typography.size_sm,
                    FontFamilyKind::UiSans, 600, TextAlignH::Center, TextAlignV::Middle);
    }
}

// 46. Badge (WCAG paired on_*!)
Badge::Badge(std::string text, BadgeVariant variant, ApplicationContext* ctx)
    : Widget(ctx), text_(std::move(text)), variant_(variant) {
    style().height = 24.0f;
    style().min_width = 64.0f;
}

void Badge::onRender(DrawList& dl, const ThemeTokens& theme) {
    Color bg = theme.color.accent.primary;
    Color fg = theme.color.accent.on_primary;
    switch (variant_) {
        case BadgeVariant::Primary: bg = theme.color.accent.primary; fg = theme.color.accent.on_primary; break;
        case BadgeVariant::Success: bg = theme.color.status.success; fg = theme.color.status.on_success; break;
        case BadgeVariant::Warning: bg = theme.color.status.warning; fg = theme.color.status.on_warning; break;
        case BadgeVariant::Danger:  bg = theme.color.status.danger;  fg = theme.color.status.on_danger;  break;
        case BadgeVariant::Info:    bg = theme.color.status.info;    fg = theme.color.status.on_info;    break;
        case BadgeVariant::Neutral: bg = theme.color.bg.surface_elevated; fg = theme.color.text.primary; break;
    }
    dl.drawRoundedRect(bounds_, bounds_.h * 0.5f, bg);
    dl.drawText(bounds_, text_, fg, theme.typography.size_xs, FontFamilyKind::UiSans, 600,
                TextAlignH::Center, TextAlignV::Middle);
}

// 47. Icon
Icon::Icon(std::string name, float size_dp, ApplicationContext* ctx) : Widget(ctx), name_(std::move(name)) {
    style().width = size_dp;
    style().height = size_dp;
}

void Icon::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawSvgIcon(bounds_, name_, tint_.value_or(theme.color.text.primary));
}

// 48. ProgressIndicator (Circular Base — NO downward delegation!)
ProgressIndicator::ProgressIndicator(ApplicationContext* ctx) : Widget(ctx) {
    style().width = 48.0f;
    style().height = 48.0f;
}

void ProgressIndicator::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float rad = std::min(bounds_.w, bounds_.h) * 0.5f - 4.0f;
    dl.drawArc(bounds_.center(), rad, 4.0f, 0.0f, 360.0f, theme.color.border.subtle);
    dl.drawArc(bounds_.center(), rad, 4.0f, -90.0f, 360.0f * progress_, theme.color.accent.primary);
    if (show_pct_) {
        dl.drawText(bounds_, std::to_string(static_cast<int>(std::round(progress_ * 100.0f))) + "%",
                    theme.color.text.primary, 10.5f, FontFamilyKind::DisplayMono, 600,
                    TextAlignH::Center, TextAlignV::Middle);
    }
}

// 49. ProgressBar (Linear Horizontal Progress — derives cleanly from ProgressIndicator!)
ProgressBar::ProgressBar(ApplicationContext* ctx) : ProgressIndicator(ctx) {
    style().width = -1.0f;
    style().height = 24.0f;
}

void ProgressBar::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float bar_y = label_.empty() ? (bounds_.center().y - 3.0f) : (bounds_.bottom() - 7.0f);
    if (!label_.empty()) {
        dl.drawText({bounds_.x, bounds_.y, bounds_.w - 48.0f, 16.0f}, label_,
                    theme.color.text.secondary, theme.typography.size_xs);
    }
    if (show_pct_ && !label_.empty()) {
        dl.drawText({bounds_.right() - 48.0f, bounds_.y, 48.0f, 16.0f},
                    std::to_string(static_cast<int>(std::round(progress_ * 100.0f))) + "%",
                    theme.color.accent.primary, theme.typography.size_xs, FontFamilyKind::DisplayMono,
                    700, TextAlignH::Right);
    }
    dl.drawRoundedRect({bounds_.x, bar_y, bounds_.w, 6.0f}, 3.0f, theme.color.bg.surface_subtle);
    if (indeterminate_) {
        const float seg_w = std::max(28.0f, bounds_.w * 0.30f);
        const float seg_x = bounds_.x + (bounds_.w - seg_w) * 0.5f;
        dl.drawRoundedRect({seg_x, bar_y, seg_w, 6.0f}, 3.0f, theme.color.accent.primary);
    } else {
        dl.drawRoundedRect({bounds_.x, bar_y, bounds_.w * progress_, 6.0f}, 3.0f, theme.color.accent.primary);
    }
}

// 50. Spinner (30 FPS Decorative Cap)
Spinner::Spinner(float size_dp, ApplicationContext* ctx) : Widget(ctx) {
    style().width = size_dp;
    style().height = size_dp;
}

void Spinner::advanceAngle(float dt_sec, bool reduced_motion) noexcept {
    if (reduced_motion) return;
    angle_deg_ = std::fmod(angle_deg_ + dt_sec * 240.0f, 360.0f);
    markVisualDirty();
}

void Spinner::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float rad = std::min(bounds_.w, bounds_.h) * 0.5f - 2.5f;
    dl.drawArc(bounds_.center(), rad, 2.5f, 0.0f, 360.0f, theme.color.border.subtle);
    dl.drawArc(bounds_.center(), rad, 2.5f, angle_deg_, 110.0f, theme.color.accent.primary);
}

// 51. SkeletonScreen
SkeletonScreen::SkeletonScreen(ApplicationContext* ctx) : Widget(ctx) { style().height = 64.0f; }

void SkeletonScreen::onRender(DrawList& dl, const ThemeTokens& theme) {
    float y = bounds_.y;
    for (int i = 0; i < lines_; ++i) {
        const float w = (i + 1 == lines_) ? bounds_.w * 0.65f : bounds_.w;
        dl.drawRoundedRect({bounds_.x, y, w, 12.0f}, theme.radius.sm, theme.color.bg.surface_elevated);
        y += 20.0f;
    }
}

} // namespace gauderio::ui
