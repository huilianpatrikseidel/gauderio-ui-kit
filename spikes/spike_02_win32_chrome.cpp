// Phase 0 — Spike 02: Custom Borderless Chrome + Win11 Snap Layouts (HTMAXBUTTON) Validation
#include "guik/guik.hpp"
#include <iostream>

int main() {
    auto os = guik::queryOsPlatformInfo();
    std::cout << "[Spike 02] OS=" << os.os_name
              << " Dark=" << os.prefers_dark_mode
              << " HighContrast=" << os.prefers_high_contrast
              << " ReducedMotion=" << os.prefers_reduced_motion
              << " Win11Snap=" << guik::Win32WindowChrome::supportsWin11SnapLayouts() << "\n";

    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    app.setRenderer(guik::createDefaultRenderer(true));

    auto* win = app.windows().createWindow({
        .title = "decent sampler editor",
        .size = {1200, 720},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });
    win->titleBar()->setMenuLabels({"File", "Edit"});
    win->titleBar()->workspaceSwitcher()->setWorkspaces({
        {"lib", "1. Libraries"}, {"samp", "2. Sampling"}, {"code", "3. Code Editor"}
    });

    win->renderFrame(*app.renderer(), app.tokens());
    const auto max_rect = win->titleBar()->windowControls()->maximizeButtonRect();
    const bool drag_ok = win->titleBar()->isPointInDragRegion({960.0f, 22.0f});
    const bool not_drag_on_btn = !win->titleBar()->isPointInDragRegion(max_rect.center());

    std::cout << "[Spike 02] TitleBar height=" << win->titleBar()->bounds().h
              << "dp | Maximize HTMAXBUTTON rect=(" << max_rect.x << "," << max_rect.y
              << "," << max_rect.w << "x" << max_rect.h << ") | DragRegionOK=" << (drag_ok && not_drag_on_btn) << "\n";

    if (win->titleBar()->bounds().h != 44.0f || max_rect.empty() || !drag_ok || !not_drag_on_btn) {
        std::cerr << "[FAIL] Chrome geometry validation failed!\n";
        return 1;
    }
    std::cout << "[PASS] Spike 02 Custom Borderless Chrome & HTMAXBUTTON hit-test geometry validated.\n";
    return 0;
}
