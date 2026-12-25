#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <yoga/Yoga.h>

#include "guik/core/a11y/accessibility_bridge.hpp"
#include "guik/core/events.hpp"
#include "guik/core/i18n.hpp"
#include "guik/core/irenderer.hpp"
#include "guik/core/signal.hpp"
#include "guik/core/theme_tokens.hpp"
#include "guik/core/types.hpp"
#include "guik/core/weak_ref.hpp"

namespace gauderio::ui {

class ApplicationContext;
class Widget;

using WidgetPtr = std::unique_ptr<Widget>;

enum class FlexDirection : uint8_t { Row = 0, Column, RowReverse, ColumnReverse };
enum class FlexWrap : uint8_t { NoWrap = 0, Wrap };
enum class AlignItems : uint8_t { Stretch = 0, FlexStart, Center, FlexEnd };
enum class JustifyContent : uint8_t { FlexStart = 0, Center, FlexEnd, SpaceBetween, SpaceAround, SpaceEvenly };

enum class SpacingToken : uint8_t {
    None = 0,
    Xxs,
    Xs,
    Sm,
    Md,
    Lg,
    Xl
};

struct LayoutStyle {
    FlexDirection direction{FlexDirection::Column};
    FlexWrap flex_wrap{FlexWrap::NoWrap};
    AlignItems align_items{AlignItems::Stretch};
    JustifyContent justify_content{JustifyContent::FlexStart};
    float flex_grow{0.0f};
    float flex_shrink{1.0f};
    float width{-1.0f};       // < 0 means Auto
    float height{-1.0f};      // < 0 means Auto
    float min_width{-1.0f};
    float min_height{-1.0f};
    float max_width{-1.0f};
    float max_height{-1.0f};
    float gap{0.0f};
    Insets padding{};
    Insets margin{};
    bool position_absolute{false};
    float pos_left{0.0f};
    float pos_top{0.0f};
};

// ============================================================================
// Base Widget (Yoga Flexbox Node + Safe WeakRef Ownership + A11y + SDF Paint)
// ============================================================================
class Widget {
public:
    explicit Widget(ApplicationContext* ctx = nullptr);
    virtual ~Widget();

    Widget(const Widget&) = delete;
    Widget& operator=(const Widget&) = delete;

    // Ownership tree (unique_ptr down, raw non-owning parent up, WeakRef everywhere else!)
    Widget* addChild(WidgetPtr child);
    template <typename T, typename... Args>
    T* emplaceChild(Args&&... args) {
        auto ptr = std::make_unique<T>(std::forward<Args>(args)...);
        T* raw = ptr.get();
        addChild(std::move(ptr));
        return raw;
    }
    WidgetPtr removeChild(Widget* child);
    void clearChildren();

    [[nodiscard]] Widget* parent() const noexcept { return parent_; }
    [[nodiscard]] const std::vector<WidgetPtr>& children() const noexcept { return children_; }
    [[nodiscard]] WidgetId id() const noexcept { return id_; }
    [[nodiscard]] WeakRef<Widget> weakSelf() const noexcept;
    [[nodiscard]] ApplicationContext* context() const noexcept { return ctx_; }
    void attachContext(ApplicationContext* ctx);

    // Layout (Yoga Flexbox)
    LayoutStyle& style() noexcept { markLayoutDirty(); return style_; }
    [[nodiscard]] const LayoutStyle& style() const noexcept { return style_; }
    virtual void applyStyleToYoga();
    void computeLayout(float available_w, float available_h, TextDirection dir = TextDirection::LTR);
    virtual void syncBoundsFromYoga(Vec2F parent_origin = {0.0f, 0.0f});

    // Semantic token-resolved spacing helpers (ThemeTokens::spacing in logical dp)
    [[nodiscard]] static constexpr float spacingPx(SpacingToken token, const ThemeTokens& theme) noexcept {
        switch (token) {
            case SpacingToken::None: return 0.0f;
            case SpacingToken::Xxs:  return theme.spacing.xxs;
            case SpacingToken::Xs:   return theme.spacing.xs;
            case SpacingToken::Sm:   return theme.spacing.sm;
            case SpacingToken::Md:   return theme.spacing.md;
            case SpacingToken::Lg:   return theme.spacing.lg;
            case SpacingToken::Xl:   return theme.spacing.xl;
        }
        return 0.0f;
    }
    [[nodiscard]] static constexpr Insets spacingInsets(SpacingToken all, const ThemeTokens& theme) noexcept {
        return Insets::all(spacingPx(all, theme));
    }
    [[nodiscard]] static constexpr Insets spacingInsets(SpacingToken vertical,
                                                        SpacingToken horizontal,
                                                        const ThemeTokens& theme) noexcept {
        return Insets::symmetric(spacingPx(vertical, theme), spacingPx(horizontal, theme));
    }
    [[nodiscard]] static constexpr Insets spacingInsets(SpacingToken top,
                                                        SpacingToken right,
                                                        SpacingToken bottom,
                                                        SpacingToken left,
                                                        const ThemeTokens& theme) noexcept {
        return {spacingPx(top, theme), spacingPx(right, theme),
                spacingPx(bottom, theme), spacingPx(left, theme)};
    }

    [[nodiscard]] float spacingPx(SpacingToken token) const noexcept;
    void setGap(SpacingToken token) noexcept;
    void setPadding(SpacingToken all) noexcept;
    void setPadding(SpacingToken vertical, SpacingToken horizontal) noexcept;
    void setPadding(SpacingToken top, SpacingToken right, SpacingToken bottom, SpacingToken left) noexcept;
    void setMargin(SpacingToken all) noexcept;
    void setMargin(SpacingToken vertical, SpacingToken horizontal) noexcept;
    void setMargin(SpacingToken top, SpacingToken right, SpacingToken bottom, SpacingToken left) noexcept;
    void resolveSpacing(const ThemeTokens& theme) noexcept;

    [[nodiscard]] RectF bounds() const noexcept { return bounds_; }
    void setBoundsDirect(RectF r) noexcept { bounds_ = r; }

    // Visibility, hit-testing, dirty tracking
    void setVisible(bool v) noexcept { visible_ = v; markLayoutDirty(); markVisualDirty(); }
    [[nodiscard]] bool visible() const noexcept { return visible_; }

    void setClipChildren(bool c) noexcept { clip_children_ = c; }
    [[nodiscard]] bool clipChildren() const noexcept { return clip_children_; }

    void setLayerCachePolicy(LayerCachePolicy p) noexcept { cache_policy_ = p; }
    [[nodiscard]] LayerCachePolicy layerCachePolicy() const noexcept { return cache_policy_; }

    void setAccessibleLabel(std::string label) { accessible_label_ = std::move(label); }
    [[nodiscard]] const std::string& accessibleLabel() const noexcept { return accessible_label_; }
    [[nodiscard]] virtual A11yRole accessibleRole() const noexcept { return A11yRole::Group; }
    [[nodiscard]] virtual A11yNode buildA11yNode() const;

    void setTag(std::string tag) { tag_ = std::move(tag); }
    [[nodiscard]] const std::string& tag() const noexcept { return tag_; }

    void setTooltipText(std::string text) { tooltip_text_ = std::move(text); }
    [[nodiscard]] const std::string& tooltipText() const noexcept { return tooltip_text_; }
    /// Optional context-sensitive tooltip text for a pointer position in logical window coords.
    [[nodiscard]] virtual std::string tooltipForPoint(Vec2F /*pos*/) const { return tooltip_text_; }

    void markLayoutDirty() noexcept;
    void markVisualDirty() noexcept;
    [[nodiscard]] bool isLayoutDirty() const noexcept { return layout_dirty_; }
    [[nodiscard]] bool isVisualDirty() const noexcept { return visual_dirty_; }
    void clearVisualDirty() noexcept { visual_dirty_ = false; }
    [[nodiscard]] YGNodeRef yogaNode() const noexcept { return yg_node_; }

    [[nodiscard]] virtual bool isFocusable() const noexcept { return false; }
    [[nodiscard]] virtual bool acceptsTextInput() const noexcept { return false; }
    /// Returns true if this widget currently has an expanded floating popup (e.g. open DropdownList)
    /// that must win hit-testing over later sibling widgets.
    [[nodiscard]] virtual bool hasActivePopup() const noexcept { return false; }
    [[nodiscard]] virtual bool hitTestChildren() const noexcept { return true; }
    [[nodiscard]] virtual bool hitTestSelf(Vec2F point) const noexcept {
        return visible_ && bounds_.contains(point);
    }

    // Event lifecycle hooks (Capture -> Target -> Bubble)
    virtual void onPointerEvent(PointerEvent& /*ev*/) {}
    virtual void onWheelEvent(WheelEvent& /*ev*/) {}
    virtual void onKeyEvent(KeyEvent& /*ev*/) {}
    virtual void onTextInput(TextInputEvent& /*ev*/) {}
    virtual void onImeComposition(ImeCompositionEvent& /*ev*/) {}
    virtual void onFileDrop(FileDropEvent& /*ev*/) {}
    virtual void onFocusChanged(bool /*focused*/, bool /*focus_visible*/) {}

    // Rendering traversal
    virtual void renderTree(DrawList& dl, const ThemeTokens& theme, bool debug_yoga_overlay = false);
    virtual void onRender(DrawList& /*dl*/, const ThemeTokens& /*theme*/) {}
    virtual void onRenderOverlay(DrawList& /*dl*/, const ThemeTokens& /*theme*/) {}

protected:
    ApplicationContext* ctx_{nullptr};
    WidgetId id_{0};
    Widget* parent_{nullptr};
    std::vector<WidgetPtr> children_;
    YGNodeRef yg_node_{nullptr};
    LayoutStyle style_{};
    RectF bounds_{};
    bool visible_{true};
    bool clip_children_{false};
    bool layout_dirty_{true};
    bool visual_dirty_{true};
    LayerCachePolicy cache_policy_{LayerCachePolicy::None};
    std::string accessible_label_;
    std::string tag_;
    std::string tooltip_text_;

    struct SpacingTokenBindings {
        struct BoundValue {
            std::optional<SpacingToken> token;
            float resolved{0.0f};
        };
        BoundValue gap{};
        BoundValue pad_top{}, pad_right{}, pad_bottom{}, pad_left{};
        BoundValue mar_top{}, mar_right{}, mar_bottom{}, mar_left{};
    };
    static void bindSpacingField(SpacingTokenBindings::BoundValue& bv,
                                 float& dst,
                                 SpacingToken tok,
                                 const SpacingTokens& sp) noexcept;
    static void refreshSpacingField(SpacingTokenBindings::BoundValue& bv,
                                    float& dst,
                                    const SpacingTokens& sp,
                                    bool& changed) noexcept;
    SpacingTokenBindings spacing_bindings_{};
};

// ============================================================================
// P1: Control (Interactive Widget Base with Derived Single-Source ControlState)
// ============================================================================
class Control : public Widget {
public:
    using Widget::Widget;

    void setEnabled(bool e) noexcept { enabled_ = e; markVisualDirty(); }
    [[nodiscard]] bool enabled() const noexcept { return enabled_; }

    void setFocusable(bool f) noexcept { focusable_ = f; }
    [[nodiscard]] bool isFocusable() const noexcept override { return enabled_ && focusable_; }

    [[nodiscard]] virtual ControlState controlState() const noexcept;

    void onPointerEvent(PointerEvent& ev) override;
    void onFocusChanged(bool focused, bool focus_visible) override;

    Signal<bool> onHoverChanged;
    Signal<bool> onFocusSignal;

protected:
    bool enabled_{true};
    bool focusable_{true};
    bool hovered_{false};
    bool pressed_{false};
    bool focused_{false};
    bool focus_visible_{false};
};

// ============================================================================
// P2: InputControl (Editable Form/Value Base with Dirty & ValidationState)
// ============================================================================
class InputControl : public Control {
public:
    using Control::Control;

    void setReadOnly(bool ro) noexcept { read_only_ = ro; markVisualDirty(); }
    [[nodiscard]] bool readOnly() const noexcept { return read_only_; }

    void setDirty(bool d) noexcept { dirty_ = d; markVisualDirty(); }
    [[nodiscard]] bool dirty() const noexcept { return dirty_; }

    void setValidation(ValidationState st, std::string msg = {}) {
        validation_state_ = st;
        validation_message_ = std::move(msg);
        markVisualDirty();
    }
    [[nodiscard]] ValidationState validationState() const noexcept { return validation_state_; }
    [[nodiscard]] const std::string& validationMessage() const noexcept { return validation_message_; }

    [[nodiscard]] ControlState controlState() const noexcept override;

protected:
    bool read_only_{false};
    bool dirty_{false};
    ValidationState validation_state_{ValidationState::None};
    std::string validation_message_;
};

// ============================================================================
// P3: RangeControl (Numeric Range Base: Slider, Knob, Fader, Pan, Stepper)
// ============================================================================
enum class RangeScale : uint8_t { Linear = 0, Logarithmic, Decibel };

class RangeControl : public InputControl {
public:
    using InputControl::InputControl;

    void setRange(double min_v, double max_v, double step = 0.0) noexcept {
        min_value_ = min_v;
        max_value_ = (max_v > min_v) ? max_v : (min_v + 1.0);
        step_ = std::max(0.0, step);
        setValue(value_, false);
    }

    void setDefaultValue(double def) noexcept { default_value_ = std::clamp(def, min_value_, max_value_); }
    [[nodiscard]] double defaultValue() const noexcept { return default_value_; }

    void setScale(RangeScale s) noexcept { scale_ = s; }
    [[nodiscard]] RangeScale scale() const noexcept { return scale_; }

    void setValue(double v, bool emit_signal = true);
    void setNormalized(double norm, bool emit_signal = true);

    [[nodiscard]] double value() const noexcept { return value_; }
    [[nodiscard]] double minValue() const noexcept { return min_value_; }
    [[nodiscard]] double maxValue() const noexcept { return max_value_; }
    [[nodiscard]] double step() const noexcept { return step_; }
    [[nodiscard]] double normalized() const noexcept;

    void resetToDefault(bool emit_signal = true);

    [[nodiscard]] ControlState controlState() const noexcept override;
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::Slider; }
    [[nodiscard]] A11yNode buildA11yNode() const override;

    Signal<double, double> onValueChanged;   // (value, normalized)
    Signal<double> onValueCommitted;
    Signal<double> onDragStart;
    Signal<double> onDragEnd;
    Signal<double> onResetToDefault;

protected:
    double min_value_{0.0};
    double max_value_{1.0};
    double default_value_{0.0};
    double value_{0.0};
    double step_{0.0};
    RangeScale scale_{RangeScale::Linear};
    bool dragging_{false};
    bool fine_adjusting_{false};
    float fine_drag_multiplier_{0.1f};
    bool double_click_resets_{true};
};

// ============================================================================
// P4: OverlayBase (Base for Overlay, Dialog, Lightbox, Popup, Sheets, Tooltip)
// ============================================================================
class OverlayBase : public Widget {
public:
    using Widget::Widget;

    virtual void open();
    virtual void close();
    [[nodiscard]] bool isOpen() const noexcept { return open_; }

    void setCloseOnBackdrop(bool v) noexcept { close_on_backdrop_ = v; }
    [[nodiscard]] bool closeOnBackdrop() const noexcept { return close_on_backdrop_; }

    void setCloseOnEscape(bool v) noexcept { close_on_escape_ = v; }
    [[nodiscard]] bool closeOnEscape() const noexcept { return close_on_escape_; }

    void setZLayer(int32_t z) noexcept { z_layer_ = z; }
    [[nodiscard]] int32_t zLayer() const noexcept { return z_layer_; }

    void setAnchor(WeakRef<Widget> anchor) { anchor_ = std::move(anchor); }
    [[nodiscard]] WeakRef<Widget> anchor() const noexcept { return anchor_; }

    void onKeyEvent(KeyEvent& ev) override;
    [[nodiscard]] bool hitTestChildren() const noexcept override { return open_; }
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::Dialog; }

    Signal<bool> onOpenChanged;
    Signal<bool&> onBeforeClose;

protected:
    bool open_{false};
    bool close_on_backdrop_{true};
    bool close_on_escape_{true};
    int32_t z_layer_{400};
    WeakRef<Widget> anchor_;
};

// ============================================================================
// P5: MenuBase (Base for ExpandableMenu, DropdownMenu, ContextMenu, Submenu)
// ============================================================================
struct MenuItem {
    std::string id;
    std::string label;
    std::string shortcut_text;
    std::string icon_svg;
    bool enabled{true};
    bool checked{false};
    bool is_separator{false};
    std::vector<MenuItem> submenu;
    std::function<void()> action;
};

class MenuBase : public OverlayBase {
public:
    using OverlayBase::OverlayBase;

    void setItems(std::vector<MenuItem> items) { items_ = std::move(items); markVisualDirty(); }
    [[nodiscard]] const std::vector<MenuItem>& items() const noexcept { return items_; }

    void triggerItem(size_t index);
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::Menu; }

    Signal<std::string_view> onItemTriggered;

protected:
    std::vector<MenuItem> items_;
    int32_t hovered_index_{-1};
};

// ============================================================================
// P6: InteractivePlotCanvas (Base for CurveEditor, ADSR, EQ, Waveform, KeyZone, NodeGraph)
// ============================================================================
class InteractivePlotCanvas : public Control {
public:
    using Control::Control;

    void setViewRange(Vec2D min_xy, Vec2D max_xy) noexcept {
        view_min_ = min_xy;
        view_max_ = max_xy;
        markVisualDirty();
    }

    [[nodiscard]] Vec2F dataToScreen(Vec2D data) const noexcept;
    [[nodiscard]] Vec2D screenToData(Vec2F screen) const noexcept;

    void setPan(Vec2F pan) noexcept { pan_ = pan; markVisualDirty(); }
    [[nodiscard]] Vec2F pan() const noexcept { return pan_; }
    void setZoom(float zoom, float min_z = 0.1f, float max_z = 32.0f) noexcept;
    [[nodiscard]] float zoom() const noexcept { return zoom_; }
    [[nodiscard]] Vec2F worldToScreen(Vec2F w) const noexcept;
    [[nodiscard]] Vec2F screenToWorld(Vec2F s) const noexcept;
    void zoomAtScreenPoint(Vec2F screen_pos, float factor, float min_z, float max_z) noexcept;

    void setShowGrid(bool show) noexcept { show_grid_ = show; markVisualDirty(); }
    void setGridDivisions(int divs) noexcept { grid_divisions_ = std::max(1, divs); markVisualDirty(); }

    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::Canvas; }

    void onRender(DrawList& dl, const ThemeTokens& theme) override;

protected:
    void drawWorldGrid(DrawList& dl, Color line_col, float world_step) const;
    [[nodiscard]] static int32_t hitHandlePoint(const Vec2F* pts, size_t count, Vec2F pos, float radius_sq) noexcept;
    static void drawHandlePoint(DrawList& dl, Vec2F center, Color fill, bool highlighted,
                                float base_r = 5.0f, float hi_r = 6.2f, float halo_r = 11.0f,
                                float stroke_w = 1.5f);

    Vec2D view_min_{0.0, 0.0};
    Vec2D view_max_{1.0, 1.0};
    Vec2F pan_{0.0f, 0.0f};
    float zoom_{1.0f};
    bool show_grid_{true};
    int grid_divisions_{4};
};

// ============================================================================
// P7: ScrollView (Non-Virtualized Container with Momentum Scrolling)
// ============================================================================
class ScrollView : public Widget {
public:
    explicit ScrollView(ApplicationContext* ctx = nullptr);

    void setContentSize(Vec2F sz) noexcept { content_size_ = sz; auto_content_size_ = false; clampScroll(); }
    void setAutoContentSize(bool auto_sz) noexcept { auto_content_size_ = auto_sz; markLayoutDirty(); }
    [[nodiscard]] Vec2F contentSize() const noexcept { return content_size_; }

    void setScrollXEnabled(bool en) noexcept { scroll_x_enabled_ = en; clampScroll(); markLayoutDirty(); }
    void setScrollYEnabled(bool en) noexcept { scroll_y_enabled_ = en; clampScroll(); markLayoutDirty(); }
    [[nodiscard]] bool scrollXEnabled() const noexcept { return scroll_x_enabled_; }
    [[nodiscard]] bool scrollYEnabled() const noexcept { return scroll_y_enabled_; }

    void setScrollOffset(Vec2F offset) noexcept;
    [[nodiscard]] Vec2F scrollOffset() const noexcept { return scroll_offset_; }

    void applyStyleToYoga() override;
    void syncBoundsFromYoga(Vec2F parent_origin = {0.0f, 0.0f}) override;
    void onPointerEvent(PointerEvent& ev) override;
    void onWheelEvent(WheelEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    void onRenderOverlay(DrawList& dl, const ThemeTokens& theme) override;

    Signal<Vec2F> onScrollChanged;

protected:
    void clampScroll() noexcept;
    [[nodiscard]] RectF verticalScrollbarThumbRect() const noexcept;
    [[nodiscard]] RectF horizontalScrollbarThumbRect() const noexcept;

    Vec2F content_size_{};
    Vec2F scroll_offset_{};
    bool scroll_x_enabled_{false};
    bool scroll_y_enabled_{true};
    bool auto_content_size_{true};
    bool dragging_vbar_{false};
    bool dragging_hbar_{false};
    float drag_vbar_start_y_{0.0f};
    float drag_hbar_start_x_{0.0f};
    float drag_vbar_start_scroll_{0.0f};
    float drag_hbar_start_scroll_{0.0f};
};

// ============================================================================
// P8: VirtualScrollView (1D/2D O(log N) Variable-Height Virtualization for 100k+ Rows!)
// ============================================================================
struct VisibleRange {
    size_t first_index{0};
    size_t last_index{0}; // exclusive
    float first_item_y{0.0f};
};

class VirtualScrollView : public ScrollView {
public:
    using ScrollView::ScrollView;

    /// Fast uniform-height mode (O(1) visible range calculation for 100,000+ rows).
    void setUniformItemCount(size_t count, float item_height, size_t columns = 1);

    /// Variable-height mode (O(log N) prefix-sum binary search!).
    void setVariableItemHeights(std::vector<float> heights);

    [[nodiscard]] VisibleRange visibleRange(size_t overscan = 2) const noexcept;
    [[nodiscard]] float itemOffsetY(size_t index) const noexcept;
    [[nodiscard]] float itemHeight(size_t index) const noexcept;
    [[nodiscard]] size_t itemCount() const noexcept { return item_count_; }
    [[nodiscard]] size_t columnCount() const noexcept { return columns_; }

protected:
    size_t item_count_{0};
    size_t columns_{1};
    float uniform_height_{28.0f};
    bool variable_heights_{false};
    std::vector<float> prefix_heights_; // size == item_count_ + 1 when variable_heights_ == true
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
