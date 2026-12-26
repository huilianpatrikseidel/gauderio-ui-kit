#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "guik/core/primitives/widget.hpp"
#include "guik/widgets/inputs/input_widgets.hpp"
#include "guik/widgets/layout/selectable_list_base.hpp"
#include "guik/core/task_pool.hpp"

namespace gauderio::ui {

class OffscreenSdfRenderer;
class Icon;

// 1. Container (Corner radius comes strictly from internal GUIK ShapeRadius tokens)
enum class ContainerVariant : uint8_t { Transparent = 0, Surface, Elevated, Subtle };
enum class ShapeRadius : uint8_t { Default = 0, None, Xs, Sm, Md, Lg, Card, Pill };

class Container : public Widget {
public:
    using Widget::Widget;
    void setVariant(ContainerVariant v) noexcept { variant_ = v; markVisualDirty(); }
    [[nodiscard]] ContainerVariant variant() const noexcept { return variant_; }
    void setBackground(std::optional<Color> bg) { bg_ = bg; markVisualDirty(); }
    void setBorder(std::optional<Color> bdr, float width = 1.0f) { border_ = bdr; border_w_ = width; markVisualDirty(); }
    void setShapeRadius(ShapeRadius r) noexcept { shape_radius_ = r; markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

protected:
    ContainerVariant variant_{ContainerVariant::Transparent};
    std::optional<Color> bg_;
    std::optional<Color> border_;
    float border_w_{1.0f};
    ShapeRadius shape_radius_{ShapeRadius::Default};
};

// 2. Label / RichText
enum class TextRole : uint8_t {
    Body = 0,
    Title,
    SectionTitle,
    FieldLabel,
    Caption,
    MonoValue
};

struct RichSpan {
    std::string text;
    std::optional<Color> color;
    int weight{400};
    FontFamilyKind family{FontFamilyKind::UiSans};
};

class Label : public Widget {
public:
    explicit Label(std::string text = {}, ApplicationContext* ctx = nullptr);
    void setText(std::string t) { text_ = std::move(t); spans_.clear(); markLayoutDirty(); markVisualDirty(); }
    [[nodiscard]] const std::string& text() const noexcept { return text_; }
    void setSpans(std::vector<RichSpan> spans) { spans_ = std::move(spans); markLayoutDirty(); markVisualDirty(); }
    void setRole(TextRole role) noexcept { role_ = role; markLayoutDirty(); markVisualDirty(); }
    [[nodiscard]] std::optional<TextRole> role() const noexcept { return role_; }
    void setColor(std::optional<Color> c) { color_ = c; markVisualDirty(); }
    void setMuted(bool m) noexcept { muted_ = m; markVisualDirty(); }
    [[nodiscard]] bool muted() const noexcept { return muted_; }
    void setFontSize(float sz) { font_size_ = sz; custom_font_size_ = true; markLayoutDirty(); markVisualDirty(); }
    void setFontWeight(int w) { font_weight_ = w; custom_font_weight_ = true; markLayoutDirty(); markVisualDirty(); }
    void setFontFamily(FontFamilyKind f) { family_ = f; custom_family_ = true; markLayoutDirty(); markVisualDirty(); }
    void setAlign(TextAlignH h, TextAlignV v = TextAlignV::Middle) { align_h_ = h; align_v_ = v; markVisualDirty(); }
    void setWordWrap(bool wrap);
    [[nodiscard]] bool wordWrap() const noexcept { return word_wrap_; }
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::Label; }
    void applyStyleToYoga() override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    void resolveTypography(float& eff_size, int& eff_weight, FontFamilyKind& eff_fam,
                           Color* role_col, const ThemeTokens* theme) const noexcept;
    static YGSize yogaMeasure(YGNodeConstRef node, float width, YGMeasureMode widthMode,
                              float height, YGMeasureMode heightMode);

    std::string text_;
    std::vector<RichSpan> spans_;
    std::optional<TextRole> role_;
    std::optional<Color> color_;
    float font_size_{13.0f};
    int font_weight_{400};
    FontFamilyKind family_{FontFamilyKind::UiSans};
    bool custom_font_size_{false};
    bool custom_font_weight_{false};
    bool custom_family_{false};
    TextAlignH align_h_{TextAlignH::Left};
    TextAlignV align_v_{TextAlignV::Middle};
    bool word_wrap_{false};
    bool muted_{false};
};

// 2b. FormField (Semantic label + control pair driven by ThemeTokens::spacing — zero hardcoded layout!)
enum class FormFieldLayout : uint8_t { Row = 0, Column };

class FormField : public Widget {
public:
    explicit FormField(std::string label = {}, FormFieldLayout layout = FormFieldLayout::Row,
                       ApplicationContext* ctx = nullptr);
    void setLabel(std::string label);
    void setLabelWidth(float w_dp);
    [[nodiscard]] Label* labelWidget() const noexcept { return label_; }
    [[nodiscard]] Widget* controlHost() const noexcept { return control_host_; }

    template <typename T, typename... Args>
    T* setControl(Args&&... args) {
        if (control_host_) control_host_->clearChildren();
        auto* ctrl = control_host_->emplaceChild<T>(std::forward<Args>(args)...);
        ctrl->style().flex_grow = 1.0f;
        return ctrl;
    }

private:
    FormFieldLayout layout_{FormFieldLayout::Row};
    Label* label_{nullptr};
    Widget* control_host_{nullptr};
};

// 3. Divider
class Divider : public Widget {
public:
    explicit Divider(bool vertical = false, ApplicationContext* ctx = nullptr);
    void setLabel(std::string label) { label_ = std::move(label); markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    bool vertical_{false};
    std::string label_;
};

// 4. Image
class Image : public Widget {
public:
    using Widget::Widget;
    void setTexture(TextureHandle tex) { texture_ = tex; markVisualDirty(); }
    void setShapeRadius(ShapeRadius r) noexcept { shape_radius_ = r; markVisualDirty(); }
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::Image; }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    TextureHandle texture_{0};
    ShapeRadius shape_radius_{ShapeRadius::None};
};

// 5. Card (Respects global theme.effect.card_border_style: Neutral | AccentSubtle | AccentSolid!)
class Card : public Container {
public:
    explicit Card(std::string title = {}, ApplicationContext* ctx = nullptr);
    void setTitle(std::string title) { title_ = std::move(title); markLayoutDirty(); markVisualDirty(); }
    void setBorderStyleOverride(std::optional<CardBorderStyle> st) { border_override_ = st; markVisualDirty(); }
    void applyStyleToYoga() override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::string title_;
    std::optional<CardBorderStyle> border_override_;
};

// 5b. EmptyState (Canonical Centered Welcome / Drop-Zone Surface Card across Gauderio Suite Apps!)
struct EmptyStateAction {
    std::string id;
    std::string label;
    ButtonVariant variant{ButtonVariant::Outline};
    std::string leading_icon{};
    float min_width{0.0f};
    std::function<void()> on_click{};
};

struct EmptyStateRecentItem {
    std::string id;
    std::string label;
    std::string tooltip{};
    std::string leading_icon{"folder"};
    std::function<void()> on_click{};
};

class EmptyState : public Container {
public:
    explicit EmptyState(ApplicationContext* ctx = nullptr);

    void setIcon(std::string icon_name, float size_dp = 42.0f);
    void setTitle(std::string title);
    [[nodiscard]] const std::string& title() const noexcept;
    void setDescription(std::string description);
    [[nodiscard]] const std::string& description() const noexcept;
    void setCardWidth(float width_dp);
    [[nodiscard]] float cardWidth() const noexcept { return card_width_; }

    void setActions(std::vector<EmptyStateAction> actions);
    [[nodiscard]] size_t actionCount() const noexcept { return action_buttons_.size(); }
    [[nodiscard]] Button* actionButton(size_t index) const noexcept;

    void setRecentSection(std::string heading,
                          std::vector<EmptyStateRecentItem> items,
                          std::string empty_placeholder = {});
    void clearRecentSection();

    [[nodiscard]] Container* card() const noexcept { return card_; }

    Signal<std::string_view> onActionTriggered;
    Signal<size_t, std::string_view> onRecentItemClicked;

private:
    [[nodiscard]] float innerContentWidth() const noexcept;
    void syncWidths();
    void syncAccentTint();
    void rebuildActions();
    void rebuildRecent();

    float card_width_{540.0f};
    Container* card_{nullptr};
    Icon* icon_{nullptr};
    Label* title_lbl_{nullptr};
    Label* desc_lbl_{nullptr};
    Widget* actions_row_{nullptr};
    Widget* recent_host_{nullptr};

    std::vector<EmptyStateAction> actions_;
    std::vector<Button*> action_buttons_;

    bool has_recent_section_{false};
    std::string recent_heading_;
    std::vector<EmptyStateRecentItem> recent_items_;
    std::string recent_empty_placeholder_;

    ScopedConnection theme_conn_;
};

// 6. Accordion
class Accordion : public Control {
public:
    struct Section {
        std::string title;
        bool expanded{false};
        std::string summary_text;
    };
    using Control::Control;
    void setSections(std::vector<Section> s) { sections_ = std::move(s); markVisualDirty(); }
    void toggleSection(size_t idx);
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<size_t, bool> onSectionToggled;

private:
    std::vector<Section> sections_;
    int32_t hovered_idx_{-1};
};

// 6b. CollapsibleSection (Interactive Expandable Container hosting real child widgets!)
class CollapsibleSection : public Widget {
public:
    explicit CollapsibleSection(std::string title = {}, std::string subtitle = {},
                                bool expanded = false, ApplicationContext* ctx = nullptr);

    void setTitle(std::string title) { title_ = std::move(title); markVisualDirty(); }
    [[nodiscard]] const std::string& title() const noexcept { return title_; }
    void setSubtitle(std::string subtitle) { subtitle_ = std::move(subtitle); markVisualDirty(); }
    [[nodiscard]] const std::string& subtitle() const noexcept { return subtitle_; }

    void setExpanded(bool expanded, bool emit_signal = true);
    [[nodiscard]] bool expanded() const noexcept { return expanded_; }
    void toggle() { setExpanded(!expanded_, true); }

    /// Child widget host shown when expanded and hidden cleanly from Yoga layout when collapsed.
    [[nodiscard]] Container* content() const noexcept { return content_; }

    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::Group; }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<bool> onExpandedChanged;

private:
    [[nodiscard]] RectF headerRect() const noexcept;

    std::string title_;
    std::string subtitle_;
    bool expanded_{false};
    bool header_hovered_{false};
    float header_height_{46.0f};
    Container* content_{nullptr};
};

// 7. Splitter
class Splitter : public Control {
public:
    explicit Splitter(bool vertical = false, ApplicationContext* ctx = nullptr);
    void setRatio(float r) { ratio_ = std::clamp(r, min_ratio_, max_ratio_); markVisualDirty(); onRatioChanged.emit(ratio_); }
    void setRatioBounds(float min_r, float max_r) noexcept {
        min_ratio_ = std::clamp(min_r, 0.05f, 0.90f);
        max_ratio_ = std::clamp(max_r, min_ratio_ + 0.05f, 0.95f);
        ratio_ = std::clamp(ratio_, min_ratio_, max_ratio_);
    }
    [[nodiscard]] float ratio() const noexcept { return ratio_; }
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::Splitter; }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<float> onRatioChanged;

private:
    bool vertical_{false};
    float ratio_{0.35f};
    float min_ratio_{0.15f};
    float max_ratio_{0.85f};
    bool dragging_{false};
};

// 8. DockManager
class DockManager : public Widget {
public:
    struct DockPanel { std::string id; std::string title; std::string dock_zone{"center"}; bool visible{true}; };
    using Widget::Widget;
    void addPanel(DockPanel p) { panels_.push_back(std::move(p)); markVisualDirty(); }
    [[nodiscard]] const std::vector<DockPanel>& panels() const noexcept { return panels_; }
    [[nodiscard]] std::string serializeLayoutJson() const;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::vector<DockPanel> panels_;
};

// 9. Scrollbar
class Scrollbar : public RangeControl {
public:
    explicit Scrollbar(bool vertical = true, ApplicationContext* ctx = nullptr);
    void setThumbFraction(float frac) noexcept { thumb_frac_ = std::clamp(frac, 0.08f, 1.0f); markVisualDirty(); }
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::ScrollBar; }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    bool vertical_{true};
    float thumb_frac_{0.25f};
};

// 10. StatusBar
class StatusBar : public Widget {
public:
    explicit StatusBar(ApplicationContext* ctx = nullptr);
    void setLeftText(std::string t) { left_text_ = std::move(t); markVisualDirty(); }
    void setRightText(std::string t) { right_text_ = std::move(t); markVisualDirty(); }
    void setStatusColor(Color c) { indicator_color_ = c; markVisualDirty(); }
    void clearStatusColor() { indicator_color_.reset(); markVisualDirty(); }
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::Status; }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::string left_text_{"Ready"};
    std::string right_text_{"SLEEPING <0.1% CPU"};
    std::optional<Color> indicator_color_;
};

// 11. Toolbar
class Toolbar : public Widget {
public:
    explicit Toolbar(ApplicationContext* ctx = nullptr);
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::Toolbar; }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
};

// 12. TabBar (Default: Transparent background, marked ONLY by 2dp accent line!)
enum class TabStyle : uint8_t { Underline = 0, TopLine, Pill };

class TabBar : public Control {
public:
    explicit TabBar(ApplicationContext* ctx = nullptr);
    void setTabs(std::vector<std::string> labels);
    void setActiveIndex(size_t idx, bool emit_signal = true);
    [[nodiscard]] size_t activeIndex() const noexcept { return active_idx_; }
    void setTabStyle(TabStyle st) noexcept { tab_style_ = st; markVisualDirty(); }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::TabList; }
    Signal<size_t> onSelectionChanged;

private:
    std::vector<std::string> tabs_;
    size_t active_idx_{0};
    int32_t hovered_idx_{-1};
    float indicator_idx_{0.0f};
    uint64_t indicator_anim_id_{0};
    TabStyle tab_style_{TabStyle::Underline};
};

// 13. MenuBar
class MenuBar : public Control {
public:
    explicit MenuBar(ApplicationContext* ctx = nullptr);
    void setMenus(std::vector<std::string> titles) { titles_ = std::move(titles); markVisualDirty(); }
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::MenuBar; }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<size_t, std::string_view> onMenuSelected;

private:
    std::vector<std::string> titles_;
    int32_t hovered_{-1};
};

// 14. NavigationBar, 15. NavigationMenu, 16. DrawerMenu, 17. Ribbon
class NavigationBar : public TabBar { public: using TabBar::TabBar; };

class NavigationMenu : public Control {
public:
    using Control::Control;
    void setItems(std::vector<std::string> items) { items_ = std::move(items); markVisualDirty(); }
    void setSelectedIndex(size_t idx, bool emit_signal = true);
    [[nodiscard]] size_t selectedIndex() const noexcept { return selected_; }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<size_t> onSelectionChanged;

private:
    std::vector<std::string> items_;
    size_t selected_{0};
    int32_t hovered_idx_{-1};
};

class DrawerMenu : public OverlayBase {
public:
    using OverlayBase::OverlayBase;
    void setTitle(std::string t) { title_ = std::move(t); markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::string title_{"Menu"};
};

class Ribbon : public Container {
public:
    using Container::Container;
    void setTabs(std::vector<std::string> t) { tabs_ = std::move(t); markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::vector<std::string> tabs_;
};

// 18. Breadcrumbs, 19. Link, 20. AnchorLink, 21. BackToTopButton, 22. Carousel
class Breadcrumbs : public Control {
public:
    using Control::Control;
    void setSegments(std::vector<std::string> segs) { segments_ = std::move(segs); markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<size_t> onSegmentClicked;

private:
    std::vector<std::string> segments_;
};

class Link : public Control {
public:
    explicit Link(std::string label = {}, std::string href = {}, ApplicationContext* ctx = nullptr);
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::Link; }
    Signal<std::string_view> onActivated;

protected:
    std::string label_;
    std::string href_;
};

class AnchorLink : public Link { public: using Link::Link; };

class BackToTopButton : public Button {
public:
    explicit BackToTopButton(ApplicationContext* ctx = nullptr);
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
};

class Carousel : public Control {
public:
    using Control::Control;
    void setSlides(std::vector<std::string> titles) { slides_ = std::move(titles); markVisualDirty(); }
    void setCurrentSlide(size_t i) { if (!slides_.empty()) current_ = i % slides_.size(); markVisualDirty(); }
    [[nodiscard]] size_t currentSlide() const noexcept { return current_; }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<size_t> onSelectionChanged;

private:
    std::vector<std::string> slides_;
    size_t current_{0};
};

// 23. DataTable / PropertyGrid (Virtualized 100k+ rows, stable RowId!)
struct TableColumn {
    std::string id;
    std::string title;
    float width{140.0f};
    bool monospace{false};
};

struct TableRow {
    RowId id{0};
    std::vector<std::string> cells;
};

class DataTable : public SelectableListBase {
public:
    explicit DataTable(ApplicationContext* ctx = nullptr);
    void setColumns(std::vector<TableColumn> cols) { columns_ = std::move(cols); markVisualDirty(); }
    void setRows(std::vector<TableRow> rows);
    void setVirtualRowProvider(size_t total_rows, std::function<TableRow(size_t)> provider);
    void setSelectedRow(RowId id, bool emit_signal = true);
    [[nodiscard]] RowId selectedRow() const noexcept { return selectedId(); }
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::Table; }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<RowId> onSelectionChanged;

protected:
    [[nodiscard]] RowId rowIdAtIndex(size_t idx) const override;
    void onPrimaryRowChanged(RowId id, int64_t idx) override;

private:
    std::vector<TableColumn> columns_;
    std::vector<TableRow> rows_;
    std::function<TableRow(size_t)> virtual_provider_;
    float header_height_{28.0f};
    float row_height_{26.0f};
};

// 24. TreeView / TreeTable
struct TreeNode {
    uint64_t id{0};
    std::string label;
    std::string secondary_col;
    int depth{0};
    bool expandable{false};
    bool expanded{true};
};

class TreeView : public SelectableListBase {
public:
    explicit TreeView(ApplicationContext* ctx = nullptr);
    void setNodes(std::vector<TreeNode> nodes);
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::Tree; }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<uint64_t> onSelectionChanged;

protected:
    [[nodiscard]] RowId rowIdAtIndex(size_t idx) const override;
    void onPrimaryRowChanged(RowId id, int64_t idx) override;

private:
    void rebuildVisibleIndices();

    std::vector<TreeNode> nodes_;
    std::vector<size_t> visible_indices_;
};

// 25. ThumbnailGrid (2D O(visible) Virtualized Grid for Exif GUI Editor!)
class AsyncThumbnailCache;

struct ThumbnailItem {
    uint64_t id{0};
    std::string filename;
    std::string badge_text; // e.g. "RAW", "CR3", "VIDEO", "BLOCKED"
    TextureHandle texture{0};
    std::optional<Color> placeholder_tint;
    // Extended metadata fields (all optional / defaulted for backwards compatibility)
    std::string secondary_text;
    std::optional<Color> secondary_color;
    std::string tertiary_text;
    std::optional<Color> badge_bg;
    std::optional<Color> badge_fg;
    std::string left_badge_text; // e.g. "XMP"
    std::string placeholder_ext; // e.g. "MP4", "JPG"
    std::string tooltip_text;
    Vec2I texture_size{0, 0};
    bool show_play_indicator{false};
    bool show_geo_dot{false};
    bool is_video{false};
    // Optional fields for automatic AsyncThumbnailCache integration
    std::string thumbnail_key;
    std::string thumbnail_path;
    int32_t thumbnail_sub_index{0};
};

enum class ThumbnailLayoutMode : uint8_t {
    Grid = 0,
    Filmstrip
};

class ThumbnailGrid : public VirtualScrollView {
public:
    explicit ThumbnailGrid(ApplicationContext* ctx = nullptr);
    ~ThumbnailGrid() override;
    void setItems(std::vector<ThumbnailItem> items);
    void setItemTexture(uint64_t id, TextureHandle tex, Vec2I pixel_size = {});
    void setThumbnailCache(AsyncThumbnailCache* cache);
    [[nodiscard]] AsyncThumbnailCache* thumbnailCache() const noexcept { return thumb_cache_; }
    void applyCachedThumbnail(std::string_view key, uint64_t id, TextureHandle tex, Vec2I pixel_size = {});
    void appendActiveThumbnailKeys(std::unordered_set<std::string>& out_keys) const;
    void setTileSize(float sz);
    void setCellSize(float cell_w, float cell_h);
    void setLayoutMode(ThumbnailLayoutMode mode);
    [[nodiscard]] ThumbnailLayoutMode layoutMode() const noexcept { return layout_mode_; }

    void setMultiSelectEnabled(bool enabled) noexcept { multi_select_ = enabled; markVisualDirty(); }
    [[nodiscard]] bool multiSelectEnabled() const noexcept { return multi_select_; }

    void setReorderEnabled(bool enabled) noexcept { reorder_enabled_ = enabled; markVisualDirty(); }
    [[nodiscard]] bool reorderEnabled() const noexcept { return reorder_enabled_; }

    void setSelectedId(uint64_t id, bool emit_signal = false);
    void setSelectedIds(std::vector<uint64_t> ids, uint64_t primary_id = 0, bool emit_signal = false);
    void selectAll(bool emit_signal = true);
    void clearSelection(bool emit_signal = true);
    void scrollToId(uint64_t id);

    [[nodiscard]] uint64_t selectedId() const noexcept { return selected_id_; }
    [[nodiscard]] const std::vector<uint64_t>& selectedIds() const noexcept { return selected_ids_; }
    [[nodiscard]] bool isSelected(uint64_t id) const noexcept { return id != 0 && selected_id_set_.contains(id); }
    [[nodiscard]] size_t itemCount() const noexcept { return items_.size(); }

    [[nodiscard]] bool isFocusable() const noexcept override { return enabled_; }
    [[nodiscard]] std::string tooltipForPoint(Vec2F pos) const override;
    void applyStyleToYoga() override;
    void syncBoundsFromYoga(Vec2F parent_origin = {0.0f, 0.0f}) override;
    void onPointerEvent(PointerEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<uint64_t> onSelectionChanged;
    Signal<const std::vector<uint64_t>&> onMultiSelectionChanged;
    Signal<size_t, size_t> onVisibleRangeChanged;
    /// Emitted when drag-or-keyboard reordering completes: (moved_ids_in_visual_order, insert_index_before_removal).
    Signal<const std::vector<uint64_t>&, size_t> onItemsReordered;

private:
    void recomputeGridMetrics();
    [[nodiscard]] size_t computeColumns() const noexcept;
    [[nodiscard]] float effectiveCellHeight() const noexcept;
    [[nodiscard]] int32_t indexOfId(uint64_t id) const noexcept;
    [[nodiscard]] int32_t hitTile(Vec2F pos) const noexcept;
    [[nodiscard]] RectF tileContentRect(size_t idx) const noexcept;
    [[nodiscard]] VisibleRange computeVisibleRange() const noexcept;
    [[nodiscard]] Vec2F screenToContent(Vec2F pos) const noexcept;
    void computeReorderTarget(Vec2F pos, size_t& out_slot, size_t& out_row, size_t& out_col_edge) const noexcept;
    bool commitReorder(const std::vector<uint64_t>& moved_ids, size_t raw_insert_idx);
    void ensureIndexVisible(size_t idx);
    void applySelectionState(std::vector<uint64_t> ids, uint64_t primary_id, bool emit_signal);
    void requestRangeFromCache(size_t first, size_t last);
    [[nodiscard]] static std::string effectiveThumbKey(const ThumbnailItem& item);

    std::vector<ThumbnailItem> items_;
    std::unordered_map<uint64_t, size_t> id_to_index_;
    AsyncThumbnailCache* thumb_cache_{nullptr};
    ThumbnailLayoutMode layout_mode_{ThumbnailLayoutMode::Grid};
    bool enabled_{true};
    bool multi_select_{false};
    bool reorder_enabled_{false};
    uint64_t selected_id_{0};
    uint64_t anchor_id_{0};
    std::vector<uint64_t> selected_ids_;
    std::unordered_set<uint64_t> selected_id_set_;
    int32_t hovered_idx_{-1};
    bool drag_candidate_{false};
    bool marquee_selecting_{false};
    bool marquee_additive_{false};
    bool reorder_candidate_{false};
    bool reorder_dragging_{false};
    uint64_t reorder_pending_collapse_id_{0};
    size_t reorder_insert_idx_{0};
    size_t reorder_bar_row_{0};
    size_t reorder_bar_col_{0};
    std::vector<uint64_t> reorder_moved_ids_;
    std::unordered_set<uint64_t> reorder_moved_set_;
    Vec2F drag_start_pos_{};
    Vec2F drag_start_content_{};
    Vec2F drag_end_content_{};
    std::vector<uint64_t> pre_drag_selection_;
    float cell_w_{122.0f};
    float cell_h_{138.0f};
    float cell_gap_{8.0f};
    size_t last_vis_first_{0};
    size_t last_vis_last_{0};
};

// 26. ImageViewport (50-100 MP Tiling / Mipmaps / ICC Profile / Max Zoom 32x / Pixel Hover!)
class ImageViewport : public InteractivePlotCanvas {
public:
    explicit ImageViewport(ApplicationContext* ctx = nullptr);
    void setImageTexture(TextureHandle tex, Vec2I image_px, std::string icc_profile = "sRGB");
    void setZoom(float zoom) noexcept { zoom_ = std::clamp(zoom, 0.1f, max_zoom_); markVisualDirty(); onZoomChanged.emit(zoom_); }
    void resetView() noexcept { zoom_ = 1.0f; pan_offset_ = {0.0f, 0.0f}; markVisualDirty(); }
    [[nodiscard]] float zoom() const noexcept { return zoom_; }
    [[nodiscard]] float maxZoom() const noexcept { return max_zoom_; }
    void setShowGridOverlay(bool show) noexcept { show_rule_of_thirds_ = show; markVisualDirty(); }
    void setShowHud(bool show) noexcept { show_hud_ = show; markVisualDirty(); }
    void setHudText(std::string text) { hud_override_ = std::move(text); markVisualDirty(); }
    void setEmptyMessage(std::string msg) { empty_message_ = std::move(msg); markVisualDirty(); }
    void onWheelEvent(WheelEvent& ev) override;
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<float> onZoomChanged;
    Signal<Vec2I> onPixelHover;

private:
    [[nodiscard]] RectF fittedImageRect() const noexcept;

    TextureHandle texture_{0};
    Vec2I image_size_{0, 0};
    std::string icc_profile_{"sRGB"};
    std::string hud_override_;
    std::string empty_message_;
    float zoom_{1.0f};
    float max_zoom_{32.0f}; // Consistent 32x max zoom across property & event!
    Vec2F pan_offset_{};
    bool dragging_{false};
    Vec2F drag_last_pos_{};
    bool show_rule_of_thirds_{false};
    bool show_hud_{true};
};

// 27. MapView (Interactive GPU Web Mercator Slippy Map with Pluggable IMapTileProvider)
class IMapTileProvider {
public:
    virtual ~IMapTileProvider() = default;
    [[nodiscard]] virtual std::string providerName() const = 0;
    /// Returns an already-uploaded GPU TextureHandle for (z, x, y), or 0 if not yet loaded.
    [[nodiscard]] virtual TextureHandle getTileTexture(int /*z*/, int /*x*/, int /*y*/) { return 0; }
    /// Schedules asynchronous fetching/decoding of tile (z, x, y) if not cached.
    virtual void requestTile(int /*z*/, int /*x*/, int /*y*/) {}
};

struct GeoPin {
    std::string label;
    double lat{0.0};
    double lon{0.0};
};

struct GeoMarker {
    double lat{0.0};
    double lon{0.0};
    int count{1};
    bool pending{false};
    std::string label;
};

struct GeoRoutePoint {
    double lat{0.0};
    double lon{0.0};
};

class MapView : public Control {
public:
    explicit MapView(ApplicationContext* ctx = nullptr);
    void setCenter(double lat, double lon, double zoom = 12.0);
    void setZoom(double zoom);
    [[nodiscard]] double centerLat() const noexcept { return lat_; }
    [[nodiscard]] double centerLon() const noexcept { return lon_; }
    [[nodiscard]] double zoomLevel() const noexcept { return zoom_; }

    void setPins(std::vector<GeoPin> pins) { pins_ = std::move(pins); markVisualDirty(); }
    void setMarkers(std::vector<GeoMarker> markers) { markers_ = std::move(markers); markVisualDirty(); }
    void setRoutePath(std::vector<GeoRoutePoint> route, bool dashed = true) {
        route_path_ = std::move(route);
        route_dashed_ = dashed;
        markVisualDirty();
    }
    void setDropPin(std::optional<GeoPin> pin) { drop_pin_ = std::move(pin); markVisualDirty(); }
    [[nodiscard]] const std::optional<GeoPin>& dropPin() const noexcept { return drop_pin_; }
    void setAttributionText(std::string text) { attribution_ = std::move(text); markVisualDirty(); }
    void setTileProvider(std::shared_ptr<IMapTileProvider> p) { provider_ = std::move(p); markVisualDirty(); }
    void fitToMarkers();
    void zoomIn() { setZoom(zoom_ + 1.0); }
    void zoomOut() { setZoom(zoom_ - 1.0); }
    [[nodiscard]] RectF zoomInButtonRect() const noexcept;
    [[nodiscard]] RectF zoomOutButtonRect() const noexcept;

    // Pure Web Mercator (EPSG:3857) projection helpers (256 px tiles)
    [[nodiscard]] static Vec2D latLonToWorldPx(double lat, double lon, double zoom) noexcept;
    [[nodiscard]] static Vec2D worldPxToLatLon(double wx, double wy, double zoom) noexcept;
    [[nodiscard]] Vec2F latLonToScreen(double lat, double lon) const noexcept;
    [[nodiscard]] Vec2D screenToLatLon(Vec2F screen) const noexcept;

    void onPointerEvent(PointerEvent& ev) override;
    void onWheelEvent(WheelEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<double, double> onMapClicked; // (lat, lon) on tap without drag
    Signal<double, double> onDropPinDragged; // (lat, lon) when existing drop_pin is dragged
    Signal<double, double> onMarkerClicked; // (lat, lon) when an existing marker is clicked
    Signal<double, double, double> onViewportChanged; // (lat, lon, zoom)

private:
    double lat_{-29.6883};
    double lon_{-53.8083};
    double zoom_{12.0};
    std::vector<GeoPin> pins_;
    std::vector<GeoMarker> markers_;
    std::vector<GeoRoutePoint> route_path_;
    bool route_dashed_{true};
    std::optional<GeoPin> drop_pin_;
    std::string attribution_{"© OpenStreetMap contributors"};
    std::shared_ptr<IMapTileProvider> provider_;

    bool dragging_{false};
    bool dragging_pin_{false};
    bool moved_during_drag_{false};
    Vec2F drag_start_pos_{};
    Vec2D drag_start_world_{};
    int32_t hovered_marker_{-1};
    int32_t hovered_zoom_btn_{-1}; // 0=zoomIn(+), 1=zoomOut(-)
};

// 28. TaskQueuePanel (Bound to TaskPool!)
class TaskQueuePanel : public Container {
public:
    explicit TaskQueuePanel(ApplicationContext* ctx = nullptr);
    void setTasks(std::vector<TaskSnapshot> tasks) { tasks_ = std::move(tasks); markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::vector<TaskSnapshot> tasks_;
};

// 29. CodeEditor (XML .dspreset / JSON Syntax Highlight + Scrollable Gutter + Search + Copy)
struct CodeDiagnostic {
    int line{1};
    std::string message;
    bool is_error{true};
};

class CodeEditor : public InputControl {
public:
    explicit CodeEditor(ApplicationContext* ctx = nullptr);
    void setSourceCode(std::string code);
    [[nodiscard]] const std::string& sourceCode() const noexcept { return source_; }
    void setDiagnostics(std::vector<CodeDiagnostic> diags) { diagnostics_ = std::move(diags); markVisualDirty(); }
    void setSearchQuery(std::string query);
    [[nodiscard]] const std::string& searchQuery() const noexcept { return search_query_; }
    [[nodiscard]] size_t searchMatchCount() const noexcept { return search_match_count_; }
    void setScrollLine(float line_offset) noexcept;
    [[nodiscard]] float scrollLine() const noexcept { return scroll_line_; }
    [[nodiscard]] size_t lineCount() const noexcept { return lines_.size(); }
    [[nodiscard]] bool acceptsTextInput() const noexcept override { return !read_only_; }
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::TextInput; }
    void onWheelEvent(WheelEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    Signal<std::string_view> onValueChanged;

private:
    void recomputeSearchMatches();

    std::string source_;
    std::vector<std::string> lines_;
    std::vector<CodeDiagnostic> diagnostics_;
    std::string search_query_;
    size_t search_match_count_{0};
    float scroll_line_{0.0f};
    float scroll_x_{0.0f};
};

// 30. DesignerCanvas (WYSIWYG UI Editor for Decent Sampler Editor — 8 Resize Handles, Smart Snap Guides & Offscreen PNG!)
enum class DesignerItemKind : uint8_t {
    Knob = 0,
    Slider,
    Button,
    Label,
    Menu,
    XYPad,
    Keyboard,
    Image,
    MultiFrameImage,
    ShapeRect,
    Custom
};

struct DesignerItem {
    uint64_t id{0};
    std::string name;
    std::string type_name{"knob"};
    RectF rect{};
    bool selected{false};
    // Extended WYSIWYG properties (all defaulted for backwards compatibility)
    DesignerItemKind kind{DesignerItemKind::Knob};
    bool locked{false};
    bool visible{true};
    float value_norm{0.5f};
    std::string text;
    std::optional<Color> fill_color;
    std::optional<Color> text_color;
    float font_size{13.0f};
    TextureHandle texture{0};
    int32_t filmstrip_frames{0};
    bool filmstrip_horizontal{false};
};

class DesignerCanvas : public InteractivePlotCanvas {
public:
    explicit DesignerCanvas(ApplicationContext* ctx = nullptr);
    void setItems(std::vector<DesignerItem> items) { items_ = std::move(items); markVisualDirty(); }
    [[nodiscard]] const std::vector<DesignerItem>& items() const noexcept { return items_; }

    /// Logical instrument UI dimensions (Decent Sampler default: 812 x 375).
    void setCanvasSize(Vec2F sz) noexcept {
        canvas_size_ = {std::max(64.0f, sz.x), std::max(64.0f, sz.y)};
        markVisualDirty();
    }
    [[nodiscard]] Vec2F canvasSize() const noexcept { return canvas_size_; }
    void setCanvasBackground(std::optional<Color> bg_color, TextureHandle bg_tex = 0) {
        canvas_bg_color_ = bg_color;
        canvas_bg_tex_ = bg_tex;
        markVisualDirty();
    }
    void setZoom(float z) noexcept { zoom_ = std::clamp(z, 0.25f, 4.0f); markVisualDirty(); }
    [[nodiscard]] float zoom() const noexcept { return zoom_; }
    void setSnapGrid(float step_dp) noexcept { snap_grid_ = std::max(1.0f, step_dp); }
    void setSelectedId(uint64_t id, bool emit_signal = false);
    [[nodiscard]] uint64_t selectedId() const noexcept;

    /// Renders the instrument canvas (without editor grid/selection handles) to an OffscreenSdfRenderer
    /// and returns raw PNG bytes ready to embed into a .dsbundle as background.png.
    [[nodiscard]] std::vector<uint8_t> renderToOffscreenPng(OffscreenSdfRenderer& renderer,
                                                            const ThemeTokens& theme,
                                                            bool exclude_interactive_controls = true) const;

    void onPointerEvent(PointerEvent& ev) override;
    void onWheelEvent(WheelEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<uint64_t> onSelectionChanged;
    Signal<uint64_t, RectF> onItemMoved;
    Signal<uint64_t, RectF> onItemResized;
    Signal<uint64_t, RectF, RectF> onItemCommitted; // (id, old_rect, new_rect)
    Signal<uint64_t, Vec2F> onContextMenuRequested; // (item_id_or_0, canvas_pos)

private:
    enum class DragMode : uint8_t { None = 0, Move, ResizeTL, ResizeT, ResizeTR, ResizeR, ResizeBR, ResizeB, ResizeBL, ResizeL };

    [[nodiscard]] RectF canvasViewportRect() const noexcept;
    [[nodiscard]] Vec2F screenToCanvas(Vec2F p) const noexcept;
    [[nodiscard]] RectF itemScreenRect(const DesignerItem& it) const noexcept;
    [[nodiscard]] DragMode hitResizeHandle(const RectF& screen_r, Vec2F p) const noexcept;
    void renderItemVisual(DrawList& dl, const DesignerItem& it, const RectF& r, float scale,
                          const ThemeTokens& theme, bool show_editor_chrome) const;

    std::vector<DesignerItem> items_;
    Vec2F canvas_size_{812.0f, 375.0f};
    std::optional<Color> canvas_bg_color_;
    TextureHandle canvas_bg_tex_{0};
    float zoom_{1.0f};
    float snap_grid_{4.0f};

    uint64_t dragging_id_{0};
    DragMode drag_mode_{DragMode::None};
    Vec2F drag_offset_{};
    Vec2F drag_start_canvas_{};
    RectF drag_start_rect_{};
    std::optional<float> snap_guide_x_;
    std::optional<float> snap_guide_y_;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
