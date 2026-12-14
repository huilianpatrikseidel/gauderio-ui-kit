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

// 31. Overlay
Overlay::Overlay(ApplicationContext* ctx) : OverlayBase(ctx) {
    style().position_absolute = true;
    setVisible(false);
}

Overlay::~Overlay() {
    if (anim_id_ != 0 && ctx_) {
        ctx_->animations().cancel(anim_id_);
        anim_id_ = 0;
    }
}

float Overlay::effectiveOpacity() const noexcept {
    if (!animate_open_close_) return 1.0f;
    return open_ ? std::max(0.08f, std::clamp(anim_progress_, 0.0f, 1.0f))
                 : std::clamp(anim_progress_, 0.0f, 1.0f);
}

void Overlay::drawModalBackdrop(DrawList& dl, const ThemeTokens& theme, float opacity) const {
    if (!show_backdrop_) return;
    dl.drawRoundedRect(modalScrimRect(this, bounds_), {},
                       theme.color.bg.scrim.withAlpha(theme.color.bg.scrim.a * opacity));
}

void Overlay::open() {
    if (open_) return;
    open_ = true;
    setVisible(true);
    if (animate_open_close_) {
        animateOpenCloseTween(this, ctx_, anim_id_, anim_progress_, true, open_anim_ms_, close_anim_ms_);
    } else {
        anim_progress_ = 1.0f;
    }
    markVisualDirty();
    onOpenChanged.emit(true);
}

void Overlay::close() {
    if (!open_) return;
    bool allow = true;
    onBeforeClose.emit(allow);
    if (!allow) return;
    open_ = false;
    if (animate_open_close_) {
        animateOpenCloseTween(this, ctx_, anim_id_, anim_progress_, false, open_anim_ms_, close_anim_ms_);
    } else {
        anim_progress_ = 0.0f;
        setVisible(false);
    }
    markVisualDirty();
    onOpenChanged.emit(false);
}

bool Overlay::hitTestSelf(Vec2F point) const noexcept {
    if (!visible_ || !open_ || !bounds_.contains(point)) return false;
    return !pointHitsWindowControls(this, bounds_, point);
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
    const bool active = animate_open_close_ ? (open_ || anim_progress_ > 0.01f) : open_;
    if (!visible_ || !active) {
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
    if (!open_ && (!animate_open_close_ || anim_progress_ <= 0.01f)) return;
    drawModalBackdrop(dl, theme, effectiveOpacity());
}

} // namespace gauderio::ui
