#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/splash_card.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/core/window/window_components.hpp"
#include "guik_embedded_assets.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

// ============================================================================
// ApplicationContext (Instantiable, Zero Global Singletons, Hybrid Power Loop!)
// ============================================================================
ApplicationContext::ApplicationContext(const Config& cfg)
    : cfg_(cfg),
      theme_(cfg.initial_theme),
      registry_(std::make_shared<WidgetRegistry>()),
      task_pool_(main_executor_, cfg.task_pool_workers),
      windows_(this) {
    if (!cfg_.headless) {
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
            sdl_initialized_ = true;
#if !defined(_WIN32) && !defined(__APPLE__)
            SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
            SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
            SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
            SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
            SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
            SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
#endif
            const uint32_t reg_ev = SDL_RegisterEvents(1);
            wakeup_event_type_ = (reg_ev != 0) ? reg_ev : static_cast<uint32_t>(SDL_EVENT_USER);
            const uint32_t wake_type = wakeup_event_type_;
            main_executor_.setWakeupCallback([wake_type]() {
                SDL_Event ev{};
                ev.type = wake_type;
                SDL_PushEvent(&ev);
            });
        }
    }

    i18n_.setLocale(cfg.locale);
    const std::string locale_path = std::string(GUIK_ASSETS_DIR) + "/locales/" + cfg.locale + ".json";
    if (!i18n_.loadFromJsonFile(locale_path)) {
        const auto bytes = (cfg.locale.rfind("en", 0) == 0) ? embedded::localeEnUs() : embedded::localePtBr();
        i18n_.loadFromJsonString(std::string_view(
            reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    }

    if (cfg_.accent_color.has_value()) {
        theme_.setAccentColor(*cfg_.accent_color);
    }

    theme_.onThemeChanged.connect([this](const ThemeTokens& t) {
        animations_.setDecorativeFpsCap(t.motion.decorative_fps_cap);
        for (auto& w : windows_.windows()) {
            if (w) w->syncLogicalSizeFromSurface();
        }
        windows_.requestRepaintAll();
    });

    // Global F12 Yoga Debug Layout Overlay
    shortcuts_.bind({
        .command_id = "guik.debug.yoga_overlay",
        .label = "Toggle Yoga Layout Overlay",
        .chord = {SDL_SCANCODE_F12, KeyMod::None},
        .scope = ShortcutScope::Global,
        .handler = [this]() { toggleYogaDebugOverlay(); return true; },
    });
}

ApplicationContext::~ApplicationContext() {
    if (alive_) alive_->store(false, std::memory_order_release);
    task_pool_.shutdown();
    for (auto& w : windows_.windows()) {
        if (w) w->forceClose();
    }
    windows_.pruneClosedWindows();
    if (renderer_) {
        renderer_->shutdown();
        renderer_.reset();
    }
    if (sdl_initialized_) {
        SDL_Quit();
        sdl_initialized_ = false;
    }
}

void ApplicationContext::setRenderer(std::unique_ptr<IRenderer> renderer) {
    renderer_ = std::move(renderer);
    if (renderer_) renderer_->initialize();
}

uint64_t ApplicationContext::registerRealtimeWatch(std::function<bool()> is_active_fn) {
    const uint64_t id = ++next_watch_id_;
    realtime_watches_.push_back({id, std::move(is_active_fn), true});
    return id;
}

void ApplicationContext::setRealtimeWatchArmed(uint64_t watch_id, bool armed) {
    for (auto& w : realtime_watches_) {
        if (w.id == watch_id) { w.armed = armed; break; }
    }
}

void ApplicationContext::unregisterRealtimeWatch(uint64_t watch_id) {
    realtime_watches_.erase(std::remove_if(realtime_watches_.begin(), realtime_watches_.end(),
                                           [&](const RealtimeWatch& w) { return w.id == watch_id; }),
                            realtime_watches_.end());
}

LoopPowerState ApplicationContext::computePowerState() const noexcept {
    if (theme_.isMorphing() || animations_.hasActiveAnimations() || main_executor_.hasPending()) {
        return LoopPowerState::ActiveVSync;
    }
    bool any_armed = task_pool_.hasActiveTasks();
    for (const auto& w : realtime_watches_) {
        if (!w.armed) continue;
        any_armed = true;
        if (w.is_active_fn && w.is_active_fn()) {
            return LoopPowerState::ActiveVSync;
        }
    }
    for (const auto& win : windows_.windows()) {
        if (!win || !win->isOpen()) continue;
        if (win->needsRepaint()) {
            return LoopPowerState::ActiveVSync;
        }
        if (win->hasPendingTooltip()) {
            any_armed = true;
        }
        if (const auto* sp = dynamic_cast<const SplashWindow*>(win.get())) {
            if (sp->isAnimatingBackdrop()) {
                return LoopPowerState::ActiveVSync;
            }
        }
    }
    return any_armed ? LoopPowerState::ArmedSilent : LoopPowerState::Sleeping;
}

static KeyMod sdlModsToKeyMod(SDL_Keymod m) noexcept {
    KeyMod out = KeyMod::None;
    if (m & SDL_KMOD_SHIFT) out = out | KeyMod::Shift;
    if (m & SDL_KMOD_CTRL)  out = out | KeyMod::Ctrl;
    if (m & SDL_KMOD_ALT)   out = out | KeyMod::Alt;
    if (m & SDL_KMOD_GUI)   out = out | KeyMod::Super;
    return out;
}

void ApplicationContext::processSdlEvents(int32_t wait_timeout_ms) {
    if (!sdl_initialized_) return;
    SDL_Event ev{};
    bool got = false;
    if (wait_timeout_ms < 0) got = SDL_WaitEvent(&ev);
    else if (wait_timeout_ms > 0) got = SDL_WaitEventTimeout(&ev, wait_timeout_ms);
    else got = SDL_PollEvent(&ev);

    while (got) {
        switch (ev.type) {
            case SDL_EVENT_QUIT:
                running_ = false;
                break;
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                if (Window* w = windows_.findBySdlId(ev.window.windowID)) w->requestClose();
                break;
            case SDL_EVENT_WINDOW_RESIZED:
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
                if (Window* w = windows_.findBySdlId(ev.window.windowID)) {
                    int lw = 0, lh = 0;
                    SDL_GetWindowSize(w->sdlWindow(), &lw, &lh);
                    w->handleResize(lw, lh, SDL_GetWindowDisplayScale(w->sdlWindow()));
                }
                break;
            case SDL_EVENT_WINDOW_EXPOSED:
                if (Window* w = windows_.findBySdlId(ev.window.windowID)) w->requestRepaint();
                break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                if (Window* w = windows_.findBySdlId(ev.window.windowID)) w->handleFocus(true);
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                if (Window* w = windows_.findBySdlId(ev.window.windowID)) w->handleFocus(false);
                break;
            case SDL_EVENT_WINDOW_MAXIMIZED:
                if (Window* w = windows_.findBySdlId(ev.window.windowID)) w->handleMaximizedChanged(true);
                break;
            case SDL_EVENT_WINDOW_RESTORED:
                if (Window* w = windows_.findBySdlId(ev.window.windowID)) w->handleMaximizedChanged(false);
                break;
            case SDL_EVENT_MOUSE_MOTION:
                if (Window* w = windows_.findBySdlId(ev.motion.windowID)) {
                    PointerEvent pe{};
                    pe.kind = PointerEventKind::Move;
                    pe.pos = w->sdlPointToLogical(ev.motion.x, ev.motion.y);
                    const float sc = w->effectiveDpiScale();
                    pe.delta = {ev.motion.xrel / sc, ev.motion.yrel / sc};
                    pe.mods = sdlModsToKeyMod(SDL_GetModState());
                    const bool had_tip = w->hasPendingTooltip();
                    w->eventRouter().dispatchPointer(w->rootWidget(), pe);
                    w->updateHoverTooltip(pe.pos);
                    const bool root_dirty = w->rootWidget() && w->rootWidget()->isVisualDirty();
                    if (root_dirty || had_tip != w->hasPendingTooltip()) {
                        w->requestRepaint();
                    }
                }
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (Window* w = windows_.findBySdlId(ev.button.windowID)) {
                    w->hideHoverTooltip();
                    PointerEvent pe{};
                    pe.kind = (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) ? PointerEventKind::Down
                                                                        : PointerEventKind::Up;
                    pe.button = (ev.button.button == SDL_BUTTON_LEFT) ? PointerButton::Left
                                : (ev.button.button == SDL_BUTTON_RIGHT) ? PointerButton::Right
                                : PointerButton::Middle;
                    pe.pos = w->sdlPointToLogical(ev.button.x, ev.button.y);
                    pe.click_count = ev.button.clicks;
                    pe.mods = sdlModsToKeyMod(SDL_GetModState());
                    w->eventRouter().dispatchPointer(w->rootWidget(), pe);
                    w->requestRepaint();
                }
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                if (Window* w = windows_.findBySdlId(ev.wheel.windowID)) {
                    w->hideHoverTooltip();
                    float mx = 0.0f, my = 0.0f;
                    SDL_GetMouseState(&mx, &my);
                    WheelEvent we{};
                    we.pos = w->sdlPointToLogical(mx, my);
                    we.scroll_delta = {ev.wheel.x, ev.wheel.y};
                    we.mods = sdlModsToKeyMod(SDL_GetModState());
                    w->eventRouter().dispatchWheel(w->rootWidget(), we);
                    w->requestRepaint();
                }
                break;
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP:
                if (Window* w = windows_.findBySdlId(ev.key.windowID)) {
                    if (ev.type == SDL_EVENT_KEY_DOWN) w->hideHoverTooltip();
                    const KeyMod mods = sdlModsToKeyMod(ev.key.mod);
                    const bool pressed = (ev.type == SDL_EVENT_KEY_DOWN);
                    if (pressed && shortcuts_.dispatch(ev.key.scancode, mods,
                                                       w->focusManager().isTextInputFocused())) {
                        w->requestRepaint();
                        break;
                    }
                    KeyEvent ke{};
                    ke.pressed = pressed;
                    ke.repeat = ev.key.repeat;
                    ke.scancode = ev.key.scancode;
                    ke.keycode = ev.key.key;
                    ke.mods = mods;
                    w->eventRouter().dispatchKey(w->rootWidget(), ke);
                    if (pressed && !ke.handled && ev.key.scancode == SDL_SCANCODE_TAB) {
                        w->focusManager().moveFocus(w->rootWidget(), hasMod(mods, KeyMod::Shift));
                    }
                    if (w->focusManager().isTextInputFocused() && w->sdlWindow()) {
                        const RectF ime_r = w->focusManager().activeImeRect();
                        if (!ime_r.empty()) {
                            const float sc = w->effectiveDpiScale();
                            SDL_Rect sr{
                                static_cast<int>(std::lround(ime_r.x * sc)),
                                static_cast<int>(std::lround(ime_r.y * sc)),
                                std::max(1, static_cast<int>(std::lround(ime_r.w * sc))),
                                std::max(1, static_cast<int>(std::lround(ime_r.h * sc))),
                            };
                            SDL_SetTextInputArea(w->sdlWindow(), &sr, 0);
                        }
                    }
                    w->requestRepaint();
                }
                break;
            case SDL_EVENT_TEXT_EDITING:
                if (Window* w = windows_.findBySdlId(ev.edit.windowID)) {
                    ImeCompositionEvent ime{};
                    ime.preedit_utf8 = ev.edit.text ? ev.edit.text : "";
                    ime.cursor_start = ev.edit.start;
                    ime.selection_length = ev.edit.length;
                    ime.committed = false;
                    w->eventRouter().dispatchIme(ime);
                    if (w->sdlWindow()) {
                        const RectF ime_r = w->focusManager().activeImeRect();
                        if (!ime_r.empty()) {
                            const float sc = w->effectiveDpiScale();
                            SDL_Rect sr{
                                static_cast<int>(std::lround(ime_r.x * sc)),
                                static_cast<int>(std::lround(ime_r.y * sc)),
                                std::max(1, static_cast<int>(std::lround(ime_r.w * sc))),
                                std::max(1, static_cast<int>(std::lround(ime_r.h * sc))),
                            };
                            SDL_SetTextInputArea(w->sdlWindow(), &sr, ev.edit.start);
                        }
                    }
                    w->requestRepaint();
                }
                break;
            case SDL_EVENT_TEXT_INPUT:
                if (Window* w = windows_.findBySdlId(ev.text.windowID)) {
                    TextInputEvent te{};
                    te.utf8_text = ev.text.text ? ev.text.text : "";
                    w->eventRouter().dispatchTextInput(te);
                    w->requestRepaint();
                }
                break;
            case SDL_EVENT_DROP_BEGIN:
                pending_drop_paths_.clear();
                pending_drop_window_id_ = ev.drop.windowID;
                pending_drop_pos_ = {0.0f, 0.0f};
                break;
            case SDL_EVENT_DROP_POSITION:
                pending_drop_window_id_ = ev.drop.windowID;
                if (Window* w = windows_.findBySdlId(ev.drop.windowID)) {
                    pending_drop_pos_ = w->sdlPointToLogical(ev.drop.x, ev.drop.y);
                }
                break;
            case SDL_EVENT_DROP_FILE:
                if (ev.drop.data && ev.drop.data[0] != '\0') {
                    pending_drop_window_id_ = ev.drop.windowID;
                    pending_drop_paths_.emplace_back(ev.drop.data);
                }
                break;
            case SDL_EVENT_DROP_COMPLETE:
                if (!pending_drop_paths_.empty()) {
                    const uint32_t wid = ev.drop.windowID ? ev.drop.windowID : pending_drop_window_id_;
                    Window* w = windows_.findBySdlId(wid);
                    if (!w && !windows_.windows().empty()) w = windows_.windows().front().get();
                    if (w) {
                        FileDropEvent fde{};
                        fde.pos = pending_drop_pos_;
                        fde.paths = std::move(pending_drop_paths_);
                        w->eventRouter().dispatchFileDrop(w->rootWidget(), fde);
                        if (!fde.handled && !fde.paths.empty()) {
                            w->onFilesDropped.emit(fde.paths);
                        }
                        w->requestRepaint();
                    }
                    pending_drop_paths_.clear();
                }
                break;
            default:
                break;
        }
        got = SDL_PollEvent(&ev);
    }
}

void ApplicationContext::pumpOnce(float dt_ms) {
    main_executor_.drain();
    if (theme_.tickMorph(dt_ms)) {
        windows_.requestRepaintAll();
    }
    if (animations_.tick(dt_ms)) {
        windows_.requestRepaintAll();
    }
    for (auto& w : windows_.windows()) {
        if (!w || !w->isOpen()) continue;
        w->tickTooltip(dt_ms);
        if (auto* splash = dynamic_cast<SplashWindow*>(w.get())) {
            splash->tickAnimation(dt_ms * 0.001f);
        }
        if (w->needsRepaint() && renderer_) {
            w->renderFrame(*renderer_, tokens(), debug_yoga_overlay_);
        }
    }
    windows_.pruneClosedWindows();
}

int ApplicationContext::run() {
    running_ = true;
    auto prev_time = std::chrono::steady_clock::now();
    auto last_frame_time = prev_time;

    while (running_ && !windows_.windows().empty()) {
        power_state_ = computePowerState();
        const bool was_animating = (power_state_ == LoopPowerState::ActiveVSync);

        int32_t wait_ms = 0;
        if (power_state_ == LoopPowerState::Sleeping) {
            // Re-check main_executor_ immediately before blocking indefinitely to avoid
            // sleeping over a work item posted between computePowerState() and wait.
            wait_ms = main_executor_.hasPending() ? 0 : -1;
        } else if (power_state_ == LoopPowerState::ArmedSilent) {
            wait_ms = 50; // 20 Hz lightweight atomic poll — ZERO frames rendered while silent!
        } else {
            // Frame-budget pacing: if D3D11 VSync (Present(1,0)) already consumed ~16.6ms,
            // wait_ms becomes 0 (non-blocking poll -> true 60 FPS, zero double-wait!).
            // If Present returned early (virtualized GPU / occluded / 30 FPS decorative cap),
            // sleep only for the remaining budget so animations stay smooth at exact wall-clock speed.
            const bool decorative_only = !theme_.isMorphing() && animations_.hasOnlyDecorativeAnimations();
            const float target_ms = decorative_only ? 33.333f : 16.666f;
            const float since_frame_ms = std::chrono::duration<float, std::milli>(
                std::chrono::steady_clock::now() - last_frame_time).count();
            const float rem_ms = target_ms - since_frame_ms;
            wait_ms = (rem_ms >= 1.0f) ? static_cast<int32_t>(std::floor(rem_ms)) : 0;
        }

        processSdlEvents(wait_ms);
        const auto now = std::chrono::steady_clock::now();

        // Never charge idle Sleeping / ArmedSilent wait time (or synchronous click I/O) as dt_ms
        // for newly-triggered animations: render the true t=0 frame first and measure dt from here!
        float dt_ms = 0.0f;
        if (was_animating) {
            dt_ms = std::clamp(
                std::chrono::duration<float, std::milli>(now - prev_time).count(), 0.0f, 50.0f);
        }
        prev_time = now;
        last_frame_time = now;

        pumpOnce(dt_ms);
    }
    return 0;
}

} // namespace gauderio::ui
