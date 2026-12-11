#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "guik/core/events.hpp"
#include "guik/core/irenderer.hpp"
#include "guik/core/primitives/widget.hpp"
#include "guik/core/signal.hpp"
#include "guik/core/theme_tokens.hpp"
#include "guik/core/types.hpp"

struct SDL_Window;

namespace gauderio::ui {

class ApplicationContext;

enum class WindowChromeMode : uint8_t {
    CustomStandard = 0,     // Default: 44dp borderless TitleBar + WorkspaceSwitcher + WindowControls
    CustomCompactDialog,    // 36dp compact TitleBar for OS-level DialogWindow
    FramelessNoChrome,      // SplashWindow (transparent SDF rounded + blur)
    NativeOsChrome,         // OS fallback chrome
    EmbeddedPlugin          // Hosted child view (HWND/NSView*/X11) inside DAW/host — zero SDL loop!
};

enum class WindowModality : uint8_t {
    NonModal = 0,
    ParentModal,
    ApplicationModal
};

enum class DialogResult : uint8_t {
    None = 0,
    Confirmed,
    Cancelled,
    Custom
};

enum class SplashBlurMode : uint8_t {
    None = 0,
    OsDesktopBackdrop
};

enum class LoopPowerState : uint8_t {
    Sleeping = 0,    // < 0.1% CPU, 0 frames/s, blocks in SDL_WaitEvent
    ArmedSilent = 1, // 20 Hz lightweight atomic poll, 0 frames/s while silent
    ActiveVSync = 2  // 60 FPS (or 30 FPS decorative cap) active animation/realtime UI
};

/// Registration handle for realtime visual widgets (LevelMeter, SpectrumAnalyzer, Playhead)
/// enabling zero-lock Armed-Poll wakeup without ever calling SDL_PushEvent from producer threads.
struct RealtimeWatch {
    uint64_t id{0};
    std::function<bool()> is_active_fn; // polls atomic generation/level on UI thread
    bool armed{true};
};

// ============================================================================
// W3: WorkspaceSwitcher (Transparent TitleBar Tabs — Marked ONLY by 2dp Accent Line!)
// ============================================================================
struct WorkspaceItem {
    std::string id;
    std::string label;
    bool dirty{false};
    bool enabled{true};
};

class WorkspaceSwitcher : public Control {
public:
    explicit WorkspaceSwitcher(ApplicationContext* ctx = nullptr);

    void setWorkspaces(std::vector<WorkspaceItem> items);
    void setWorkspaceDirty(std::string_view id, bool dirty);
    void setWorkspaceEnabled(std::string_view id, bool enabled);
    void setActiveId(std::string id, bool emit_signal = true);
    [[nodiscard]] const std::string& activeId() const noexcept { return active_id_; }
    [[nodiscard]] const std::vector<WorkspaceItem>& workspaces() const noexcept { return items_; }

    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;
    [[nodiscard]] A11yRole accessibleRole() const noexcept override { return A11yRole::TabList; }

    Signal<std::string_view, std::string_view> onSelectionChanged;

private:
    int32_t activeIndex() const noexcept;

    std::vector<WorkspaceItem> items_;
    std::string active_id_;
    int32_t hovered_idx_{-1};
    float indicator_slot_{0.0f};
    uint64_t indicator_anim_id_{0};
};

// ============================================================================
// W4: WindowControls (Min / Max-Restore / Close — Win11 HTMAXBUTTON Snap Compatible)
// ============================================================================
class WindowControls : public Control {
public:
    explicit WindowControls(ApplicationContext* ctx = nullptr);

    void setShowMinimize(bool v) noexcept { show_min_ = v; markVisualDirty(); }
    void setShowMaximize(bool v) noexcept { show_max_ = v; markVisualDirty(); }
    void setMaximized(bool v) noexcept { maximized_ = v; markVisualDirty(); }
    void setWindowActive(bool v) noexcept { window_active_ = v; markVisualDirty(); }
    void setExternalMaxHover(bool v) noexcept { external_max_hover_ = v; markVisualDirty(); }

    /// Exact logical rect of the Maximize button (for Win32 WM_NCHITTEST -> HTMAXBUTTON Snap Layouts!).
    [[nodiscard]] RectF maximizeButtonRect() const noexcept;
    [[nodiscard]] RectF minimizeButtonRect() const noexcept;
    [[nodiscard]] RectF closeButtonRect() const noexcept;

    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<> onMinimizeClick;
    Signal<> onMaximizeRestoreClick;
    Signal<> onCloseClick;

private:
    bool show_min_{true};
    bool show_max_{true};
    bool maximized_{false};
    bool window_active_{true};
    bool external_max_hover_{false};
    int hovered_btn_{-1}; // 0=min, 1=max, 2=close
};

// ============================================================================
// W2: TitleBar (44dp Sober Standard — Lowercase Jost, NO App Icon, NO Theme/Scale Pills!)
// ============================================================================
class TitleBar : public Widget {
public:
    explicit TitleBar(ApplicationContext* ctx = nullptr, bool compact_dialog = false);

    void setTitle(std::string lowercase_title) { title_ = std::move(lowercase_title); markVisualDirty(); }
    [[nodiscard]] const std::string& title() const noexcept { return title_; }
    void setBrandClickable(bool clickable) noexcept { brand_clickable_ = clickable; markVisualDirty(); }
    [[nodiscard]] bool brandClickable() const noexcept { return brand_clickable_; }
    [[nodiscard]] RectF brandRect() const noexcept;

    void setDirtyIndicator(bool d) noexcept { dirty_ = d; markVisualDirty(); }
    void setWindowActive(bool a) noexcept {
        window_active_ = a;
        if (controls_) controls_->setWindowActive(a);
        markVisualDirty();
    }

    struct TrailingAction {
        std::string id;
        std::string icon_name;
        std::string tooltip;
    };

    void setMenuLabels(std::vector<std::string> labels) { menu_labels_ = std::move(labels); markVisualDirty(); }
    [[nodiscard]] const std::vector<std::string>& menuLabels() const noexcept { return menu_labels_; }
    void setActiveMenuIndex(int32_t idx) noexcept { active_menu_idx_ = idx; markVisualDirty(); }
    [[nodiscard]] int32_t activeMenuIndex() const noexcept { return active_menu_idx_; }
    [[nodiscard]] RectF menuItemRect(size_t idx) const;
    [[nodiscard]] int32_t hitMenuIndex(Vec2F point) const;
    void setTrailingActions(std::vector<TrailingAction> actions) { trailing_actions_ = std::move(actions); markVisualDirty(); }
    void addTrailingAction(std::string id, std::string icon_name, std::string tooltip = {}) {
        trailing_actions_.push_back({std::move(id), std::move(icon_name), std::move(tooltip)});
        markVisualDirty();
    }
    [[nodiscard]] const std::vector<TrailingAction>& trailingActions() const noexcept { return trailing_actions_; }
    [[nodiscard]] WorkspaceSwitcher* workspaceSwitcher() const noexcept { return switcher_; }
    [[nodiscard]] WindowControls* windowControls() const noexcept { return controls_; }

    /// Returns true if point lies in the draggable caption region (not over brand, menus, tabs, actions, or buttons).
    [[nodiscard]] bool isPointInDragRegion(Vec2F point) const noexcept;
    [[nodiscard]] std::string tooltipForPoint(Vec2F pos) const override;

    void onPointerEvent(PointerEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

    Signal<> onBrandClick;
    Signal<size_t, std::string_view> onMenuClick;
    Signal<size_t, std::string_view> onMenuHover;
    Signal<std::string_view> onActionClick;
    Signal<> onDoubleClickDragArea;

private:
    std::vector<RectF> computeMenuRects() const;
    std::vector<RectF> computeTrailingActionRects() const;
    float brandEndX() const noexcept;

    std::string title_;
    bool compact_{false};
    bool brand_clickable_{true};
    bool brand_hovered_{false};
    bool dirty_{false};
    bool window_active_{true};
    std::vector<std::string> menu_labels_;
    int32_t hovered_menu_idx_{-1};
    int32_t active_menu_idx_{-1};
    std::vector<TrailingAction> trailing_actions_;
    int32_t hovered_action_idx_{-1};
    WorkspaceSwitcher* switcher_{nullptr};
    WindowControls* controls_{nullptr};
};

// ============================================================================
// W1: Window (Multi-Window OS Surface + HiDPI + Custom Borderless Chrome)
// ============================================================================
struct WindowDesc {
    std::string title{"gauderio app"};
    Vec2I size{1280, 800};
    Vec2I min_size{640, 420};
    WindowChromeMode chrome_mode{WindowChromeMode::CustomStandard};
    bool resizable{true};
    bool transparent{false};
    bool always_on_top{false};
    bool start_hidden{false};
    bool headless_offscreen{false}; // For tests & CI without OS window
    void* external_parent_handle{nullptr}; // For EmbeddedPlugin mode
};

class Window {
public:
    Window(ApplicationContext* ctx, const WindowDesc& desc);
    virtual ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    [[nodiscard]] uint32_t sdlWindowId() const noexcept { return sdl_window_id_; }
    [[nodiscard]] SDL_Window* sdlWindow() const noexcept { return sdl_window_; }
    [[nodiscard]] void* nativeHandle() const noexcept;
    [[nodiscard]] SurfaceHandle renderSurface() const noexcept { return surface_; }

    [[nodiscard]] Widget* rootWidget() const noexcept { return root_.get(); }
    [[nodiscard]] TitleBar* titleBar() const noexcept { return title_bar_; }
    [[nodiscard]] Widget* contentHost() const noexcept { return content_host_; }

    [[nodiscard]] Vec2I logicalSize() const noexcept { return logical_size_; }
    [[nodiscard]] Vec2I pixelSize() const noexcept { return pixel_size_; }
    [[nodiscard]] float effectiveDpiScale() const noexcept;
    [[nodiscard]] Vec2F sdlPointToLogical(float sx, float sy) const noexcept;
    void syncLogicalSizeFromSurface();
    [[nodiscard]] bool isOpen() const noexcept { return open_; }
    [[nodiscard]] bool isFocused() const noexcept { return focused_; }
    [[nodiscard]] bool isMaximized() const noexcept { return maximized_; }
    [[nodiscard]] WindowChromeMode chromeMode() const noexcept { return desc_.chrome_mode; }

    void show();
    void hide();
    void minimize();
    void toggleMaximize();
    virtual void requestClose();
    virtual void forceClose();

    void setOpacity(float opacity);
    [[nodiscard]] float opacity() const noexcept { return opacity_; }

    void handleResize(int32_t logical_w, int32_t logical_h, float os_dpi_scale);
    void handleFocus(bool focused);
    void handleMaximizedChanged(bool maximized);
    [[nodiscard]] bool isResizable() const noexcept { return desc_.resizable; }
    void updateHoverTooltip(Vec2F pos, bool reset_timer = false);
    void hideHoverTooltip();
    void tickTooltip(float dt_ms);
    [[nodiscard]] bool hasPendingTooltip() const noexcept { return hover_tip_active_ && !hover_tip_visible_; }

    /// Performs Yoga layout + DrawList generation + IRenderer submit.
    virtual FrameStats renderFrame(IRenderer& renderer, const ThemeTokens& theme,
                                   bool debug_yoga_overlay = false);

    [[nodiscard]] FocusManager& focusManager() noexcept { return focus_; }
    [[nodiscard]] EventRouter& eventRouter() noexcept { return router_; }
    [[nodiscard]] const FrameStats& lastFrameStats() const noexcept { return last_stats_; }
    [[nodiscard]] const DrawList& lastDrawList() const noexcept { return draw_list_; }

    void requestRepaint() noexcept { needs_repaint_ = true; }
    [[nodiscard]] bool needsRepaint() const noexcept { return needs_repaint_; }

    Signal<bool&> onBeforeClose;
    Signal<bool> onFocusChanged;
    Signal<Vec2I> onResized;
    Signal<const std::vector<std::string>&> onFilesDropped;

protected:
    ApplicationContext* ctx_{nullptr};
    WindowDesc desc_{};
    SDL_Window* sdl_window_{nullptr};
    uint32_t sdl_window_id_{0};
    SurfaceHandle surface_{0};
    Vec2I logical_size_{1280, 800};
    Vec2I pixel_size_{1280, 800};
    float os_dpi_scale_{1.0f};
    bool open_{true};
    bool focused_{true};
    bool maximized_{false};
    bool needs_repaint_{true};
    float opacity_{1.0f};

    WidgetPtr root_;
    TitleBar* title_bar_{nullptr};
    Widget* content_host_{nullptr};
    FocusManager focus_;
    EventRouter router_;
    DrawList draw_list_;
    FrameStats last_stats_{};

    Vec2F hover_tip_pos_{};
    std::string hover_tip_text_;
    float hover_tip_elapsed_ms_{0.0f};
    bool hover_tip_active_{false};
    bool hover_tip_visible_{false};
};

// ============================================================================
// W5: DialogWindow (OS-Level Dialog with Custom 36dp Compact Chrome)
// ============================================================================
struct DialogWindowDesc {
    std::string title{"dialog"};
    Vec2I size{468, 340};
    WindowModality modality{WindowModality::ParentModal};
    bool resizable{false};
    bool close_on_escape{true};
    bool headless_offscreen{false};
};

class DialogWindow : public Window {
public:
    DialogWindow(ApplicationContext* ctx, const DialogWindowDesc& desc);
    void finish(DialogResult result);

    Signal<DialogResult> onResult;

private:
    DialogWindowDesc dialog_desc_{};
};

// ============================================================================
// W6: SplashWindow (100% SDF Rounded + Transparent + Blur + Procedural GPU Shader!)
// ============================================================================
struct SplashWindowDesc {
    std::string app_name{"decent sampler editor"};
    std::string subtitle{"instrument authoring studio"};
    std::string version_text{"v2.0.0"};
    std::string engine_tag{"gauderio ui kit • C++20"};
    bool transparent_bg{true};
    SplashBlurMode blur_mode{SplashBlurMode::OsDesktopBackdrop};
    SplashBackdropPattern backdrop_pattern{SplashBackdropPattern::AutoByAccentHue};
    float backdrop_motion_speed{1.0f};
    Vec2I size{548, 304};
    float show_delay_ms{0.0f};
    bool show_progress_bar{true};
    bool show_percentage{true};
    bool allow_cancel{false};
    bool headless_offscreen{false};
    std::string initial_status{};
    std::optional<std::string> module_prefix{std::nullopt};
    float fade_out_duration_ms{180.0f};
    std::optional<std::string> module_tag{std::nullopt};
};

class SplashWindow : public Window {
public:
    SplashWindow(ApplicationContext* ctx, const SplashWindowDesc& desc);
    ~SplashWindow() override;

    /// Thread-safe: callable from Main Thread or any TaskPool worker!
    void postProgress(float fraction_0_to_1, std::string status_text, std::string module_tag = {});
    void setModuleTag(std::string module_tag);
    void setError(std::string error_msg);
    void finishAndClose(bool fade_out = true);
    void requestClose() override;
    void forceClose() override;

    void tickAnimation(float dt_sec, bool reduced_motion);
    [[nodiscard]] bool isAnimatingBackdrop(bool reduced_motion) const noexcept {
        return open_ && !reduced_motion && splash_desc_.backdrop_pattern != SplashBackdropPattern::None;
    }
    FrameStats renderFrame(IRenderer& renderer, const ThemeTokens& theme,
                           bool debug_yoga_overlay = false) override;

    [[nodiscard]] float progress() const noexcept { return progress_; }
    [[nodiscard]] const std::string& statusText() const noexcept { return status_text_; }
    [[nodiscard]] bool hasError() const noexcept { return error_state_; }
    [[nodiscard]] bool isFadingOut() const noexcept { return fading_out_; }
    [[nodiscard]] std::string formattedModuleLabel() const;
    [[nodiscard]] std::shared_ptr<std::atomic<bool>> aliveToken() const noexcept { return alive_token_; }

    Signal<> onShown;
    Signal<> onFinished;
    Signal<> onCancelRequested;

private:
    friend class AppWindowShell;
    void applyProgress(float fraction_0_to_1, std::string status_text, std::string module_tag);

    SplashWindowDesc splash_desc_{};
    float progress_{0.0f};
    float display_progress_{0.0f};
    bool has_ticked_{false};
    std::string status_text_{};
    std::string module_tag_{"guik_core"};
    bool error_state_{false};
    float shader_time_sec_{1.8f}; // Starts at an attractive hero-frame phase!
    std::thread::id owner_thread_id_{};
    std::shared_ptr<std::atomic<bool>> alive_token_;
    uint64_t fade_anim_id_{0};
    bool fading_out_{false};
    bool finished_emitted_{false};
};

// ============================================================================
// WindowManager (Multi-Window Lifecycle + Shared IRenderer Surface Registry)
// ============================================================================
class WindowManager {
public:
    explicit WindowManager(ApplicationContext* ctx) : ctx_(ctx) {}
    ~WindowManager();

    Window* createWindow(const WindowDesc& desc);
    DialogWindow* createDialog(const DialogWindowDesc& desc);
    SplashWindow* createSplash(const SplashWindowDesc& desc);

    [[nodiscard]] Window* findBySdlId(uint32_t sdl_id) const noexcept;
    [[nodiscard]] const std::vector<std::unique_ptr<Window>>& windows() const noexcept { return windows_; }
    void pruneClosedWindows();
    void requestRepaintAll() noexcept;

private:
    ApplicationContext* ctx_{nullptr};
    std::vector<std::unique_ptr<Window>> windows_;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
