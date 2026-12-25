#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "guik/core/a11y/accessibility_bridge.hpp"
#include "guik/core/animation.hpp"
#include "guik/core/command_undo.hpp"
#include "guik/core/i18n.hpp"
#include "guik/core/irenderer.hpp"
#include "guik/core/task_pool.hpp"
#include "guik/core/theme_tokens.hpp"
#include "guik/core/weak_ref.hpp"
#include "guik/core/window/window_components.hpp"

namespace gauderio::ui {

struct ApplicationConfig {
    ThemePreset initial_theme{ThemePreset::DarkStudio};
    std::optional<Color> accent_color = std::nullopt;
    std::string locale{"pt-BR"};
    bool headless{false};
    size_t task_pool_workers{0};
};

/// Fully instantiable Gauderio UI Kit runtime context — ZERO global singletons!
/// Supports standalone multi-window apps AND multiple independent EmbeddedPlugin UI instances.
class ApplicationContext {
public:
    using Config = ApplicationConfig;

    explicit ApplicationContext(const Config& cfg = {});
    ~ApplicationContext();

    ApplicationContext(const ApplicationContext&) = delete;
    ApplicationContext& operator=(const ApplicationContext&) = delete;

    void setRenderer(std::unique_ptr<IRenderer> renderer);
    [[nodiscard]] IRenderer* renderer() const noexcept { return renderer_.get(); }
    [[nodiscard]] const Config& config() const noexcept { return cfg_; }

    [[nodiscard]] ThemeManager& theme() noexcept { return theme_; }
    [[nodiscard]] const ThemeTokens& tokens() const noexcept { return theme_.current(); }
    [[nodiscard]] AnimationEngine& animations() noexcept { return animations_; }
    [[nodiscard]] std::shared_ptr<WidgetRegistry> registry() const noexcept { return registry_; }
    [[nodiscard]] MainThreadExecutor& mainExecutor() noexcept { return main_executor_; }
    [[nodiscard]] TaskPool& taskPool() noexcept { return task_pool_; }
    [[nodiscard]] UndoStack& undoStack() noexcept { return undo_; }
    [[nodiscard]] ShortcutManager& shortcuts() noexcept { return shortcuts_; }
    [[nodiscard]] StringTable& i18n() noexcept { return i18n_; }
    [[nodiscard]] AccessibilityBridge& a11y() noexcept { return a11y_; }
    [[nodiscard]] WindowManager& windows() noexcept { return windows_; }

    void post(std::function<void()> fn) { main_executor_.post(std::move(fn)); }
    [[nodiscard]] std::shared_ptr<std::atomic<bool>> aliveToken() const noexcept { return alive_; }

    /// Armed-Poll realtime watch management (20 Hz atomic poll -> 60 FPS VSync -> Sleeping <0.1% CPU).
    uint64_t registerRealtimeWatch(std::function<bool()> is_active_fn);
    void setRealtimeWatchArmed(uint64_t watch_id, bool armed);
    void unregisterRealtimeWatch(uint64_t watch_id);

    [[nodiscard]] LoopPowerState computePowerState() const noexcept;
    [[nodiscard]] LoopPowerState lastPowerState() const noexcept { return power_state_; }

    void toggleYogaDebugOverlay() noexcept { debug_yoga_overlay_ = !debug_yoga_overlay_; windows_.requestRepaintAll(); }
    [[nodiscard]] bool yogaDebugOverlay() const noexcept { return debug_yoga_overlay_; }

    /// Runs a single iteration of event processing + animations + rendering (also used by EmbeddedPlugin!).
    void pumpOnce(float dt_ms);

    /// Blocking desktop event loop with hybrid Sleeping / ArmedSilent / ActiveVSync power scheduler.
    int run();
    void quit() noexcept { running_ = false; }

private:
    void processSdlEvents(int32_t wait_timeout_ms);

    Config cfg_{};
    bool sdl_initialized_{false};
    bool running_{false};
    bool debug_yoga_overlay_{false};
    uint32_t wakeup_event_type_{0};
    LoopPowerState power_state_{LoopPowerState::Sleeping};

    ThemeManager theme_;
    AnimationEngine animations_;
    std::shared_ptr<WidgetRegistry> registry_;
    MainThreadExecutor main_executor_;
    TaskPool task_pool_;
    UndoStack undo_;
    ShortcutManager shortcuts_;
    StringTable i18n_;
    AccessibilityBridge a11y_;
    WindowManager windows_;
    std::unique_ptr<IRenderer> renderer_;

    std::vector<RealtimeWatch> realtime_watches_;
    uint64_t next_watch_id_{0};
    std::vector<std::string> pending_drop_paths_;
    uint32_t pending_drop_window_id_{0};
    Vec2F pending_drop_pos_{};
    std::shared_ptr<std::atomic<bool>> alive_{std::make_shared<std::atomic<bool>>(true)};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
