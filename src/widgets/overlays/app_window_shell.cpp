#include "guik/widgets/overlays/app_window_shell.hpp"

namespace gauderio::ui {

AppWindowShell::AppWindowShell(ApplicationContext& app, Window* window, bool headless)
    : app_(app), win_(window), headless_(headless), last_dark_frame_(app.tokens().is_dark) {
    if (!win_ || !win_->rootWidget()) return;
    root_weak_ = win_->rootWidget()->weakSelf();

    if (!headless_) {
        Win32WindowChrome::attach(win_);
        chrome_attached_ = true;
        Win32WindowChrome::setDarkFrame(win_, last_dark_frame_);
    }

    // Automatically keep native OS dark window frame synchronized across theme morphs.
    {
        auto id = app_.theme().onThemeChanged.connect([this](const ThemeTokens& tokens) {
            if (!headless_ && win_ && root_weak_.get() && tokens.is_dark != last_dark_frame_) {
                last_dark_frame_ = tokens.is_dark;
                Win32WindowChrome::setDarkFrame(win_, last_dark_frame_);
            }
        });
        connections_.emplace_back([this, id]() { app_.theme().onThemeChanged.disconnect(id); });
    }

    top_menu_ = win_->rootWidget()->emplaceChild<DropdownMenu>(&app_);
    about_dlg_ = win_->rootWidget()->emplaceChild<AboutDialog>(&app_);
    if (top_menu_) top_menu_weak_ = top_menu_->weakSelf();
    if (about_dlg_) about_dlg_weak_ = about_dlg_->weakSelf();

    if (auto* tb = win_->titleBar()) {
        auto tb_weak = tb->weakSelf();
        {
            auto id = tb->onBrandClick.connect([this]() {
                if (has_about_info_) {
                    openAbout();
                }
            });
            connections_.emplace_back([tb_weak, id]() {
                if (auto* w = static_cast<TitleBar*>(tb_weak.get())) w->onBrandClick.disconnect(id);
            });
        }

        {
            auto id = tb->onMenuClick.connect([this](size_t idx, std::string_view) {
                if (top_menu_ && top_menu_->isOpen() && active_menu_idx_ == static_cast<int32_t>(idx)) {
                    closeMenu();
                    return;
                }
                openMenu(idx, /*cross_switch=*/false);
            });
            connections_.emplace_back([tb_weak, id]() {
                if (auto* w = static_cast<TitleBar*>(tb_weak.get())) w->onMenuClick.disconnect(id);
            });
        }

        {
            auto id = tb->onActionClick.connect([this](std::string_view action_id) {
                if (action_id == "settings" && settings_cb_) {
                    closeMenu();
                    settings_cb_();
                }
            });
            connections_.emplace_back([tb_weak, id]() {
                if (auto* w = static_cast<TitleBar*>(tb_weak.get())) w->onActionClick.disconnect(id);
            });
        }
    }

    if (top_menu_) {
        auto menu_weak = top_menu_->weakSelf();
        {
            auto id = top_menu_->onOpenChanged.connect([this](bool opened) {
                if (!opened) {
                    last_closed_menu_idx_ = active_menu_idx_;
                    active_menu_idx_ = -1;
                    if (win_ && root_weak_.get() && win_->titleBar()) {
                        win_->titleBar()->setActiveMenuIndex(-1);
                    }
                }
            });
            connections_.emplace_back([menu_weak, id]() {
                if (auto* m = static_cast<DropdownMenu*>(menu_weak.get())) m->onOpenChanged.disconnect(id);
            });
        }

        {
            auto id = top_menu_->onOutsideMove.connect([this](Vec2F pos) {
                if (!top_menu_ || !top_menu_->isOpen() || !win_ || !root_weak_.get() || !win_->titleBar()) return;
                const int32_t hit = win_->titleBar()->hitMenuIndex(pos);
                if (hit >= 0 && hit != active_menu_idx_) {
                    openMenu(static_cast<size_t>(hit), /*cross_switch=*/true);
                }
            });
            connections_.emplace_back([menu_weak, id]() {
                if (auto* m = static_cast<DropdownMenu*>(menu_weak.get())) m->onOutsideMove.disconnect(id);
            });
        }

        {
            auto id = top_menu_->onOutsideClick.connect([this](Vec2F pos) {
                if (!win_ || !root_weak_.get() || !win_->titleBar()) return;
                auto* tb = win_->titleBar();
                const int32_t hit = tb->hitMenuIndex(pos);
                if (hit >= 0 && hit != last_closed_menu_idx_) {
                    openMenu(static_cast<size_t>(hit), /*cross_switch=*/true);
                    return;
                }
                if (has_about_info_ && tb->brandClickable() && tb->brandRect().contains(pos)) {
                    openAbout();
                }
            });
            connections_.emplace_back([menu_weak, id]() {
                if (auto* m = static_cast<DropdownMenu*>(menu_weak.get())) m->onOutsideClick.disconnect(id);
            });
        }
    }
}

AppWindowShell::~AppWindowShell() {
    connections_.clear();
    if (update_mgr_) {
        update_mgr_->cancelActiveTask();
    }
    if (chrome_attached_ && win_ && root_weak_.get()) {
        Win32WindowChrome::detach(win_);
        chrome_attached_ = false;
    }
}

void AppWindowShell::setMenus(std::vector<std::string> labels, MenuBuilder builder) {
    menu_builder_ = std::move(builder);
    if (win_ && root_weak_.get() && win_->titleBar()) {
        win_->titleBar()->setMenuLabels(std::move(labels));
    }
}

void AppWindowShell::setAboutInfo(AboutDialogDesc desc) {
    has_about_info_ = true;
    if (auto* dlg = static_cast<AboutDialog*>(about_dlg_weak_.get())) {
        dlg->setInfo(std::move(desc));
    }
    if (win_ && root_weak_.get() && win_->titleBar()) {
        win_->titleBar()->setBrandClickable(true);
    }
}

void AppWindowShell::setUpdateConfig(UpdateConfig cfg, UpdateDialogLabels labels) {
    if (!root_weak_.get() || !win_) return;
    if (!update_mgr_) {
        update_mgr_ = std::make_shared<UpdateManager>(app_);
        auto id = update_mgr_->onUpdateAvailable.connect([this](const UpdateManifest&) {
            if (!root_weak_.get() || !win_) return;
            auto* ud = static_cast<UpdateDialog*>(update_dlg_weak_.get());
            if (ud && last_check_silent_ && !ud->isOpen()) {
                closeMenu();
                ud->open();
                win_->requestRepaint();
            }
        });
        std::weak_ptr<UpdateManager> mgr_weak = update_mgr_;
        connections_.emplace_back([mgr_weak, id]() {
            if (auto m = mgr_weak.lock()) m->onUpdateAvailable.disconnect(id);
        });
    }
    update_mgr_->setConfig(std::move(cfg));

    if (!update_dlg_weak_.get() && win_->rootWidget()) {
        update_dlg_ = win_->rootWidget()->emplaceChild<UpdateDialog>(update_mgr_, &app_);
        if (update_dlg_) update_dlg_weak_ = update_dlg_->weakSelf();
    }
    if (auto* ud = static_cast<UpdateDialog*>(update_dlg_weak_.get())) {
        ud->setLabels(std::move(labels));
    }
}

void AppWindowShell::checkForUpdates(bool silent) {
    if (!update_mgr_) return;
    last_check_silent_ = silent;
    if (!silent && root_weak_.get() && win_) {
        if (auto* ud = static_cast<UpdateDialog*>(update_dlg_weak_.get())) {
            closeMenu();
            ud->open();
            win_->requestRepaint();
        }
    }
    update_mgr_->checkForUpdates(silent);
}

void AppWindowShell::setSettingsAction(std::string tooltip, std::function<void()> on_click) {
    settings_cb_ = std::move(on_click);
    if (!win_ || !root_weak_.get() || !win_->titleBar()) return;
    auto* tb = win_->titleBar();
    auto actions = tb->trailingActions();
    bool found = false;
    for (auto& a : actions) {
        if (a.id == "settings") {
            a.tooltip = tooltip;
            found = true;
            break;
        }
    }
    if (!found) {
        actions.push_back({"settings", "settings", std::move(tooltip)});
    }
    tb->setTrailingActions(std::move(actions));
}

void AppWindowShell::setTaskbarProgress(TaskbarProgressState state, uint64_t done, uint64_t total) {
    if (!headless_ && win_ && root_weak_.get()) {
        Win32WindowChrome::setTaskbarProgress(win_, state, done, total);
    }
}

void AppWindowShell::openMenu(size_t menu_index, bool cross_switch) {
    if (!root_weak_.get() || !win_ || !win_->titleBar() || !menu_builder_) return;
    auto* tm = static_cast<DropdownMenu*>(top_menu_weak_.get());
    if (!tm) return;
    auto* tb = win_->titleBar();
    if (menu_index >= tb->menuLabels().size()) return;
    auto items = menu_builder_(menu_index);
    if (items.empty()) return;

    active_menu_idx_ = static_cast<int32_t>(menu_index);
    tb->setActiveMenuIndex(active_menu_idx_);
    tm->setItems(std::move(items));
    const RectF anchor = tb->menuItemRect(menu_index);
    tm->openAt({anchor.x, anchor.bottom() + 4.0f}, 216.0f, cross_switch);
    win_->requestRepaint();
}

void AppWindowShell::closeMenu() {
    if (auto* tm = static_cast<DropdownMenu*>(top_menu_weak_.get()); tm && tm->isOpen()) {
        tm->close();
    }
    active_menu_idx_ = -1;
    if (win_ && root_weak_.get() && win_->titleBar()) {
        win_->titleBar()->setActiveMenuIndex(-1);
    }
}

void AppWindowShell::openAbout() {
    auto* dlg = static_cast<AboutDialog*>(about_dlg_weak_.get());
    if (!dlg || !has_about_info_ || !root_weak_.get()) return;
    closeMenu();
    dlg->open();
    if (win_) win_->requestRepaint();
}

void AppWindowShell::closeAbout() {
    if (auto* dlg = static_cast<AboutDialog*>(about_dlg_weak_.get()); dlg && dlg->isOpen()) {
        dlg->close();
    }
}

void AsyncBootHandle::cancel() {
    if (!state_) return;
    state_->cancelled.store(true, std::memory_order_release);
    state_->task.cancel();
}

bool AsyncBootHandle::isCancelled() const noexcept {
    return state_ && state_->cancelled.load(std::memory_order_acquire);
}

bool AsyncBootHandle::isFinished() const noexcept {
    return state_ && state_->finished.load(std::memory_order_acquire);
}

SplashWindow* AsyncBootHandle::splash() const noexcept {
    if (!state_ || !state_->splash_alive || !state_->splash_alive->load(std::memory_order_acquire)) {
        return nullptr;
    }
    return state_->splash;
}

AsyncBootHandle AppWindowShell::bootAsync(ApplicationContext& app, AsyncBootDesc desc) {
    desc.splash.headless_offscreen = desc.splash.headless_offscreen || app.config().headless;
    SplashWindow* splash = app.windows().createSplash(desc.splash);

    auto state = std::make_shared<AsyncBootHandle::State>();
    state->splash = splash;
    state->splash_alive = splash->aliveToken();

    splash->onCancelRequested.connect([state]() {
        if (!state->finished.load(std::memory_order_acquire)) {
            state->cancelled.store(true, std::memory_order_release);
            state->task.cancel();
        }
    });
    splash->onBeforeClose.connect([state](bool& /*allow*/) {
        if (!state->finished.load(std::memory_order_acquire)) {
            state->cancelled.store(true, std::memory_order_release);
            state->task.cancel();
        }
    });

    auto splash_alive = state->splash_alive;
    if (!desc.background_init) {
        app.post([state, splash, splash_alive,
                  fade_out = desc.fade_out_on_success,
                  on_ready = std::move(desc.on_ready),
                  on_cancelled = std::move(desc.on_cancelled)]() mutable {
            state->finished.store(true, std::memory_order_release);
            const bool is_alive = splash_alive && splash_alive->load(std::memory_order_acquire);
            if (state->cancelled.load(std::memory_order_acquire) || !is_alive) {
                state->cancelled.store(true, std::memory_order_release);
                if (is_alive) splash->finishAndClose(false);
                if (on_cancelled) on_cancelled();
                return;
            }
            if (on_ready) on_ready();
            if (splash_alive && splash_alive->load(std::memory_order_acquire)) {
                splash->finishAndClose(fade_out);
            }
        });
        return AsyncBootHandle(state);
    }

    auto err_slot = std::make_shared<std::optional<std::string>>();
    auto bg_init = std::move(desc.background_init);

    auto report = [&app, splash, splash_alive, state](float fraction, std::string status, std::string mod_tag) {
        if (state->cancelled.load(std::memory_order_acquire)) return;
        app.post([splash, splash_alive, state, fraction,
                  st = std::move(status), mod = std::move(mod_tag)]() mutable {
            if (state->cancelled.load(std::memory_order_acquire)) return;
            if (!splash_alive || !splash_alive->load(std::memory_order_acquire)) return;
            splash->applyProgress(fraction, std::move(st), std::move(mod));
        });
    };

    state->task = app.taskPool().submitTask(
        TaskPriority::High,
        "AppWindowShell::bootAsync",
        [bg_init = std::move(bg_init), report = std::move(report), err_slot, state, splash_alive](
            const CancellationToken& tok, std::function<void(TaskProgress)>) mutable {
            if (tok.isCancelled() || state->cancelled.load(std::memory_order_acquire)) return;
            try {
                *err_slot = bg_init(tok, report);
            } catch (const std::exception& e) {
                *err_slot = std::string(e.what());
            } catch (...) {
                *err_slot = std::string("Unknown initialization error");
            }
        },
        [state, splash, splash_alive, err_slot,
         fade_out = desc.fade_out_on_success,
         close_on_err = desc.close_splash_on_error,
         on_ready = std::move(desc.on_ready),
         on_error = std::move(desc.on_error),
         on_cancelled = std::move(desc.on_cancelled)]() mutable {
            state->finished.store(true, std::memory_order_release);
            const bool is_alive = splash_alive && splash_alive->load(std::memory_order_acquire);
            if (state->task.isCancelled() || state->cancelled.load(std::memory_order_acquire) || !is_alive) {
                state->cancelled.store(true, std::memory_order_release);
                if (is_alive) splash->finishAndClose(false);
                if (on_cancelled) on_cancelled();
                return;
            }
            if (err_slot->has_value()) {
                splash->setError(**err_slot);
                if (close_on_err) {
                    splash->finishAndClose(fade_out);
                }
                if (on_error) {
                    const bool still_alive = splash_alive && splash_alive->load(std::memory_order_acquire);
                    on_error(**err_slot, still_alive ? splash : nullptr);
                }
                return;
            }
            if (on_ready) on_ready();
            if (splash_alive && splash_alive->load(std::memory_order_acquire)) {
                splash->finishAndClose(fade_out);
            }
        });

    return AsyncBootHandle(state);
}

} // namespace gauderio::ui
