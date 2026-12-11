#pragma once

#include <cstdint>

namespace gauderio::ui {

class Window;

enum class TaskbarProgressState : uint8_t {
    None = 0,
    Indeterminate,
    Normal,
    Error,
    Paused
};

/// Windows 10/11 custom chrome extras:
/// - Subclass WM_NCHITTEST returning HTMAXBUTTON (unlocks native Win11 Snap Layouts!),
///   HTCAPTION for TitleBar drag area, and 8-way resize margins.
/// - WM_NCCALCSIZE borderless frame preservation + DWM rounded corners + dark/light frame hint.
/// - ITaskbarList3 native taskbar progress integration.
class Win32WindowChrome {
public:
    static bool attach(Window* window);
    static void detach(Window* window);

    static bool setDarkFrame(Window* window, bool dark_theme);
    static bool enableBackdropBlur(Window* window, bool dark_theme);
    static bool setTaskbarProgress(Window* window, TaskbarProgressState state,
                                   uint64_t completed, uint64_t total);
    static bool systemPrefersDark() noexcept;
    static bool supportsWin11SnapLayouts() noexcept;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
