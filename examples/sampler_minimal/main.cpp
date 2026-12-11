// Example 2: Decent Sampler Editor Minimal Blueprint (SplashWindow + KeyZoneEditor + 100% UI Music Widgets)
#include "guik/guik.hpp"

#include <chrono>
#include <thread>

int main() {
    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .locale = "pt-BR",
    });
    app.setRenderer(guik::createDefaultRenderer(false));

    // Optional SplashWindow with procedural GPU shader shapes reacting to AccentColor OKLCH hue!
    auto* splash = app.windows().createSplash({
        .app_name = "decent sampler editor",
        .subtitle = "instrument authoring studio",
        .version_text = "v2.0.0",
        .transparent_bg = true,
        .blur_mode = guik::SplashBlurMode::OsDesktopBackdrop,
        .backdrop_pattern = guik::SplashBackdropPattern::AutoByAccentHue,
    });
    guik::Win32WindowChrome::enableBackdropBlur(splash, true);
    splash->postProgress(0.35f, "Carregando fontes e temas...", "guik_core");

    auto* win = app.windows().createWindow({
        .title = "decent sampler editor",
        .size = {1280, 780},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .start_hidden = true,
    });
    guik::Win32WindowChrome::attach(win);
    win->titleBar()->setMenuLabels({"File", "Edit"});
    win->titleBar()->workspaceSwitcher()->setWorkspaces({
        {"lib", "1. Libraries"}, {"samp", "2. Sampling"},
        {"node", "3. Node Map"}, {"ui", "4. UI Designer"}, {"code", "5. Code Editor"}
    });
    win->titleBar()->workspaceSwitcher()->setActiveId("samp", false);

    auto* host = win->contentHost();
    host->style().padding = guik::Insets::all(12.0f);
    host->style().gap = 10.0f;

    auto* kz = host->emplaceChild<guik::KeyZoneEditor>(&app);
    kz->style().flex_grow = 1.0f;
    kz->setZones({{1, "Piano_C3_mf.wav", 48, 59, 52, 1, 127, 1, true}});

    auto* kb = host->emplaceChild<guik::VirtualKeyboard>(48, 72, &app);
    kb->style().height = 148.0f;

    // Realistic staged async module loading on TaskPool (UI thread stays 100% smooth at 60 FPS!)
    app.taskPool().submitTask(
        guik::TaskPriority::High, "Boot Sampler Modules",
        [splash](const guik::CancellationToken& tok, auto) {
            using namespace std::chrono_literals;
            if (tok.isCancelled()) return;
            std::this_thread::sleep_for(550ms);
            splash->postProgress(0.38f, "Carregando fontes Jost & Space Mono...", "guik_render_sdf");
            if (tok.isCancelled()) return;
            std::this_thread::sleep_for(550ms);
            splash->postProgress(0.68f, "Indexando bibliotecas de samples (.dspreset)...", "sample_index");
            if (tok.isCancelled()) return;
            std::this_thread::sleep_for(550ms);
            splash->postProgress(0.92f, "Inicializando KeyZoneEditor & VirtualKeyboard...", "guik_widgets_music");
            if (tok.isCancelled()) return;
            std::this_thread::sleep_for(450ms);
            splash->postProgress(1.0f, "Pronto!", "ready");
        },
        [splash, win]() {
            splash->finishAndClose(true);
            win->show();
        });

    return app.run();
}
