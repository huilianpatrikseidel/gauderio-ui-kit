#include "guik/core/primitives/widget.hpp"
#include "guik/core/application.hpp"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cmath>

namespace gauderio::ui {

namespace {

[[nodiscard]] constexpr float resolveSpacingField(SpacingToken token, const SpacingTokens& sp) noexcept {
    switch (token) {
        case SpacingToken::None: return 0.0f;
        case SpacingToken::Xxs:  return sp.xxs;
        case SpacingToken::Xs:   return sp.xs;
        case SpacingToken::Sm:   return sp.sm;
        case SpacingToken::Md:   return sp.md;
        case SpacingToken::Lg:   return sp.lg;
        case SpacingToken::Xl:   return sp.xl;
    }
    return 0.0f;
}

} // namespace

void Widget::bindSpacingField(SpacingTokenBindings::BoundValue& bv,
                              float& dst,
                              SpacingToken tok,
                              const SpacingTokens& sp) noexcept {
    const float px = resolveSpacingField(tok, sp);
    bv.token = tok;
    bv.resolved = px;
    dst = px;
}

void Widget::refreshSpacingField(SpacingTokenBindings::BoundValue& bv,
                                 float& dst,
                                 const SpacingTokens& sp,
                                 bool& changed) noexcept {
    if (!bv.token.has_value()) return;
    if (std::abs(dst - bv.resolved) > 1e-4f) {
        bv.token.reset();
        return;
    }
    const float px = resolveSpacingField(*bv.token, sp);
    bv.resolved = px;
    if (std::abs(dst - px) > 1e-4f) {
        dst = px;
        changed = true;
    }
}

Widget::Widget(ApplicationContext* ctx) : ctx_(ctx), yg_node_(YGNodeNew()) {
    if (ctx_ && ctx_->registry()) {
        id_ = ctx_->registry()->registerWidget(this);
    }
}

Widget::~Widget() {
    clearChildren();
    if (ctx_ && ctx_->registry() && id_ != 0) {
        ctx_->registry()->unregisterWidget(id_);
    }
    if (yg_node_) {
        YGNodeFree(yg_node_);
        yg_node_ = nullptr;
    }
}

void Widget::attachContext(ApplicationContext* ctx) {
    if (ctx_ == ctx) return;
    if (ctx_ && ctx_->registry() && id_ != 0) {
        ctx_->registry()->unregisterWidget(id_);
        id_ = 0;
    }
    ctx_ = ctx;
    if (ctx_ && ctx_->registry()) {
        id_ = ctx_->registry()->registerWidget(this);
    }
    if (ctx_) {
        resolveSpacing(ctx_->tokens());
    }
    for (auto& c : children_) {
        c->attachContext(ctx);
    }
}

WeakRef<Widget> Widget::weakSelf() const noexcept {
    if (!ctx_ || !ctx_->registry() || id_ == 0) return {};
    return WeakRef<Widget>(ctx_->registry(), id_);
}

Widget* Widget::addChild(WidgetPtr child) {
    if (!child) return nullptr;
    child->parent_ = this;
    if (ctx_ && child->ctx_ == nullptr) {
        child->attachContext(ctx_);
    }
    const size_t idx = children_.size();
    YGNodeInsertChild(yg_node_, child->yg_node_, idx);
    Widget* raw = child.get();
    children_.push_back(std::move(child));
    markLayoutDirty();
    return raw;
}

WidgetPtr Widget::removeChild(Widget* child) {
    auto it = std::find_if(children_.begin(), children_.end(),
                           [&](const WidgetPtr& p) { return p.get() == child; });
    if (it == children_.end()) return nullptr;
    YGNodeRemoveChild(yg_node_, (*it)->yg_node_);
    (*it)->parent_ = nullptr;
    WidgetPtr out = std::move(*it);
    children_.erase(it);
    markLayoutDirty();
    return out;
}

void Widget::clearChildren() {
    for (auto& c : children_) {
        if (c && c->yg_node_ && yg_node_) {
            YGNodeRemoveChild(yg_node_, c->yg_node_);
        }
        if (c) c->parent_ = nullptr;
    }
    children_.clear();
    markLayoutDirty();
}

void Widget::markLayoutDirty() noexcept {
    layout_dirty_ = true;
    visual_dirty_ = true;
    if (parent_) parent_->markLayoutDirty();
}

void Widget::markVisualDirty() noexcept {
    visual_dirty_ = true;
    if (parent_) parent_->markVisualDirty();
}

void Widget::applyStyleToYoga() {
    if (!yg_node_) return;
    if (ctx_) {
        resolveSpacing(ctx_->tokens());
    }
    YGNodeStyleSetDisplay(yg_node_, visible_ ? YGDisplayFlex : YGDisplayNone);

    switch (style_.direction) {
        case FlexDirection::Row: YGNodeStyleSetFlexDirection(yg_node_, YGFlexDirectionRow); break;
        case FlexDirection::Column: YGNodeStyleSetFlexDirection(yg_node_, YGFlexDirectionColumn); break;
        case FlexDirection::RowReverse: YGNodeStyleSetFlexDirection(yg_node_, YGFlexDirectionRowReverse); break;
        case FlexDirection::ColumnReverse: YGNodeStyleSetFlexDirection(yg_node_, YGFlexDirectionColumnReverse); break;
    }
    YGNodeStyleSetFlexWrap(yg_node_, style_.flex_wrap == FlexWrap::Wrap ? YGWrapWrap : YGWrapNoWrap);
    switch (style_.align_items) {
        case AlignItems::Stretch: YGNodeStyleSetAlignItems(yg_node_, YGAlignStretch); break;
        case AlignItems::FlexStart: YGNodeStyleSetAlignItems(yg_node_, YGAlignFlexStart); break;
        case AlignItems::Center: YGNodeStyleSetAlignItems(yg_node_, YGAlignCenter); break;
        case AlignItems::FlexEnd: YGNodeStyleSetAlignItems(yg_node_, YGAlignFlexEnd); break;
    }
    switch (style_.justify_content) {
        case JustifyContent::FlexStart: YGNodeStyleSetJustifyContent(yg_node_, YGJustifyFlexStart); break;
        case JustifyContent::Center: YGNodeStyleSetJustifyContent(yg_node_, YGJustifyCenter); break;
        case JustifyContent::FlexEnd: YGNodeStyleSetJustifyContent(yg_node_, YGJustifyFlexEnd); break;
        case JustifyContent::SpaceBetween: YGNodeStyleSetJustifyContent(yg_node_, YGJustifySpaceBetween); break;
        case JustifyContent::SpaceAround: YGNodeStyleSetJustifyContent(yg_node_, YGJustifySpaceAround); break;
        case JustifyContent::SpaceEvenly: YGNodeStyleSetJustifyContent(yg_node_, YGJustifySpaceEvenly); break;
    }

    YGNodeStyleSetFlexGrow(yg_node_, style_.flex_grow);
    YGNodeStyleSetFlexShrink(yg_node_, style_.flex_shrink);
    if (style_.width >= 0.0f) YGNodeStyleSetWidth(yg_node_, style_.width);
    else YGNodeStyleSetWidthAuto(yg_node_);
    if (style_.height >= 0.0f) YGNodeStyleSetHeight(yg_node_, style_.height);
    else YGNodeStyleSetHeightAuto(yg_node_);

    if (style_.min_width >= 0.0f) YGNodeStyleSetMinWidth(yg_node_, style_.min_width);
    else YGNodeStyleSetMinWidth(yg_node_, YGUndefined);
    if (style_.min_height >= 0.0f) YGNodeStyleSetMinHeight(yg_node_, style_.min_height);
    else YGNodeStyleSetMinHeight(yg_node_, YGUndefined);
    if (style_.max_width >= 0.0f) YGNodeStyleSetMaxWidth(yg_node_, style_.max_width);
    else YGNodeStyleSetMaxWidth(yg_node_, YGUndefined);
    if (style_.max_height >= 0.0f) YGNodeStyleSetMaxHeight(yg_node_, style_.max_height);
    else YGNodeStyleSetMaxHeight(yg_node_, YGUndefined);

    YGNodeStyleSetGap(yg_node_, YGGutterAll, style_.gap);
    YGNodeStyleSetPadding(yg_node_, YGEdgeTop, style_.padding.top);
    YGNodeStyleSetPadding(yg_node_, YGEdgeRight, style_.padding.right);
    YGNodeStyleSetPadding(yg_node_, YGEdgeBottom, style_.padding.bottom);
    YGNodeStyleSetPadding(yg_node_, YGEdgeLeft, style_.padding.left);
    YGNodeStyleSetMargin(yg_node_, YGEdgeTop, style_.margin.top);
    YGNodeStyleSetMargin(yg_node_, YGEdgeRight, style_.margin.right);
    YGNodeStyleSetMargin(yg_node_, YGEdgeBottom, style_.margin.bottom);
    YGNodeStyleSetMargin(yg_node_, YGEdgeLeft, style_.margin.left);

    if (style_.position_absolute) {
        YGNodeStyleSetPositionType(yg_node_, YGPositionTypeAbsolute);
        YGNodeStyleSetPosition(yg_node_, YGEdgeLeft, style_.pos_left);
        YGNodeStyleSetPosition(yg_node_, YGEdgeTop, style_.pos_top);
    } else {
        YGNodeStyleSetPositionType(yg_node_, YGPositionTypeRelative);
    }

    for (auto& c : children_) {
        c->applyStyleToYoga();
    }
}

void Widget::computeLayout(float available_w, float available_h, TextDirection dir) {
    applyStyleToYoga();
    YGNodeCalculateLayout(yg_node_, available_w, available_h,
                          (dir == TextDirection::RTL) ? YGDirectionRTL : YGDirectionLTR);
    syncBoundsFromYoga({0.0f, 0.0f});
    layout_dirty_ = false;
}

void Widget::syncBoundsFromYoga(Vec2F parent_origin) {
    const float lx = YGNodeLayoutGetLeft(yg_node_);
    const float ly = YGNodeLayoutGetTop(yg_node_);
    const float lw = YGNodeLayoutGetWidth(yg_node_);
    const float lh = YGNodeLayoutGetHeight(yg_node_);
    bounds_ = {parent_origin.x + lx, parent_origin.y + ly, std::max(0.0f, lw), std::max(0.0f, lh)};
    for (auto& c : children_) {
        c->syncBoundsFromYoga({bounds_.x, bounds_.y});
    }
}

float Widget::spacingPx(SpacingToken token) const noexcept {
    if (ctx_) {
        return resolveSpacingField(token, ctx_->tokens().spacing);
    }
    return resolveSpacingField(token, SpacingTokens{});
}

void Widget::setGap(SpacingToken token) noexcept {
    const SpacingTokens sp = ctx_ ? ctx_->tokens().spacing : SpacingTokens{};
    bindSpacingField(spacing_bindings_.gap, style_.gap, token, sp);
    markLayoutDirty();
}

void Widget::setPadding(SpacingToken all) noexcept {
    setPadding(all, all, all, all);
}

void Widget::setPadding(SpacingToken vertical, SpacingToken horizontal) noexcept {
    setPadding(vertical, horizontal, vertical, horizontal);
}

void Widget::setPadding(SpacingToken top, SpacingToken right, SpacingToken bottom, SpacingToken left) noexcept {
    const SpacingTokens sp = ctx_ ? ctx_->tokens().spacing : SpacingTokens{};
    bindSpacingField(spacing_bindings_.pad_top, style_.padding.top, top, sp);
    bindSpacingField(spacing_bindings_.pad_right, style_.padding.right, right, sp);
    bindSpacingField(spacing_bindings_.pad_bottom, style_.padding.bottom, bottom, sp);
    bindSpacingField(spacing_bindings_.pad_left, style_.padding.left, left, sp);
    markLayoutDirty();
}

void Widget::setMargin(SpacingToken all) noexcept {
    setMargin(all, all, all, all);
}

void Widget::setMargin(SpacingToken vertical, SpacingToken horizontal) noexcept {
    setMargin(vertical, horizontal, vertical, horizontal);
}

void Widget::setMargin(SpacingToken top, SpacingToken right, SpacingToken bottom, SpacingToken left) noexcept {
    const SpacingTokens sp = ctx_ ? ctx_->tokens().spacing : SpacingTokens{};
    bindSpacingField(spacing_bindings_.mar_top, style_.margin.top, top, sp);
    bindSpacingField(spacing_bindings_.mar_right, style_.margin.right, right, sp);
    bindSpacingField(spacing_bindings_.mar_bottom, style_.margin.bottom, bottom, sp);
    bindSpacingField(spacing_bindings_.mar_left, style_.margin.left, left, sp);
    markLayoutDirty();
}

void Widget::resolveSpacing(const ThemeTokens& theme) noexcept {
    bool changed = false;
    refreshSpacingField(spacing_bindings_.gap, style_.gap, theme.spacing, changed);
    refreshSpacingField(spacing_bindings_.pad_top, style_.padding.top, theme.spacing, changed);
    refreshSpacingField(spacing_bindings_.pad_right, style_.padding.right, theme.spacing, changed);
    refreshSpacingField(spacing_bindings_.pad_bottom, style_.padding.bottom, theme.spacing, changed);
    refreshSpacingField(spacing_bindings_.pad_left, style_.padding.left, theme.spacing, changed);
    refreshSpacingField(spacing_bindings_.mar_top, style_.margin.top, theme.spacing, changed);
    refreshSpacingField(spacing_bindings_.mar_right, style_.margin.right, theme.spacing, changed);
    refreshSpacingField(spacing_bindings_.mar_bottom, style_.margin.bottom, theme.spacing, changed);
    refreshSpacingField(spacing_bindings_.mar_left, style_.margin.left, theme.spacing, changed);
    if (changed) {
        markLayoutDirty();
    }
}

A11yNode Widget::buildA11yNode() const {
    A11yNode n{};
    n.id = id_;
    n.role = accessibleRole();
    n.name = accessible_label_;
    n.bounds = bounds_;
    n.focusable = isFocusable();
    return n;
}

void Widget::renderTree(DrawList& dl, const ThemeTokens& theme, bool debug_yoga_overlay) {
    if (!visible_) return;
    onRender(dl, theme);

    if (clip_children_) dl.pushClip(bounds_);
    for (auto& c : children_) {
        c->renderTree(dl, theme, debug_yoga_overlay);
    }
    if (clip_children_) dl.popClip();

    onRenderOverlay(dl, theme);

    if (debug_yoga_overlay) {
        dl.drawRoundedRect(bounds_, 0.0f, Color::transparent(),
                           Color::fromRgba8(56, 189, 248, 120), 1.0f);
    }
    visual_dirty_ = false;
}

// ============================================================================
// Control
// ============================================================================
ControlState Control::controlState() const noexcept {
    if (!enabled_) return ControlState::Disabled;
    ControlState st = ControlState::Normal;
    if (hovered_) st = st | ControlState::Hovered;
    if (pressed_) st = st | ControlState::Pressed;
    if (focused_) st = st | ControlState::Focused;
    if (focus_visible_) st = st | ControlState::FocusVisible;
    return st;
}

void Control::onPointerEvent(PointerEvent& ev) {
    if (!enabled_) return;
    if (ev.phase != EventPhase::Target) return;
    switch (ev.kind) {
        case PointerEventKind::Enter:
            hovered_ = true;
            onHoverChanged.emit(true);
            markVisualDirty();
            break;
        case PointerEventKind::Leave:
            hovered_ = false;
            pressed_ = false;
            onHoverChanged.emit(false);
            markVisualDirty();
            break;
        case PointerEventKind::Down:
            if (ev.button == PointerButton::Left) {
                pressed_ = true;
                markVisualDirty();
            }
            break;
        case PointerEventKind::Up:
            if (pressed_) {
                pressed_ = false;
                markVisualDirty();
            }
            break;
        default: break;
    }
}

void Control::onFocusChanged(bool focused, bool focus_visible) {
    focused_ = focused;
    focus_visible_ = focus_visible;
    onFocusSignal.emit(focused);
    markVisualDirty();
}

// ============================================================================
// InputControl
// ============================================================================
ControlState InputControl::controlState() const noexcept {
    ControlState st = Control::controlState();
    if (read_only_) st = st | ControlState::ReadOnly;
    if (dirty_) st = st | ControlState::Dirty;
    if (validation_state_ == ValidationState::Error) st = st | ControlState::Error;
    else if (validation_state_ == ValidationState::Warning) st = st | ControlState::Warning;
    return st;
}

// ============================================================================
// RangeControl
// ============================================================================
void RangeControl::setValue(double v, bool emit_signal) {
    v = std::clamp(v, min_value_, max_value_);
    if (step_ > 0.0) {
        const double rem = std::fmod(std::abs(min_value_), step_);
        const double base = (rem > 1e-6 && (step_ - rem) > 1e-6) ? 0.0 : min_value_;
        v = base + std::round((v - base) / step_) * step_;
        v = std::clamp(v, min_value_, max_value_);
    }
    if (std::abs(v - value_) < 1e-12) return;
    value_ = v;
    markVisualDirty();
    if (emit_signal) {
        onValueChanged.emit(value_, normalized());
    }
}

void RangeControl::setNormalized(double norm, bool emit_signal) {
    norm = std::clamp(norm, 0.0, 1.0);
    double v = min_value_ + norm * (max_value_ - min_value_);
    if (scale_ == RangeScale::Logarithmic && min_value_ > 0.0 && max_value_ > min_value_) {
        v = min_value_ * std::pow(max_value_ / min_value_, norm);
    }
    setValue(v, emit_signal);
}

double RangeControl::normalized() const noexcept {
    if (max_value_ <= min_value_) return 0.0;
    if (scale_ == RangeScale::Logarithmic && min_value_ > 0.0 && value_ > 0.0) {
        return std::clamp(std::log(value_ / min_value_) / std::log(max_value_ / min_value_), 0.0, 1.0);
    }
    return std::clamp((value_ - min_value_) / (max_value_ - min_value_), 0.0, 1.0);
}

void RangeControl::resetToDefault(bool emit_signal) {
    setValue(default_value_, emit_signal);
    if (emit_signal) {
        onResetToDefault.emit(value_);
        onValueCommitted.emit(value_);
    }
}

ControlState RangeControl::controlState() const noexcept {
    ControlState st = InputControl::controlState();
    if (dragging_) st = st | ControlState::Dragging;
    if (fine_adjusting_) st = st | ControlState::FineAdjusting;
    return st;
}

A11yNode RangeControl::buildA11yNode() const {
    auto n = InputControl::buildA11yNode();
    n.numeric_value = value_;
    n.min_value = min_value_;
    n.max_value = max_value_;
    n.disabled = !enabled_;
    return n;
}

// ============================================================================
// OverlayBase & MenuBase
// ============================================================================
void OverlayBase::open() {
    if (open_) return;
    open_ = true;
    setVisible(true);
    onOpenChanged.emit(true);
}

void OverlayBase::close() {
    if (!open_) return;
    bool allow = true;
    onBeforeClose.emit(allow);
    if (!allow) return;
    open_ = false;
    setVisible(false);
    onOpenChanged.emit(false);
}

void OverlayBase::onKeyEvent(KeyEvent& ev) {
    if (ev.pressed && close_on_escape_ && ev.scancode == SDL_SCANCODE_ESCAPE) {
        close();
        ev.consume();
    }
}

void MenuBase::triggerItem(size_t index) {
    if (index >= items_.size()) return;
    auto& it = items_[index];
    if (!it.enabled || it.is_separator) return;
    if (it.action) it.action();
    onItemTriggered.emit(it.id);
    close();
}

// ============================================================================
// InteractivePlotCanvas
// ============================================================================
Vec2F InteractivePlotCanvas::dataToScreen(Vec2D d) const noexcept {
    const double rx = std::max(1e-9, view_max_.x - view_min_.x);
    const double ry = std::max(1e-9, view_max_.y - view_min_.y);
    const float u = static_cast<float>((d.x - view_min_.x) / rx);
    const float v = static_cast<float>((d.y - view_min_.y) / ry);
    return {bounds_.x + u * bounds_.w, bounds_.bottom() - v * bounds_.h};
}

Vec2D InteractivePlotCanvas::screenToData(Vec2F s) const noexcept {
    const double u = (bounds_.w > 0.0f) ? static_cast<double>((s.x - bounds_.x) / bounds_.w) : 0.0;
    const double v = (bounds_.h > 0.0f) ? static_cast<double>((bounds_.bottom() - s.y) / bounds_.h) : 0.0;
    return {
        view_min_.x + u * (view_max_.x - view_min_.x),
        view_min_.y + v * (view_max_.y - view_min_.y),
    };
}

void InteractivePlotCanvas::setZoom(float zoom, float min_z, float max_z) noexcept {
    zoom_ = std::clamp(zoom, min_z, max_z);
    markVisualDirty();
}

Vec2F InteractivePlotCanvas::worldToScreen(Vec2F w) const noexcept {
    return {bounds_.x + pan_.x + w.x * zoom_, bounds_.y + pan_.y + w.y * zoom_};
}

Vec2F InteractivePlotCanvas::screenToWorld(Vec2F s) const noexcept {
    const float inv = (zoom_ > 1e-4f) ? (1.0f / zoom_) : 1.0f;
    return {(s.x - bounds_.x - pan_.x) * inv, (s.y - bounds_.y - pan_.y) * inv};
}

void InteractivePlotCanvas::zoomAtScreenPoint(Vec2F screen_pos, float factor, float min_z, float max_z) noexcept {
    const Vec2F before = screenToWorld(screen_pos);
    zoom_ = std::clamp(zoom_ * factor, min_z, max_z);
    pan_.x = (screen_pos.x - bounds_.x) - before.x * zoom_;
    pan_.y = (screen_pos.y - bounds_.y) - before.y * zoom_;
    markVisualDirty();
}

void InteractivePlotCanvas::drawWorldGrid(DrawList& dl, Color line_col, float world_step) const {
    const float step = std::max(12.0f, world_step * zoom_);
    const float ox = std::fmod(pan_.x, step);
    const float oy = std::fmod(pan_.y, step);
    for (float x = bounds_.x + ox; x < bounds_.right(); x += step) {
        if (x >= bounds_.x) dl.drawLine({x, bounds_.y}, {x, bounds_.bottom()}, 1.0f, line_col);
    }
    for (float y = bounds_.y + oy; y < bounds_.bottom(); y += step) {
        if (y >= bounds_.y) dl.drawLine({bounds_.x, y}, {bounds_.right(), y}, 1.0f, line_col);
    }
}

int32_t InteractivePlotCanvas::hitHandlePoint(const Vec2F* pts, size_t count, Vec2F pos, float radius_sq) noexcept {
    if (!pts) return -1;
    for (size_t i = 0; i < count; ++i) {
        const float dx = pos.x - pts[i].x;
        const float dy = pos.y - pts[i].y;
        if (dx * dx + dy * dy <= radius_sq) return static_cast<int32_t>(i);
    }
    return -1;
}

void InteractivePlotCanvas::drawHandlePoint(DrawList& dl, Vec2F center, Color fill, bool highlighted,
                                            float base_r, float hi_r, float halo_r, float stroke_w) {
    if (highlighted) dl.drawCircle(center, halo_r, fill.withAlpha(0.24f));
    dl.drawCircle(center, highlighted ? hi_r : base_r, fill, Color::white(), stroke_w);
}

void InteractivePlotCanvas::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.input, theme.color.border.subtle, 1.0f);
    if (!show_grid_) return;
    for (int i = 1; i < grid_divisions_; ++i) {
        const float frac = static_cast<float>(i) / static_cast<float>(grid_divisions_);
        const float x = bounds_.x + frac * bounds_.w;
        const float y = bounds_.y + frac * bounds_.h;
        dl.drawLine({x, bounds_.y}, {x, bounds_.bottom()}, 1.0f, theme.color.music.grid_beat);
        dl.drawLine({bounds_.x, y}, {bounds_.right(), y}, 1.0f, theme.color.music.grid_beat);
    }
}

// ============================================================================
// ScrollView & VirtualScrollView
// ============================================================================
ScrollView::ScrollView(ApplicationContext* ctx) : Widget(ctx) {
    clip_children_ = true;
}

void ScrollView::applyStyleToYoga() {
    Widget::applyStyleToYoga();
    if (yg_node_) {
        YGNodeStyleSetOverflow(yg_node_, YGOverflowScroll);
        // Prevent scrolled child content from forcing flex ancestors or fixed chrome bars to shrink.
        if (scroll_y_enabled_ && style_.min_height < 0.0f) {
            YGNodeStyleSetMinHeight(yg_node_, 0.0f);
        }
        if (scroll_x_enabled_ && style_.min_width < 0.0f) {
            YGNodeStyleSetMinWidth(yg_node_, 0.0f);
        }
    }
    for (auto& c : children_) {
        if (c && c->visible() && c->style().flex_shrink != 0.0f && c->style().flex_grow == 0.0f && c->yogaNode()) {
            // Preserve natural child sizes inside scroll containers unless explicitly flexing
            if (style_.direction == FlexDirection::Column || style_.direction == FlexDirection::Row) {
                YGNodeStyleSetFlexShrink(c->yogaNode(), 0.0f);
            }
        }
    }
}

void ScrollView::syncBoundsFromYoga(Vec2F parent_origin) {
    const float lx = YGNodeLayoutGetLeft(yg_node_);
    const float ly = YGNodeLayoutGetTop(yg_node_);
    const float lw = YGNodeLayoutGetWidth(yg_node_);
    const float lh = YGNodeLayoutGetHeight(yg_node_);
    bounds_ = {parent_origin.x + lx, parent_origin.y + ly, std::max(0.0f, lw), std::max(0.0f, lh)};

    if (auto_content_size_ && !children_.empty()) {
        float max_x = 0.0f;
        float max_y = 0.0f;
        for (const auto& c : children_) {
            if (!c || !c->visible() || !c->yogaNode()) continue;
            // First compute unshifted yoga layout extents
            const float cx = YGNodeLayoutGetLeft(c->yogaNode()) + YGNodeLayoutGetWidth(c->yogaNode());
            const float cy = YGNodeLayoutGetTop(c->yogaNode()) + YGNodeLayoutGetHeight(c->yogaNode());
            max_x = std::max(max_x, cx + style_.padding.right);
            max_y = std::max(max_y, cy + style_.padding.bottom);
        }
        content_size_ = {max_x, max_y};
    }
    clampScroll();

    const Vec2F scrolled_origin{bounds_.x - scroll_offset_.x, bounds_.y - scroll_offset_.y};
    for (auto& c : children_) {
        c->syncBoundsFromYoga(scrolled_origin);
    }
}

void ScrollView::setScrollOffset(Vec2F offset) noexcept {
    scroll_offset_ = offset;
    clampScroll();
    markLayoutDirty();
    markVisualDirty();
    onScrollChanged.emit(scroll_offset_);
}

void ScrollView::clampScroll() noexcept {
    const float max_x = std::max(0.0f, content_size_.x - bounds_.w);
    const float max_y = std::max(0.0f, content_size_.y - bounds_.h);
    scroll_offset_.x = scroll_x_enabled_ ? std::clamp(scroll_offset_.x, 0.0f, max_x) : 0.0f;
    scroll_offset_.y = scroll_y_enabled_ ? std::clamp(scroll_offset_.y, 0.0f, max_y) : 0.0f;
}

RectF ScrollView::verticalScrollbarThumbRect() const noexcept {
    if (!scroll_y_enabled_ || content_size_.y <= bounds_.h + 1.0f || bounds_.h <= 16.0f) return {};
    const float track_w = 6.0f;
    const float track_x = bounds_.right() - track_w - 2.0f;
    const float ratio = bounds_.h / content_size_.y;
    const float thumb_h = std::max(24.0f, bounds_.h * ratio);
    const float max_scroll = std::max(1.0f, content_size_.y - bounds_.h);
    const float thumb_y = bounds_.y + (scroll_offset_.y / max_scroll) * (bounds_.h - thumb_h);
    return {track_x, thumb_y, track_w, thumb_h};
}

RectF ScrollView::horizontalScrollbarThumbRect() const noexcept {
    if (!scroll_x_enabled_ || content_size_.x <= bounds_.w + 1.0f || bounds_.w <= 16.0f) return {};
    const float track_h = 6.0f;
    const float track_y = bounds_.bottom() - track_h - 2.0f;
    const float ratio = bounds_.w / content_size_.x;
    const float thumb_w = std::max(24.0f, bounds_.w * ratio);
    const float max_scroll = std::max(1.0f, content_size_.x - bounds_.w);
    const float thumb_x = bounds_.x + (scroll_offset_.x / max_scroll) * (bounds_.w - thumb_w);
    return {thumb_x, track_y, thumb_w, track_h};
}

void ScrollView::onPointerEvent(PointerEvent& ev) {
    const RectF thumb = verticalScrollbarThumbRect();
    if (!thumb.empty()) {
        const RectF hit_strip{bounds_.right() - 12.0f, bounds_.y, 12.0f, bounds_.h};
        if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left &&
            (ev.phase == EventPhase::Capture || ev.phase == EventPhase::Target) &&
            hit_strip.contains(ev.pos)) {
            if (thumb.contains(ev.pos)) {
                dragging_vbar_ = true;
                drag_vbar_start_y_ = ev.pos.y;
                drag_vbar_start_scroll_ = scroll_offset_.y;
            } else {
                const float max_scroll = std::max(1.0f, content_size_.y - bounds_.h);
                const float frac = std::clamp((ev.pos.y - bounds_.y - thumb.h * 0.5f) /
                                              std::max(1.0f, bounds_.h - thumb.h), 0.0f, 1.0f);
                setScrollOffset({scroll_offset_.x, frac * max_scroll});
                dragging_vbar_ = true;
                drag_vbar_start_y_ = ev.pos.y;
                drag_vbar_start_scroll_ = scroll_offset_.y;
            }
            ev.consume();
            return;
        }
        if (dragging_vbar_) {
            if (ev.kind == PointerEventKind::Move) {
                const float max_scroll = std::max(1.0f, content_size_.y - bounds_.h);
                const float avail = std::max(1.0f, bounds_.h - thumb.h);
                const float dy = ev.pos.y - drag_vbar_start_y_;
                setScrollOffset({scroll_offset_.x, drag_vbar_start_scroll_ + (dy / avail) * max_scroll});
                ev.consume();
                return;
            }
            if (ev.kind == PointerEventKind::Up) {
                dragging_vbar_ = false;
                ev.consume();
                return;
            }
        }
    }

    const RectF hthumb = horizontalScrollbarThumbRect();
    if (!hthumb.empty()) {
        const RectF hit_strip{bounds_.x, bounds_.bottom() - 12.0f, bounds_.w, 12.0f};
        if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left &&
            (ev.phase == EventPhase::Capture || ev.phase == EventPhase::Target) &&
            hit_strip.contains(ev.pos)) {
            if (hthumb.contains(ev.pos)) {
                dragging_hbar_ = true;
                drag_hbar_start_x_ = ev.pos.x;
                drag_hbar_start_scroll_ = scroll_offset_.x;
            } else {
                const float max_scroll = std::max(1.0f, content_size_.x - bounds_.w);
                const float frac = std::clamp((ev.pos.x - bounds_.x - hthumb.w * 0.5f) /
                                              std::max(1.0f, bounds_.w - hthumb.w), 0.0f, 1.0f);
                setScrollOffset({frac * max_scroll, scroll_offset_.y});
                dragging_hbar_ = true;
                drag_hbar_start_x_ = ev.pos.x;
                drag_hbar_start_scroll_ = scroll_offset_.x;
            }
            ev.consume();
            return;
        }
        if (dragging_hbar_) {
            if (ev.kind == PointerEventKind::Move) {
                const float max_scroll = std::max(1.0f, content_size_.x - bounds_.w);
                const float avail = std::max(1.0f, bounds_.w - hthumb.w);
                const float dx = ev.pos.x - drag_hbar_start_x_;
                setScrollOffset({drag_hbar_start_scroll_ + (dx / avail) * max_scroll, scroll_offset_.y});
                ev.consume();
                return;
            }
            if (ev.kind == PointerEventKind::Up) {
                dragging_hbar_ = false;
                ev.consume();
                return;
            }
        }
    }
}

void ScrollView::onWheelEvent(WheelEvent& ev) {
    if (!scroll_y_enabled_ && !scroll_x_enabled_) return;
    Vec2F next = scroll_offset_;
    if (scroll_y_enabled_) next.y -= ev.scroll_delta.y * 42.0f;
    if (scroll_x_enabled_) {
        const float dx = (std::abs(ev.scroll_delta.x) > 0.01f) ? ev.scroll_delta.x
                         : (!scroll_y_enabled_ ? ev.scroll_delta.y : 0.0f);
        next.x -= dx * 42.0f;
    }
    setScrollOffset(next);
    ev.consume();
}

void ScrollView::onRender(DrawList& /*dl*/, const ThemeTokens& /*theme*/) {}

void ScrollView::onRenderOverlay(DrawList& dl, const ThemeTokens& theme) {
    const RectF thumb = verticalScrollbarThumbRect();
    if (!thumb.empty()) {
        dl.drawRoundedRect(thumb, std::min(thumb.w * 0.5f, theme.radius.md),
                           dragging_vbar_ ? theme.color.accent.primary
                                          : theme.color.border.def.withAlpha(0.60f));
    }
    const RectF hthumb = horizontalScrollbarThumbRect();
    if (!hthumb.empty()) {
        dl.drawRoundedRect(hthumb, std::min(hthumb.h * 0.5f, theme.radius.md),
                           dragging_hbar_ ? theme.color.accent.primary
                                          : theme.color.border.def.withAlpha(0.60f));
    }
}

void VirtualScrollView::setUniformItemCount(size_t count, float item_height, size_t columns) {
    item_count_ = count;
    columns_ = std::max<size_t>(1, columns);
    uniform_height_ = std::max(8.0f, item_height);
    variable_heights_ = false;
    prefix_heights_.clear();
    const size_t rows = (item_count_ + columns_ - 1) / columns_;
    setContentSize({bounds_.w, static_cast<float>(rows) * uniform_height_});
}

void VirtualScrollView::setVariableItemHeights(std::vector<float> heights) {
    item_count_ = heights.size();
    columns_ = 1;
    variable_heights_ = true;
    prefix_heights_.resize(item_count_ + 1);
    prefix_heights_[0] = 0.0f;
    for (size_t i = 0; i < item_count_; ++i) {
        prefix_heights_[i + 1] = prefix_heights_[i] + std::max(8.0f, heights[i]);
    }
    setContentSize({bounds_.w, prefix_heights_.back()});
}

float VirtualScrollView::itemOffsetY(size_t index) const noexcept {
    if (index >= item_count_) return content_size_.y;
    if (variable_heights_) return prefix_heights_[index];
    return static_cast<float>(index / columns_) * uniform_height_;
}

float VirtualScrollView::itemHeight(size_t index) const noexcept {
    if (index >= item_count_) return 0.0f;
    if (variable_heights_) return prefix_heights_[index + 1] - prefix_heights_[index];
    return uniform_height_;
}

VisibleRange VirtualScrollView::visibleRange(size_t overscan) const noexcept {
    if (item_count_ == 0 || bounds_.h <= 0.0f) return {};
    const float view_top = scroll_offset_.y;
    const float view_bot = scroll_offset_.y + bounds_.h;

    if (!variable_heights_) {
        const size_t total_rows = (item_count_ + columns_ - 1) / columns_;
        size_t first_row = static_cast<size_t>(std::max(0.0f, view_top) / uniform_height_);
        size_t last_row = static_cast<size_t>(std::ceil(view_bot / uniform_height_));
        first_row = (first_row > overscan) ? (first_row - overscan) : 0;
        last_row = std::min(total_rows, last_row + overscan);
        const size_t first_idx = std::min(item_count_, first_row * columns_);
        const size_t last_idx = std::min(item_count_, last_row * columns_);
        return {first_idx, last_idx, static_cast<float>(first_row) * uniform_height_};
    }

    // O(log N) binary search over prefix sums for 100k+ variable-height rows!
    auto it_first = std::upper_bound(prefix_heights_.begin(), prefix_heights_.end(), view_top);
    size_t first = (it_first == prefix_heights_.begin())
                       ? 0
                       : static_cast<size_t>((it_first - prefix_heights_.begin()) - 1);
    auto it_last = std::lower_bound(prefix_heights_.begin(), prefix_heights_.end(), view_bot);
    size_t last = std::min(item_count_, static_cast<size_t>(it_last - prefix_heights_.begin()));

    first = (first > overscan) ? (first - overscan) : 0;
    last = std::min(item_count_, last + overscan);
    return {first, last, prefix_heights_[first]};
}

} // namespace gauderio::ui
