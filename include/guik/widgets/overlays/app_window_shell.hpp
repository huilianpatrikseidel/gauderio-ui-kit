#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "guik/core/application.hpp"
#include "guik/core/signal.hpp"
#include "guik/platform/update_manager.hpp"
#include "guik/platform/win32_chrome.hpp"
#include "guik/widgets/overlays/overlay_widgets.hpp"
#include "guik/widgets/overlays/update_dialog.hpp"

namespace gauderio::ui {

struct AsyncBootDesc {
    SplashWindowDesc splash{};
    bool fade_out_on_success{true};
    bool close_splash_on_error{false};
    std::function<std::optional<std::string>(
        const CancellationToken& cancel,
        std::function<void(float fraction_0_to_1, std::string status_text, std::string module_tag)> report)>
        background_init;
    std::function<void()> on_ready;
    std::function<void(const std::string& error_msg, SplashWindow* splash)> on_error;
    std::function<void()> on_cancelled;
};

class AsyncBootHandle {
public:
    AsyncBootHandle() = default;

    void cancel();
    [[nodiscard]] bool isCancelled() const noexcept;
    [[nodiscard]] bool isFinished() const noexcept;
    [[nodiscard]] SplashWindow* splash() const noexcept;

private:
    friend class AppWindowShell;
    struct State {
        TaskHandle task;
        SplashWindow* splash{nullptr};
        std::shared_ptr<std::atomic<bool>> splash_alive;
        std::atomic<bool> cancelled{false};
        std::atomic<bool> finished{false};
    };
    explicit AsyncBootHandle(std::shared_ptr<State> state) : state_(std::move(state)) {}
    std::shared_ptr<State> state_;
};

/// High-level standard desktop shell controller for any Gauderio UI Kit main window.
/// Centralizes OS chrome attachment, automatic dark-frame syncing on theme morphs,
/// clickable TitleBar brand -> built-in splash-aesthetic AboutDialog, hover-switching
/// TitleBar DropdownMenu bar, Settings trailing gear action, and taskbar progress so
/// applications never duplicate platform or chrome boilerplate.
class AppWindowShell {
public:
    using MenuBuilder = std::function<std::vector<MenuItem>(size_t menu_index)>;

    AppWindowShell(ApplicationContext& app, Window* window, bool headless = false);
    ~AppWindowShell();

    /// Standard non-blocking async boot flow: creates SplashWindow, runs background_init on
    /// app.taskPool(), marshals progress updates safely, calls on_ready on UI thread, and
    /// closes SplashWindow with optional fade-out (or displays error / handles cancellation).
    static AsyncBootHandle bootAsync(ApplicationContext& app, AsyncBootDesc desc);

    AppWindowShell(const AppWindowShell&) = delete;
    AppWindowShell& operator=(const AppWindowShell&) = delete;

    /// Configures (or updates, e.g. on locale change) the TitleBar menus and item builder.
    void setMenus(std::vector<std::string> labels, MenuBuilder builder);

    /// Configures (or updates) the built-in AboutDialog shown when clicking the TitleBar brand title.
    void setAboutInfo(AboutDialogDesc desc);

    /// Configures (or updates) the built-in UpdateManager + UpdateDialog for GitHub Releases self-updates.
    void setUpdateConfig(UpdateConfig cfg, UpdateDialogLabels labels = {});

    /// Checks for updates asynchronously; silent mode only prompts if a non-skipped update is found.
    void checkForUpdates(bool silent = false);

    /// Configures (or updates) the TitleBar Settings gear trailing button.
    void setSettingsAction(std::string tooltip, std::function<void()> on_click);

    /// Updates OS taskbar progress (Win32 ITaskbarList3; no-op in headless or non-Windows).
    void setTaskbarProgress(TaskbarProgressState state, uint64_t done = 0, uint64_t total = 0);

    void openMenu(size_t menu_index, bool cross_switch = false);
    void closeMenu();
    void openAbout();
    void closeAbout();

    [[nodiscard]] Window* window() const noexcept { return win_; }
    [[nodiscard]] DropdownMenu* topMenu() const noexcept { return top_menu_; }
    [[nodiscard]] AboutDialog* aboutDialog() const noexcept { return about_dlg_; }
    [[nodiscard]] UpdateManager* updateManager() noexcept { return update_mgr_.get(); }
    [[nodiscard]] UpdateDialog* updateDialog() const noexcept { return update_dlg_; }
    [[nodiscard]] int32_t activeMenuIndex() const noexcept { return active_menu_idx_; }

private:
    ApplicationContext& app_;
    Window* win_{nullptr};
    WeakRef<Widget> root_weak_;
    bool headless_{false};
    bool chrome_attached_{false};
    bool last_dark_frame_{true};
    bool has_about_info_{false};
    bool last_check_silent_{false};

    DropdownMenu* top_menu_{nullptr};
    AboutDialog* about_dlg_{nullptr};
    std::shared_ptr<UpdateManager> update_mgr_;
    UpdateDialog* update_dlg_{nullptr};
    WeakRef<Widget> top_menu_weak_;
    WeakRef<Widget> about_dlg_weak_;
    WeakRef<Widget> update_dlg_weak_;
    MenuBuilder menu_builder_;
    std::function<void()> settings_cb_;
    int32_t active_menu_idx_{-1};
    int32_t last_closed_menu_idx_{-1};

    std::vector<ScopedConnection> connections_;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
