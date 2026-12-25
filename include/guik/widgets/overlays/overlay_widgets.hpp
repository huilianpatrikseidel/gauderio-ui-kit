#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "guik/core/animation.hpp"
#include "guik/core/primitives/widget.hpp"

namespace gauderio::ui {

// 31. Overlay (Concrete Base — implemented before Dialog & Lightbox!)
class Overlay : public OverlayBase {
public:
    explicit Overlay(ApplicationContext* ctx = nullptr);
    ~Overlay() override;
    void setShowBackdrop(bool show) noexcept { show_backdrop_ = show; markVisualDirty(); }
    [[nodiscard]] float animProgress() const noexcept { return anim_progress_; }

    void open() override;
    void close() override;
    [[nodiscard]] bool hitTestSelf(Vec2F point) const noexcept override;
    void applyStyleToYoga() override;
    void syncBoundsFromYoga(Vec2F parent_origin = {0.0f, 0.0f}) override;
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

protected:
    [[nodiscard]] float effectiveOpacity() const noexcept;
    void drawModalBackdrop(DrawList& dl, const ThemeTokens& theme, float opacity) const;

    bool show_backdrop_{true};
    bool animate_open_close_{false};
    float open_anim_ms_{180.0f};
    float close_anim_ms_{145.0f};
    float anim_progress_{0.0f};
    AnimationId anim_id_{0};
};

// 32. Dialog (Intra-Window Modal with Scrim, Animated Open/Close & Interactive Body!)
class Dialog : public Overlay {
public:
    explicit Dialog(std::string title = {}, ApplicationContext* ctx = nullptr);
    void setTitle(std::string t) { title_ = std::move(t); markVisualDirty(); }
    void setBodyText(std::string b) { body_ = std::move(b); markLayoutDirty(); markVisualDirty(); }
    void setDialogSize(float width, float height) { dialog_w_ = width; dialog_h_ = height; markLayoutDirty(); markVisualDirty(); }
    /// Sets modal width with automatic height derived from wrapped body text, children, and buttons.
    void setDialogWidth(float width) { dialog_w_ = width; dialog_h_ = 0.0f; markLayoutDirty(); markVisualDirty(); }
    void setButtons(std::string confirm_label, std::string cancel_label = {}) {
        confirm_label_ = std::move(confirm_label);
        cancel_label_ = std::move(cancel_label);
        markLayoutDirty();
        markVisualDirty();
    }
    /// Optional interactive body container placed inside the centered modal card.
    [[nodiscard]] Widget* bodyHost() const noexcept { return body_host_; }
    [[nodiscard]] RectF dialogRect() const noexcept;

    void open() override;
    void close() override;
    void applyStyleToYoga() override;
    void syncBoundsFromYoga(Vec2F parent_origin = {0.0f, 0.0f}) override;
    void onPointerEvent(PointerEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;
    void renderTree(DrawList& dl, const ThemeTokens& theme, bool debug_yoga_overlay = false) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    void onRenderOverlay(DrawList& dl, const ThemeTokens& theme) override;
    Signal<bool> onConfirmed;

protected:
    [[nodiscard]] float computeAutoHeight() const noexcept;
    [[nodiscard]] RectF confirmButtonRect(RectF box) const noexcept;
    [[nodiscard]] RectF cancelButtonRect(RectF box) const noexcept;

    std::string title_;
    std::string body_;
    std::string confirm_label_;
    std::string cancel_label_;
    float dialog_w_{460.0f};
    float dialog_h_{240.0f};
    int hovered_btn_{-1}; // 0=cancel, 1=confirm
    Widget* body_host_{nullptr};
};

// 32a. MessageDialog (Standardized Ok / OkCancel / YesNo / SaveDiscardCancel Modal!)
enum class MessageSeverity : uint8_t { Info = 0, Warning, Danger };
enum class MessageButton : uint8_t { None = 0, Ok, Cancel, Yes, No, Save, Discard };
enum class MessageButtons : uint8_t { Ok = 0, OkCancel, YesNo, SaveDiscardCancel };

class MessageDialog : public Dialog {
public:
    explicit MessageDialog(ApplicationContext* ctx = nullptr);

    void showMessage(std::string title, std::string body,
                     MessageButtons buttons = MessageButtons::Ok,
                     MessageSeverity severity = MessageSeverity::Info,
                     std::function<void(MessageButton)> callback = nullptr);

    void setSecondaryLabel(std::string label) { secondary_label_ = std::move(label); markVisualDirty(); }
    void setSeverity(MessageSeverity sev) noexcept { severity_ = sev; markVisualDirty(); }
    [[nodiscard]] MessageSeverity severity() const noexcept { return severity_; }

    void onPointerEvent(PointerEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    void onRenderOverlay(DrawList& dl, const ThemeTokens& theme) override;

    Signal<MessageButton> onButtonClicked;

private:
    [[nodiscard]] RectF secondaryButtonRect(RectF box) const noexcept;
    void triggerButton(MessageButton btn);

    MessageSeverity severity_{MessageSeverity::Info};
    MessageButtons buttons_{MessageButtons::Ok};
    MessageButton confirm_btn_{MessageButton::Ok};
    MessageButton secondary_btn_{MessageButton::None};
    MessageButton cancel_btn_{MessageButton::None};
    std::string secondary_label_;
    bool secondary_hovered_{false};
    std::function<void(MessageButton)> one_shot_cb_;
};

// 32b. AboutDialog (Tabbed Brand Modal — GPU Procedural Shader Header + Third-Party & Licenses)
struct AboutThirdPartyEntry {
    std::string name;
    std::string version;
    std::string license;
    std::string copyright;
    std::string role;
};

struct AboutDialogDesc {
    std::string app_name{"gauderio app"};
    std::string subtitle{};
    std::string version_text{"v1.0.0"};
    std::string engine_tag{};
    std::string copyright_text{};
    std::string license_text{};
    std::string version_label{"Version"};
    std::string copyright_label{"Copyright"};
    std::string license_label{"License"};
    std::vector<std::pair<std::string, std::string>> extra_info_rows{};
    std::string app_summary{};
    std::string app_license_body{};
    std::vector<AboutThirdPartyEntry> third_party{};
    std::string third_party_notices{};
    std::string close_label{"Close"};
    std::string tab_about_label{"About"};
    std::string tab_third_party_label{"Third-Party"};
    std::string tab_licenses_label{"Licenses"};
    SplashBackdropPattern backdrop_pattern{SplashBackdropPattern::AutoByAccentHue};
    float backdrop_motion_speed{0.65f};
};

class AboutDialog : public Overlay {
public:
    explicit AboutDialog(ApplicationContext* ctx = nullptr);
    ~AboutDialog() override;

    void setInfo(AboutDialogDesc desc);
    [[nodiscard]] const AboutDialogDesc& info() const noexcept { return desc_; }
    [[nodiscard]] size_t activeTab() const noexcept { return active_tab_; }
    void setActiveTab(size_t tab_index, bool animate = true);
    [[nodiscard]] RectF cardRect() const noexcept;
    [[nodiscard]] static std::vector<AboutThirdPartyEntry> frameworkCredits();

    void open() override;
    void close() override;
    void onPointerEvent(PointerEvent& ev) override;
    void onWheelEvent(WheelEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    void startBackdropAnimation();
    void stopBackdropAnimation();
    [[nodiscard]] RectF tabBarRect(RectF card) const noexcept;
    [[nodiscard]] RectF bodyViewportRect(RectF card) const noexcept;
    [[nodiscard]] RectF closeButtonRect(RectF card) const noexcept;
    [[nodiscard]] float measureContentHeight(RectF body_r, const ThemeTokens& theme) const;
    [[nodiscard]] RectF scrollbarThumbRect(RectF body_r, float content_h) const noexcept;

    AboutDialogDesc desc_{};
    size_t active_tab_{0};
    float tab_indicator_pos_{0.0f};
    uint64_t tab_anim_id_{0};
    int32_t hovered_tab_{-1};
    bool close_hovered_{false};
    float scroll_y_{0.0f};
    float content_h_cache_{0.0f};
    bool dragging_scroll_{false};
    float drag_start_y_{0.0f};
    float drag_start_scroll_{0.0f};
    float shader_time_sec_{1.8f};
    AnimationId backdrop_anim_id_{0};
};

// 33. Lightbox (Fullscreen Image Preview Overlay)
class Lightbox : public Overlay {
public:
    using Overlay::Overlay;
    void setCaption(std::string c) { caption_ = std::move(c); markVisualDirty(); }
    void setTexture(TextureHandle t) { texture_ = t; markVisualDirty(); }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::string caption_;
    TextureHandle texture_{0};
};

// 34. Popup (Popover), 35. PopupTip, 36. Tooltip
class Popup : public OverlayBase {
public:
    using OverlayBase::OverlayBase;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
};

class PopupTip : public Popup {
public:
    explicit PopupTip(std::string title = {}, std::string body = {}, ApplicationContext* ctx = nullptr);
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::string title_;
    std::string body_;
};

class Tooltip : public OverlayBase {
public:
    explicit Tooltip(std::string text = {}, ApplicationContext* ctx = nullptr);
    void setText(std::string t) { text_ = std::move(t); markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::string text_;
};

// 37. ExpandableMenu (Concrete Base — Animated Open/Close & Hover-Switchable TitleBar Menus!)
class ExpandableMenu : public MenuBase {
public:
    explicit ExpandableMenu(ApplicationContext* ctx = nullptr);
    ~ExpandableMenu() override;
    /// Opens the menu as a full-window anchored popover at logical coordinates `anchor_pos`.
    /// Pass `cross_switch = true` when switching seamlessly between adjacent TitleBar menus on hover.
    void openAt(Vec2F anchor_pos, float min_width = 224.0f, bool cross_switch = false);
    [[nodiscard]] RectF menuRect() const noexcept;
    [[nodiscard]] float animProgress() const noexcept { return anim_progress_; }

    void open() override;
    void close() override;
    [[nodiscard]] bool hitTestSelf(Vec2F point) const noexcept override;
    void applyStyleToYoga() override;
    void syncBoundsFromYoga(Vec2F parent_origin = {0.0f, 0.0f}) override;
    void onPointerEvent(PointerEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    /// Emitted when the user clicks outside the popup card (useful for TitleBar menu switching).
    Signal<Vec2F> onOutsideClick;
    /// Emitted when the pointer moves outside the popup card while open (for TitleBar menu hover-switching!).
    Signal<Vec2F> onOutsideMove;

protected:
    [[nodiscard]] int32_t hitItemIndex(Vec2F pos) const noexcept;
    [[nodiscard]] RectF submenuRect() const noexcept;
    [[nodiscard]] int32_t hitSubmenuIndex(Vec2F pos) const noexcept;

    Vec2F anchor_pos_{0.0f, 0.0f};
    float min_width_{224.0f};
    bool anchored_{false};
    float anim_progress_{0.0f};
    AnimationId anim_id_{0};
    int32_t open_submenu_index_{-1};
    int32_t hovered_submenu_item_{-1};
};

// 38. DropdownMenu, 39. ContextualMenu, 40. Submenu, 41. Megamenu, 42. PieMenu
class DropdownMenu : public ExpandableMenu { public: using ExpandableMenu::ExpandableMenu; };
class ContextualMenu : public ExpandableMenu { public: using ExpandableMenu::ExpandableMenu; };
class Submenu : public ExpandableMenu { public: using ExpandableMenu::ExpandableMenu; };

class Megamenu : public OverlayBase {
public:
    using OverlayBase::OverlayBase;
    void setColumns(std::vector<std::string> col_headers) { headers_ = std::move(col_headers); markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::vector<std::string> headers_;
};

class PieMenu : public MenuBase {
public:
    using MenuBase::MenuBase;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
};

// 43. SideSheet & 44. BottomSheet (Critically Damped zeta=1.0 — ZERO overshoot at screen edge!)
class SideSheet : public Overlay {
public:
    explicit SideSheet(std::string title = {}, ApplicationContext* ctx = nullptr);
    void setSheetWidth(float w) noexcept { sheet_w_ = std::max(220.0f, w); markVisualDirty(); }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::string title_;
    float sheet_w_{340.0f};
};

class BottomSheet : public Overlay {
public:
    explicit BottomSheet(std::string title = {}, ApplicationContext* ctx = nullptr);
    void setSheetHeight(float h) noexcept { sheet_h_ = std::max(160.0f, h); markVisualDirty(); }
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::string title_;
    float sheet_h_{240.0f};
};

// 45. Snackbar (WCAG paired action button + status indicator)
class Snackbar : public OverlayBase {
public:
    explicit Snackbar(std::string message = {}, std::string action_label = {}, ApplicationContext* ctx = nullptr);
    void setMessage(std::string msg, std::string action = {});
    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::Alert; }
    Signal<> onActionClick;

private:
    std::string message_;
    std::string action_label_;
    bool action_hovered_{false};
};

// 46. Badge (Semantic WCAG on_* pairs!)
enum class BadgeVariant : uint8_t { Primary = 0, Success, Warning, Danger, Info, Neutral };

class Badge : public Widget {
public:
    explicit Badge(std::string text = {}, BadgeVariant variant = BadgeVariant::Primary,
                   ApplicationContext* ctx = nullptr);
    void setText(std::string t) { text_ = std::move(t); markVisualDirty(); }
    void setVariant(BadgeVariant v) noexcept { variant_ = v; markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::string text_;
    BadgeVariant variant_{BadgeVariant::Primary};
};

// 47. Icon (Vector SVG / Built-In Atlas Icon)
class Icon : public Widget {
public:
    explicit Icon(std::string name = {}, float size_dp = 16.0f, ApplicationContext* ctx = nullptr);
    void setIconName(std::string name) { name_ = std::move(name); markVisualDirty(); }
    void setTint(std::optional<Color> c) { tint_ = c; markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::string name_;
    std::optional<Color> tint_;
};

// 48. ProgressIndicator (Concrete Base + Circular Ring — NO downward delegation to ProgressBar!)
class ProgressIndicator : public Widget {
public:
    explicit ProgressIndicator(ApplicationContext* ctx = nullptr);
    void setProgress(float frac_0_to_1) noexcept { progress_ = std::clamp(frac_0_to_1, 0.0f, 1.0f); markVisualDirty(); }
    [[nodiscard]] float progress() const noexcept { return progress_; }
    void setIndeterminate(bool v) noexcept { indeterminate_ = v; markVisualDirty(); }
    void setShowPercentage(bool v) noexcept { show_pct_ = v; markVisualDirty(); }
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::ProgressIndicator; }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

protected:
    float progress_{0.0f};
    bool indeterminate_{false};
    bool show_pct_{true};
};

// 49. ProgressBar (Linear Horizontal Progress — derives cleanly from ProgressIndicator!)
class ProgressBar : public ProgressIndicator {
public:
    explicit ProgressBar(ApplicationContext* ctx = nullptr);
    void setLabel(std::string label) { label_ = std::move(label); markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    std::string label_;
};

// 50. Spinner (30 FPS Decorative Cap)
class Spinner : public Widget {
public:
    explicit Spinner(float size_dp = 24.0f, ApplicationContext* ctx = nullptr);
    void advanceAngle(float dt_sec) noexcept;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    float angle_deg_{0.0f};
};

// 51. SkeletonScreen (30 FPS Shimmer Cap)
class SkeletonScreen : public Widget {
public:
    explicit SkeletonScreen(ApplicationContext* ctx = nullptr);
    void setLineCount(int n) noexcept { lines_ = std::max(1, n); markVisualDirty(); }
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    int lines_{3};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
