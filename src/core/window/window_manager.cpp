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
// WindowManager
// ============================================================================
WindowManager::~WindowManager() {
    windows_.clear();
}

Window* WindowManager::createWindow(const WindowDesc& desc) {
    auto w = std::make_unique<Window>(ctx_, desc);
    Window* raw = w.get();
    windows_.push_back(std::move(w));
    return raw;
}

DialogWindow* WindowManager::createDialog(const DialogWindowDesc& desc) {
    auto w = std::make_unique<DialogWindow>(ctx_, desc);
    DialogWindow* raw = w.get();
    windows_.push_back(std::move(w));
    return raw;
}

SplashWindow* WindowManager::createSplash(const SplashWindowDesc& desc) {
    auto w = std::make_unique<SplashWindow>(ctx_, desc);
    SplashWindow* raw = w.get();
    windows_.push_back(std::move(w));
    return raw;
}

Window* WindowManager::findBySdlId(uint32_t sdl_id) const noexcept {
    for (const auto& w : windows_) {
        if (w && w->sdlWindowId() == sdl_id) return w.get();
    }
    return nullptr;
}

void WindowManager::pruneClosedWindows() {
    windows_.erase(std::remove_if(windows_.begin(), windows_.end(),
                                  [](const std::unique_ptr<Window>& w) { return !w || !w->isOpen(); }),
                   windows_.end());
}

void WindowManager::requestRepaintAll() noexcept {
    for (auto& w : windows_) {
        if (w) w->requestRepaint();
    }
}

} // namespace gauderio::ui
