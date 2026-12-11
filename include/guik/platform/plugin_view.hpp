#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "guik/core/types.hpp"

namespace gauderio::ui {

class ApplicationContext;
class Window;

/// Platform-neutral native child view descriptor for hosting a guik UI inside an external host
/// (e.g., CLAP / VST3 / AU editor window) — 100% UI only, zero audio plugin protocol inside guik!
struct NativeWindowView {
    void* native_handle{nullptr}; // HWND (Win32) / NSView* (macOS) / X11 Window (Linux)
    Vec2I logical_size{800, 600};
    float dpi_scale{1.0f};
};

/// Helper wrapping EmbeddedPlugin mode (disables own TitleBar & SDL event loop, driven by host timer + Win32 child HWND).
class EmbeddedPluginHostBridge {
public:
    explicit EmbeddedPluginHostBridge(ApplicationContext& ctx);
    ~EmbeddedPluginHostBridge();

    EmbeddedPluginHostBridge(const EmbeddedPluginHostBridge&) = delete;
    EmbeddedPluginHostBridge& operator=(const EmbeddedPluginHostBridge&) = delete;

    Window* attachToHostView(const NativeWindowView& view);
    void notifyHostResize(int32_t logical_w, int32_t logical_h, float dpi_scale);
    void tickFromHostTimer(float dt_ms);
    void pumpHostEvents();
    void detach();

    /// Optional callback invoked on each host timer tick before pumpOnce() (for DAW automation sync).
    void setOnHostTimerTick(std::function<void(float dt_ms)> fn);

    [[nodiscard]] Window* embeddedWindow() const noexcept { return window_; }
    [[nodiscard]] void* childNativeHandle() const noexcept;
    [[nodiscard]] int nativeEventFd() const noexcept;

private:
    struct Impl;
    ApplicationContext& ctx_;
    Window* window_{nullptr};
    std::unique_ptr<Impl> impl_;
};

/// Cross-platform OS appearance & system extras query.
struct OsPlatformInfo {
    std::string os_name;
    bool prefers_dark_mode{true};
    bool prefers_reduced_motion{false};
    bool prefers_high_contrast{false};
};

[[nodiscard]] OsPlatformInfo queryOsPlatformInfo();

} // namespace gauderio::ui

namespace guik = gauderio::ui;
