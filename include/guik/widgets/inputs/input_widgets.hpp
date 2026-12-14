#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "guik/core/primitives/widget.hpp"
#include "guik/widgets/layout/selectable_list_base.hpp"
#include "guik/core/text/text_document.hpp"
#include "guik/realtime_sync/param_sync_store.hpp"

namespace gauderio::ui {

enum class ButtonVariant : uint8_t { Primary = 0, Secondary, Outline, Ghost, Danger };
enum class SelectionIndicatorStyle : uint8_t { FillAndBottomLine = 0, BottomAccentLine };

// 52. Button
class Button : public Control {
public:
    explicit Button(std::string label = {}, ButtonVariant variant = ButtonVariant::Secondary,
                    ApplicationContext* ctx = nullptr);
    void setLabel(std::string l) { label_ = std::move(l); accessible_label_ = label_; markLayoutDirty(); markVisualDirty(); }
    [[nodiscard]] const std::string& label() const noexcept { return label_; }
    void setLeadingIcon(std::string icon) { leading_icon_ = std::move(icon); markLayoutDirty(); markVisualDirty(); }
    void setIconOnly(std::string icon, std::string tooltip = {});
    void setVariant(ButtonVariant v) noexcept { variant_ = v; markVisualDirty(); }
    void setLoading(bool l) noexcept { loading_ = l; markVisualDirty(); }
    void applyStyleToYoga() override;
    void onPointerEvent(PointerEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::Button; }
    Signal<> onClick;

protected:
    void resolveButtonColors(const ThemeTokens& theme, Color& bg, Color& fg,
                             Color& border, float& border_w) const noexcept;
    void drawButtonFrame(DrawList& dl, const ThemeTokens& theme, RectF rect,
                         CornerRadii radii) const;

    std::string label_;
    std::string leading_icon_;
    ButtonVariant variant_{ButtonVariant::Secondary};
    bool loading_{false};
    float hover_progress_{0.0f};
    uint64_t hover_anim_id_{0};
};

// 53. SplitButton
class SplitButton : public Button {
public:
    using Button::Button;
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<bool> onOpenChanged;

private:
    int hovered_part_{-1}; // 0=main, 1=dropdown chevron
};

// 54. SegmentedButton (Default: FillAndBottomLine — subtle surface_selected + 2dp bottom accent line, ZERO checkmark!)
class SegmentedButton : public InputControl {
public:
    static constexpr size_t kNoSelection = static_cast<size_t>(-1);
    explicit SegmentedButton(ApplicationContext* ctx = nullptr);
    void setSegments(std::vector<std::string> labels);
    void setSelectedIndex(size_t idx, bool emit_signal = true);
    void clearSelection(bool emit_signal = false);
    [[nodiscard]] size_t selectedIndex() const noexcept { return selected_; }
    void setSelectionIndicator(SelectionIndicatorStyle st) noexcept { indicator_ = st; markVisualDirty(); }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<size_t> onSelectionChanged;

private:
    std::vector<std::string> segments_;
    size_t selected_{0};
    int32_t hovered_idx_{-1};
    float indicator_idx_{0.0f};
    uint64_t indicator_anim_id_{0};
    SelectionIndicatorStyle indicator_{SelectionIndicatorStyle::FillAndBottomLine};
};

// 55. FloatingButton (FAB)
class FloatingButton : public Button {
public:
    explicit FloatingButton(std::string label = "+", ApplicationContext* ctx = nullptr);
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
};

// 56. StateSwitchControl (Concrete Base — implemented before Toggle & ChannelStateControls!)
class StateSwitchControl : public InputControl {
public:
    explicit StateSwitchControl(std::string label = {}, ApplicationContext* ctx = nullptr);
    void setChecked(bool v, bool emit_signal = true);
    [[nodiscard]] bool checked() const noexcept { return checked_; }
    [[nodiscard]] float checkProgress() const noexcept { return check_progress_; }
    void setLabel(std::string l) { label_ = std::move(l); markVisualDirty(); }
    void onPointerEvent(PointerEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    [[nodiscard]] ControlState controlState() const noexcept override;
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::ToggleButton; }
    Signal<bool> onValueChanged;
    Signal<bool> onValueCommitted;

protected:
    void resolveButtonColors(const ThemeTokens& theme, Color& bg, Color& fg,
                             Color& border, float& border_w) const noexcept;
    void drawButtonFrame(DrawList& dl, const ThemeTokens& theme, RectF rect,
                         CornerRadii radii) const;

    std::string label_;
    bool checked_{false};
    float check_progress_{0.0f};
    uint64_t check_anim_id_{0};
};

// 57. Toggle (Inherits StateSwitchControl!)
class Toggle : public StateSwitchControl {
public:
    using StateSwitchControl::StateSwitchControl;
    void setShowInlineLabels(bool show) noexcept { show_inline_ = show; markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    bool show_inline_{false};
};

// 58. Checkbox (Tristate)
enum class CheckState : uint8_t { Unchecked = 0, Checked, Indeterminate };

class Checkbox : public InputControl {
public:
    explicit Checkbox(std::string label = {}, ApplicationContext* ctx = nullptr);
    void setLabel(std::string l) { label_ = std::move(l); accessible_label_ = label_; markVisualDirty(); }
    [[nodiscard]] const std::string& label() const noexcept { return label_; }
    void setCheckState(CheckState s, bool emit_signal = true);
    [[nodiscard]] CheckState checkState() const noexcept { return state_; }
    [[nodiscard]] float checkProgress() const noexcept { return check_progress_; }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    [[nodiscard]] ControlState controlState() const noexcept override;
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::CheckBox; }
    Signal<CheckState> onValueChanged;

private:
    std::string label_;
    CheckState state_{CheckState::Unchecked};
    float check_progress_{0.0f};
    uint64_t check_anim_id_{0};
};

// 59. RadioButton
class RadioButton : public InputControl {
public:
    explicit RadioButton(std::string label = {}, ApplicationContext* ctx = nullptr);
    void setLabel(std::string l) { label_ = std::move(l); accessible_label_ = label_; markVisualDirty(); }
    [[nodiscard]] const std::string& label() const noexcept { return label_; }
    void setSelected(bool s, bool emit_signal = true);
    [[nodiscard]] bool selected() const noexcept { return selected_; }
    [[nodiscard]] float selectProgress() const noexcept { return select_progress_; }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::RadioButton; }
    Signal<bool> onValueChanged;

private:
    std::string label_;
    bool selected_{false};
    float select_progress_{0.0f};
    uint64_t select_anim_id_{0};
};

// 60. Textbox (Backed by UTF-8 TextDocument: Graphemes, BiDi, Undo, IME, Clipboard, Clearable)
class Textbox : public InputControl {
public:
    explicit Textbox(std::string placeholder = {}, ApplicationContext* ctx = nullptr);
    void setText(std::string text, bool emit_signal = false);
    [[nodiscard]] const std::string& text() const noexcept { return doc_.text(); }
    void setPlaceholder(std::string ph) { placeholder_ = std::move(ph); markVisualDirty(); }
    void setMonospace(bool m) noexcept { monospace_ = m; markVisualDirty(); }
    void setLeadingIcon(std::string icon) { leading_icon_ = std::move(icon); markVisualDirty(); }
    void setClearable(bool c) noexcept { clearable_ = c; markVisualDirty(); }
    [[nodiscard]] TextDocument& document() noexcept { return doc_; }
    [[nodiscard]] bool acceptsTextInput() const noexcept override { return enabled_ && !read_only_; }
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::TextInput; }

    void onPointerEvent(PointerEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;
    void onTextInput(TextInputEvent& ev) override;
    void onImeComposition(ImeCompositionEvent& ev) override;
    void onFocusChanged(bool focused, bool focus_visible) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<std::string_view> onValueChanged;
    Signal<std::string_view> onValueCommitted;
    Signal<std::string_view> onSubmit;
    Signal<> onClear;

protected:
    TextDocument doc_{false};
    std::string placeholder_;
    std::string leading_icon_;
    bool monospace_{false};
    bool clearable_{false};
    bool clear_hovered_{false};
};

// 61. Picker (Concrete Base — implemented before DropdownList, ComboBox, ColorPicker, DatePicker!)
class Picker : public InputControl {
public:
    using InputControl::InputControl;
    void setOpen(bool open);
    [[nodiscard]] bool isOpen() const noexcept { return open_; }
    Signal<bool> onOpenChanged;

protected:
    bool open_{false};
};

// 62. DropdownList (Default: FillAndBottomLine — subtle surface_selected + 2dp bottom accent line, ZERO checkmark!)
class DropdownList : public Picker {
public:
    explicit DropdownList(ApplicationContext* ctx = nullptr);
    void setOptions(std::vector<std::string> opts);
    void setSelectedIndex(size_t idx, bool emit_signal = true);
    [[nodiscard]] size_t selectedIndex() const noexcept { return selected_; }
    [[nodiscard]] std::string selectedText() const;
    void setSelectionIndicator(SelectionIndicatorStyle st) noexcept { indicator_ = st; markVisualDirty(); }
    void setOpen(bool open, bool animate = false);
    [[nodiscard]] float openProgress() const noexcept { return open_progress_; }
    [[nodiscard]] bool hasActivePopup() const noexcept override { return open_ && open_progress_ > 0.05f; }
    [[nodiscard]] bool hitTestSelf(Vec2F point) const noexcept override;
    void onFocusChanged(bool focused, bool focus_visible) override;
    void onPointerEvent(PointerEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::ComboBox; }
    Signal<size_t, std::string_view> onSelectionChanged;

private:
    [[nodiscard]] RectF popupMenuRect() const noexcept;

    std::vector<std::string> options_;
    size_t selected_{0};
    int32_t hovered_item_{-1};
    bool trigger_hovered_{false};
    float open_progress_{0.0f};
    uint64_t open_anim_id_{0};
    SelectionIndicatorStyle indicator_{SelectionIndicatorStyle::FillAndBottomLine};
};

// 63. ComboBox
class ComboBox : public DropdownList {
public:
    using DropdownList::DropdownList;
    void setCustomText(std::string t) { custom_text_ = std::move(t); markVisualDirty(); }
    [[nodiscard]] bool acceptsTextInput() const noexcept override { return enabled_ && !read_only_; }

private:
    std::string custom_text_;
};

// 64. Listbox
class Listbox : public SelectableListBase {
public:
    explicit Listbox(ApplicationContext* ctx = nullptr);
    void setItems(std::vector<std::string> items);
    void setItemTooltips(std::vector<std::string> tooltips) { item_tooltips_ = std::move(tooltips); }
    void setEmptyMessage(std::string msg) { empty_message_ = std::move(msg); markVisualDirty(); }
    void setSelectedIndex(size_t idx, bool emit_signal = true);
    [[nodiscard]] size_t selectedIndex() const noexcept;
    [[nodiscard]] std::string tooltipForPoint(Vec2F pos) const override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::ListBox; }
    Signal<size_t> onSelectionChanged;

protected:
    void onPrimaryRowChanged(RowId id, int64_t idx) override;

private:
    std::vector<std::string> items_;
    std::vector<std::string> item_tooltips_;
    std::string empty_message_;
};

// 65. InputStepper
class InputStepper : public RangeControl {
public:
    explicit InputStepper(ApplicationContext* ctx = nullptr);
    void setLabel(std::string label) { label_ = std::move(label); accessible_label_ = label_; markVisualDirty(); }
    void setSuffix(std::string suffix) { suffix_ = std::move(suffix); markVisualDirty(); }
    void setDisplayScale(double scale) noexcept { display_scale_ = (scale > 0.0) ? scale : 1.0; markVisualDirty(); }
    void setDecimals(int decimals) noexcept { decimals_ = std::clamp(decimals, 0, 4); markVisualDirty(); }
    void onPointerEvent(PointerEvent& ev) override;
    void onWheelEvent(WheelEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::SpinButton; }

private:
    std::string label_;
    std::string suffix_;
    double display_scale_{1.0};
    int decimals_{0};
    int hovered_btn_{-1}; // 0=minus, 1=plus
    float drag_start_y_{0.0f};
    double drag_start_val_{0.0};
};

// 66. Slider
class Slider : public RangeControl {
public:
    explicit Slider(ApplicationContext* ctx = nullptr);
    void setLabel(std::string l) { label_ = std::move(l); markVisualDirty(); }
    void setValueSuffix(std::string s) { suffix_ = std::move(s); markVisualDirty(); }
    void setDecimals(int d) noexcept { decimals_ = std::clamp(d, -1, 4); markVisualDirty(); }
    void setShowValue(bool s) noexcept { show_value_ = s; markVisualDirty(); }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    [[nodiscard]] RectF trackRect() const noexcept;
    std::string label_;
    std::string suffix_;
    int decimals_{-1};
    bool show_value_{true};
};

// 67. Knob (Unified Flat Architectural Default: FlatArc / FlatTicks / ArcWithValue + optional Neumorphic!)
enum class KnobStyle : uint8_t { FlatArc = 0, FlatTicks, ArcWithValue, Neumorphic };

class Knob : public RangeControl {
public:
    explicit Knob(std::string label = {}, KnobStyle style = KnobStyle::FlatArc,
                  ApplicationContext* ctx = nullptr);
    void setLabel(std::string l) { label_ = std::move(l); markVisualDirty(); }
    void setUnit(std::string u) { unit_ = std::move(u); markVisualDirty(); }
    void setStyle(KnobStyle s) noexcept { knob_style_ = s; markVisualDirty(); }
    void setBipolar(bool b) noexcept { bipolar_ = b; markVisualDirty(); }
    void setShowValue(bool s) noexcept { show_value_ = s; markVisualDirty(); }
    void setDecimals(int d) noexcept { decimals_ = std::clamp(d, -1, 4); markVisualDirty(); }
    void setModulationOffset(float mod) noexcept { modulation_offset_ = std::clamp(mod, -1.0f, 1.0f); markVisualDirty(); }
    void setModulationCount(int count) noexcept { modulation_count_ = std::max(0, count); markVisualDirty(); }
    [[nodiscard]] int modulationCount() const noexcept { return modulation_count_; }
    void bindParam(ParamSyncStore* store, ParamId id);
    void syncFromParamStore();

    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<Vec2F> onContextMenuRequested;

private:
    std::string label_;
    std::string unit_;
    KnobStyle knob_style_{KnobStyle::FlatArc};
    bool bipolar_{false};
    bool show_value_{true};
    int decimals_{-1};
    float modulation_offset_{0.0f};
    int modulation_count_{0};
    float drag_start_y_{0.0f};
    double drag_start_norm_{0.0};
    std::optional<ParamSyncBinding> binding_;
};

// 68. CurveEditor (Renamed from Matrix2DControl — Base for ADSR & Photo RGB/Tone Curves!)
struct CurvePoint {
    double x{0.0};
    double y{0.0};
    float tension{0.0f};
};

class CurveEditor : public InteractivePlotCanvas {
public:
    explicit CurveEditor(ApplicationContext* ctx = nullptr);
    void setPoints(std::vector<CurvePoint> pts) { points_ = std::move(pts); markVisualDirty(); }
    [[nodiscard]] const std::vector<CurvePoint>& points() const noexcept { return points_; }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<const std::vector<CurvePoint>&> onValueChanged;

protected:
    std::vector<CurvePoint> points_{{0.0, 0.0, 0.0f}, {0.35, 0.42, 0.0f}, {0.72, 0.78, 0.0f}, {1.0, 1.0, 0.0f}};
    int32_t dragging_pt_{-1};
    int32_t hovered_pt_{-1};
};

// 69. ColorPicker (GPU SV Plane + Hue Bar + Alpha + Swatches + HEX)
class ColorPicker : public Picker {
public:
    explicit ColorPicker(ApplicationContext* ctx = nullptr);
    void setColor(Color c, bool emit_signal = true);
    [[nodiscard]] Color color() const noexcept { return color_; }
    void setSwatches(std::vector<Color> sw) { swatches_ = std::move(sw); markVisualDirty(); }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<Color> onValueChanged;

private:
    Color color_{};
    bool has_explicit_color_{false};
    float hue_deg_{22.0f};
    float sat_{0.88f};
    float val_{0.95f};
    int dragging_zone_{0}; // 0=none, 1=sv, 2=hue
    int32_t hovered_swatch_{-1};
    std::vector<Color> swatches_{};
};

// 70. DatePicker (Locale + EXIF YYYY:MM:DD HH:MM:SS validation!)
class DatePicker : public Picker {
public:
    explicit DatePicker(bool exif_mode = true, ApplicationContext* ctx = nullptr);
    void setDateString(std::string s);
    [[nodiscard]] const std::string& dateString() const noexcept { return date_str_; }
    [[nodiscard]] static bool validateExifDate(std::string_view s) noexcept;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<std::string_view> onValueCommitted;

private:
    bool exif_mode_{true};
    std::string date_str_{"2026:11:20 20:30:00"};
};

// 71-73: CalendarPicker (Interactive Centered 7x6 Monthly Grid with Single & Range modes), WheelPicker, WheelDatePicker
enum class CalendarSelectionMode : uint8_t { Single = 0, Range = 1 };
enum class CalendarRangeEndpoint : uint8_t { Start = 0, End = 1 };

struct CalendarDate {
    int year{0};
    int month{0};
    int day{0};

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return year > 0 && month >= 1 && month <= 12 && day >= 1 && day <= 31;
    }
    [[nodiscard]] constexpr int toYmdInt() const noexcept {
        return year * 10000 + month * 100 + day;
    }
    constexpr bool operator==(const CalendarDate& o) const noexcept = default;
    constexpr bool operator<(const CalendarDate& o) const noexcept {
        return toYmdInt() < o.toYmdInt();
    }
    constexpr bool operator<=(const CalendarDate& o) const noexcept {
        return toYmdInt() <= o.toYmdInt();
    }
};

class CalendarPicker : public Picker {
public:
    explicit CalendarPicker(ApplicationContext* ctx = nullptr);
    void setSelectionMode(CalendarSelectionMode mode) noexcept;
    [[nodiscard]] CalendarSelectionMode selectionMode() const noexcept { return selection_mode_; }
    void setActiveRangeEndpoint(CalendarRangeEndpoint endpoint, bool emit_signal = false) noexcept;
    [[nodiscard]] CalendarRangeEndpoint activeRangeEndpoint() const noexcept { return active_endpoint_; }

    void setYearMonthDay(int y, int m, int d, bool emit_signal = false);
    void setDateRange(std::optional<CalendarDate> start, std::optional<CalendarDate> end, bool emit_signal = false);
    void clearDateRange(bool emit_signal = true);
    void setViewMonth(int y, int m);
    void prevMonth();
    void nextMonth();
    void selectToday(bool emit_signal = true);

    [[nodiscard]] int year() const noexcept { return sel_year_; }
    [[nodiscard]] int month() const noexcept { return sel_month_; }
    [[nodiscard]] int day() const noexcept { return sel_day_; }
    [[nodiscard]] int viewYear() const noexcept { return view_year_; }
    [[nodiscard]] int viewMonth() const noexcept { return view_month_; }
    [[nodiscard]] std::optional<CalendarDate> rangeStart() const noexcept { return range_start_; }
    [[nodiscard]] std::optional<CalendarDate> rangeEnd() const noexcept { return range_end_; }
    [[nodiscard]] bool isAwaitingRangeEnd() const noexcept { return awaiting_range_end_; }

    [[nodiscard]] static int daysInMonth(int year, int month) noexcept;
    [[nodiscard]] static int weekdayOf(int year, int month, int day) noexcept; // 0=Sun..6=Sat

    void applyStyleToYoga() override;
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<int, int, int> onDateSelected; // (year, month, day)
    Signal<std::optional<CalendarDate>, std::optional<CalendarDate>> onDateRangeSelected;
    Signal<CalendarRangeEndpoint> onActiveEndpointChanged;
    Signal<int, int> onMonthNavigated;    // (year, month)

private:
    struct CellDate { int y{0}; int m{0}; int d{0}; bool in_month{false}; };
    struct CalendarLayout {
        RectF prev_r;
        RectF next_r;
        RectF title_r;
        RectF today_r;
        float grid_x{0.0f};
        float grid_y{0.0f};
        float weekday_y{0.0f};
        float cell_w{0.0f};
        float cell_h{0.0f};
        float grid_w{0.0f};
    };
    [[nodiscard]] std::vector<CellDate> buildCells() const;
    [[nodiscard]] CalendarLayout computeLayout() const noexcept;
    void handleDatePicked(const CalendarDate& cd, bool emit_signal);

    CalendarSelectionMode selection_mode_{CalendarSelectionMode::Single};
    CalendarRangeEndpoint active_endpoint_{CalendarRangeEndpoint::Start};
    int sel_year_{2026};
    int sel_month_{11};
    int sel_day_{20};
    std::optional<CalendarDate> range_start_;
    std::optional<CalendarDate> range_end_;
    bool awaiting_range_end_{false};
    bool dragging_range_{false};
    bool drag_moved_cell_{false};
    CalendarDate drag_anchor_{};
    int view_year_{2026};
    int view_month_{11};
    int hovered_cell_{-1};
    int hovered_nav_{-1}; // 0=prev, 1=next, 2=today
};

class WheelPicker : public Picker {
public:
    using Picker::Picker;
    void setItems(std::vector<std::string> items) { items_ = std::move(items); markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::vector<std::string> items_;
    size_t selected_{0};
};

class WheelDatePicker : public WheelPicker { public: using WheelPicker::WheelPicker; };

// 74. TagInput (Chips for IPTC/EXIF Keywords & Sampler Tags!)
class TagInput : public InputControl {
public:
    explicit TagInput(ApplicationContext* ctx = nullptr);
    void setTags(std::vector<std::string> tags) { tags_ = std::move(tags); markVisualDirty(); }
    void addTag(std::string tag);
    void removeTag(size_t idx);
    [[nodiscard]] const std::vector<std::string>& tags() const noexcept { return tags_; }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<const std::vector<std::string>&> onTagsChanged;

private:
    std::vector<std::string> tags_;
    std::string placeholder_{"Adicionar tag..."};
};

// 75. PathPicker
class PathPicker : public InputControl {
public:
    explicit PathPicker(std::string path = {}, ApplicationContext* ctx = nullptr);
    void setPath(std::string p, bool emit_signal = true);
    [[nodiscard]] const std::string& path() const noexcept { return path_; }
    void setPlaceholder(std::string ph) { placeholder_ = std::move(ph); markVisualDirty(); }
    void setButtonLabel(std::string lbl) { button_label_ = std::move(lbl); markVisualDirty(); }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<std::string_view> onPathChanged;
    Signal<> onBrowseRequested;

private:
    std::string path_;
    std::string placeholder_;
    std::string button_label_{"Procurar"};
    bool browse_hovered_{false};
};

// 76. RenamePatternEditor (Batch EXIF / Sample Token Renamer)
class RenamePatternEditor : public InputControl {
public:
    explicit RenamePatternEditor(std::string pattern = "{YYYY}{MM}{DD}_{Seq:04}",
                                 ApplicationContext* ctx = nullptr);
    void setPattern(std::string p) { pattern_ = std::move(p); markVisualDirty(); }
    [[nodiscard]] std::string previewExample() const;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::string pattern_;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
