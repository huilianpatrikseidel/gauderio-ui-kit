// Additional Behavioral Tests: EventRouter Capture/Target/Bubble, ShortcutManager Scopes,
// i18n StringTable, TaskPool Priority + Cancellation, EmbeddedPluginHostBridge, & SplashWindow!
#include <catch2/catch_all.hpp>

#include "guik/guik.hpp"

#include <SDL3/SDL_scancode.h>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <thread>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace {

class PhaseRecorderWidget : public guik::Control {
public:
    using guik::Control::Control;
    std::vector<guik::EventPhase>* log{nullptr};
    std::string tag_name;
    bool consume_at_target{false};

    void onPointerEvent(guik::PointerEvent& ev) override {
        if (log) log->push_back(ev.phase);
        if (consume_at_target && ev.phase == guik::EventPhase::Target) {
            ev.consume();
        }
    }
};

} // namespace

TEST_CASE("EventRouter executes Capture -> Target -> Bubble in exact order", "[events]") {
    guik::ApplicationContext app({.headless = true});
    std::vector<guik::EventPhase> phases;

    auto root = std::make_unique<PhaseRecorderWidget>(&app);
    root->log = &phases;
    root->setBoundsDirect({0, 0, 400, 300});

    auto* child = root->emplaceChild<PhaseRecorderWidget>(&app);
    child->log = &phases;
    child->setBoundsDirect({50, 50, 120, 80});

    guik::FocusManager fm;
    guik::EventRouter router(fm);

    guik::PointerEvent down{};
    down.kind = guik::PointerEventKind::Down;
    down.button = guik::PointerButton::Left;
    down.pos = {80.0f, 80.0f};
    router.dispatchPointer(root.get(), down);

    REQUIRE(phases.size() == 3);
    CHECK(phases[0] == guik::EventPhase::Capture);
    CHECK(phases[1] == guik::EventPhase::Target);
    CHECK(phases[2] == guik::EventPhase::Bubble);
}

TEST_CASE("ShortcutManager suppresses bare ActiveWorkspace shortcuts while Textbox is focused", "[shortcuts]") {
    guik::ShortcutManager sm;
    int play_hits = 0;
    int save_hits = 0;

    sm.bind({"transport.play", "Play", {SDL_SCANCODE_SPACE, guik::KeyMod::None},
             guik::ShortcutScope::ActiveWorkspace, [&]() { ++play_hits; return true; }});
    sm.bind({"file.save", "Save", {SDL_SCANCODE_S, guik::KeyMod::Ctrl},
             guik::ShortcutScope::ActiveWindow, [&]() { ++save_hits; return true; }});

    // When NOT typing in a text input -> Space triggers transport Play!
    CHECK(sm.dispatch(SDL_SCANCODE_SPACE, guik::KeyMod::None, /*text_input_focused=*/false));
    CHECK(play_hits == 1);

    // When typing inside Textbox / CodeEditor -> bare Space MUST NOT trigger Play!
    CHECK_FALSE(sm.dispatch(SDL_SCANCODE_SPACE, guik::KeyMod::None, /*text_input_focused=*/true));
    CHECK(play_hits == 1);

    // Modified Ctrl+S still works even while typing!
    CHECK(sm.dispatch(SDL_SCANCODE_S, guik::KeyMod::Ctrl, /*text_input_focused=*/true));
    CHECK(save_hits == 1);
}

TEST_CASE("StringTable loads bundled pt-BR and en-US locales and formats decimals", "[i18n]") {
    guik::StringTable st;
    st.setLocale("pt-BR");
    REQUIRE(st.loadFromJsonFile(std::string(GUIK_ASSETS_DIR) + "/locales/pt-BR.json"));
    CHECK(st.translate("guik.cancel") == "Cancelar");
    CHECK(st.formatDecimal(124.5, 1) == "124,5");

    st.setLocale("en-US");
    REQUIRE(st.loadFromJsonFile(std::string(GUIK_ASSETS_DIR) + "/locales/en-US.json"));
    CHECK(st.translate("guik.cancel") == "Cancel");
    CHECK(st.formatDecimal(124.5, 1) == "124.5");
}

TEST_CASE("TaskPool executes background work and posts completion safely onto MainThreadExecutor", "[threading]") {
    guik::ApplicationContext app({.headless = true, .task_pool_workers = 2});
    std::atomic<bool> work_ran{false};
    bool main_cb_ran = false;

    auto handle = app.taskPool().submitTask(
        guik::TaskPriority::High,
        "Build Peak Pyramid",
        [&](const guik::CancellationToken& tok, auto report) {
            if (!tok.isCancelled()) {
                report({0.5f, "Halfway"});
                work_ran.store(true, std::memory_order_release);
                report({1.0f, "Done"});
            }
        },
        [&]() { main_cb_ran = true; });

    for (int i = 0; i < 100 && !main_cb_ran; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        app.mainExecutor().drain();
    }
    CHECK(handle.id() != 0);
    CHECK(work_ran.load(std::memory_order_acquire));
    CHECK(main_cb_ran);
    CHECK_FALSE(app.taskPool().hasActiveTasks());
}

TEST_CASE("Active TaskPool work prevents indefinite Sleeping state before completion drain", "[threading]") {
    guik::ApplicationContext app({.headless = true, .task_pool_workers = 1});
    std::atomic<bool> release_worker{false};
    std::atomic<bool> entered_worker{false};
    bool main_cb_ran = false;

    app.taskPool().submitTask(
        guik::TaskPriority::Normal,
        "Slow Tile Fetch",
        [&](const guik::CancellationToken&, auto) {
            entered_worker.store(true, std::memory_order_release);
            while (!release_worker.load(std::memory_order_acquire)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        },
        [&]() { main_cb_ran = true; });

    for (int i = 0; i < 100 && !entered_worker.load(std::memory_order_acquire); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    REQUIRE(entered_worker.load(std::memory_order_acquire));
    CHECK(app.taskPool().hasActiveTasks());
    CHECK(app.computePowerState() == guik::LoopPowerState::ArmedSilent);

    release_worker.store(true, std::memory_order_release);
    for (int i = 0; i < 100 && !app.mainExecutor().hasPending(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    REQUIRE(app.mainExecutor().hasPending());
    CHECK(app.computePowerState() == guik::LoopPowerState::ActiveVSync);

    app.mainExecutor().drain();
    CHECK(main_cb_ran);
    CHECK_FALSE(app.taskPool().hasActiveTasks());
    CHECK(app.computePowerState() == guik::LoopPowerState::Sleeping);
}

TEST_CASE("EmbeddedPluginHostBridge supports multiple independent ApplicationContext instances", "[plugin]") {
    // Proves ZERO global singletons: 2 simultaneous independent UI instances!
    guik::ApplicationContext ctx_a({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    guik::ApplicationContext ctx_b({.initial_theme = guik::ThemePreset::LightDaylight, .headless = true});
    ctx_a.setRenderer(guik::createDefaultRenderer(true));
    ctx_b.setRenderer(guik::createDefaultRenderer(true));

    guik::EmbeddedPluginHostBridge host_a(ctx_a);
    guik::EmbeddedPluginHostBridge host_b(ctx_b);

    auto* wa = host_a.attachToHostView({nullptr, {640, 400}, 1.0f});
    auto* wb = host_b.attachToHostView({nullptr, {640, 400}, 1.5f});
    REQUIRE(wa != nullptr);
    REQUIRE(wb != nullptr);
    CHECK(wa->titleBar() == nullptr); // EmbeddedPlugin disables own TitleBar!
    CHECK(wb->titleBar() == nullptr);

    wa->contentHost()->emplaceChild<guik::Knob>("Filter A", guik::KnobStyle::FlatArc, &ctx_a);
    wb->contentHost()->emplaceChild<guik::Knob>("Filter B", guik::KnobStyle::FlatTicks, &ctx_b);

    host_a.tickFromHostTimer(16.0f);
    host_b.tickFromHostTimer(16.0f);
    CHECK(ctx_a.tokens().is_dark);
    CHECK_FALSE(ctx_b.tokens().is_dark);
}

#if defined(_WIN32)
TEST_CASE("EmbeddedPluginHostBridge attaches to real Win32 parent HWND and renders with D3D11", "[plugin][win32]") {
    HWND hostHwnd = CreateWindowExW(
        0, L"STATIC", L"GuikTestHost", WS_POPUP,
        0, 0, 520, 320, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    REQUIRE(hostHwnd != nullptr);

    {
        guik::ApplicationContext ctx({
            .initial_theme = guik::ThemePreset::DarkStudio,
            .accent_color = guik::Color::fromHex("#FF6600"),
            .locale = "en-US",
            .headless = true,
            .task_pool_workers = 0,
        });
        ctx.setRenderer(guik::createDefaultRenderer(false));

        guik::EmbeddedPluginHostBridge bridge(ctx);
        int timerTicks = 0;
        bridge.setOnHostTimerTick([&](float) { ++timerTicks; });

        auto* win = bridge.attachToHostView({hostHwnd, {520, 320}, 1.0f});
        REQUIRE(win != nullptr);
        REQUIRE(bridge.childNativeHandle() != nullptr);

        win->contentHost()->emplaceChild<guik::Knob>("Drive", guik::KnobStyle::FlatArc, &ctx);
        bridge.tickFromHostTimer(16.0f);
        CHECK(timerTicks == 1);
        CHECK(win->lastFrameStats().sdf_primitives > 0);

        bridge.notifyHostResize(600, 380, 1.0f);
        bridge.tickFromHostTimer(16.0f);
        CHECK(win->logicalSize().x == 600);
        CHECK(win->logicalSize().y == 380);

        bridge.detach();
        CHECK(bridge.childNativeHandle() == nullptr);
        CHECK(bridge.embeddedWindow() == nullptr);
    }

    DestroyWindow(hostHwnd);
}
#endif

TEST_CASE("FontManager initializes seamlessly from embedded Jost & Space Mono when disk path is missing", "[fonts][portable]") {
    guik::FontManager fm;
    // Simulate launching a standalone executable on another drive/PC where build-time GUIK_ASSETS_DIR does not exist!
    REQUIRE(fm.initialize("Q:/nonexistent/moved/folder/assets"));
    REQUIRE(fm.isReady());

    const auto run_ui = fm.shapeText("decent sampler editor", guik::FontFamilyKind::UiSans, 16.0f, 600);
    const auto run_mono = fm.shapeText("004.2.120 • 124.0 BPM", guik::FontFamilyKind::DisplayMono, 14.0f, 700);
    REQUIRE(run_ui.glyphs.size() > 10);
    REQUIRE(run_mono.glyphs.size() > 10);
    CHECK(run_ui.total_width > 50.0f);
    CHECK(run_mono.total_width > 50.0f);

    const auto* glyph = fm.getOrRasterizeGlyph(guik::FontFamilyKind::UiSans, 600, 16, run_ui.glyphs[0].glyph_id);
    REQUIRE(glyph != nullptr);
    CHECK(glyph->width > 0);
    CHECK(glyph->height > 0);
}

TEST_CASE("RadiusTokens regulates component radius and card radius proportionally", "[theme][radius]") {
    guik::RadiusTokens rt{};
    rt.base = 10.0f;
    rt.card_base = 2.0f;
    rt.scale = 1.0f;
    rt.recompute();
    CHECK(rt.sm == Catch::Approx(10.0f));
    CHECK(rt.card == Catch::Approx(2.0f));

    rt.base = 3.0f;
    rt.card_base = 14.0f;
    rt.recompute();
    CHECK(rt.sm == Catch::Approx(3.0f));
    CHECK(rt.md == Catch::Approx(4.5f));
    CHECK(rt.lg == Catch::Approx(6.0f));
    CHECK(rt.card == Catch::Approx(14.0f));
}

TEST_CASE("GpuSdfRenderer (Direct3D 11 / OpenGL 3.3 / Metal) renders antialiased curves, joined dropdown, clean segmented & text", "[gpu][d3d11][opengl][text]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    auto gpu = std::make_unique<guik::GpuSdfRenderer>();
#if !defined(_WIN32) && !defined(__APPLE__)
    if (!gpu->initialize()) {
        const bool has_display = (std::getenv("DISPLAY") != nullptr) || (std::getenv("WAYLAND_DISPLAY") != nullptr);
        if (!has_display) {
            WARN("Skipping live OpenGL GPU test in display-less Linux environment");
            return;
        }
        FAIL("GpuSdfRenderer failed to initialize on Linux desktop session");
    }
#else
    REQUIRE(gpu->initialize());
#endif
    auto* gpu_ptr = gpu.get();
    app.setRenderer(std::move(gpu));

    auto* win = app.windows().createWindow({
        .title = "exif gui editor",
        .size = {1040, 440},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });
    win->titleBar()->setMenuLabels({"Arquivo", "Editar", "Metadados", "Lote"});
    win->titleBar()->workspaceSwitcher()->setWorkspaces({
        {"s", "1. Gallery"}, {"e", "2. Metadata"}, {"c", "3. Batch"}
    });
    auto* host = win->contentHost();
    host->style().direction = guik::FlexDirection::Row;
    host->style().padding = guik::Insets::all(14.0f);
    host->style().gap = 14.0f;

    auto* left_card = host->emplaceChild<guik::Card>("SEGMENTED (8DP) + JOINED DROPDOWN (CARD 14DP)", &app);
    left_card->style().flex_grow = 1.0f;
    left_card->style().gap = 12.0f;
    auto* seg = left_card->emplaceChild<guik::SegmentedButton>(&app);
    seg->setSegments({"Dark Studio", "Light", "Neum.", "HC"});
    auto* dd = left_card->emplaceChild<guik::DropdownList>(&app);
    dd->setOptions({"sRGB IEC61966-2.1", "Display P3 (ICC)", "Adobe RGB (1998)", "ProPhoto RGB"});
    dd->setSelectedIndex(1, false);
    dd->setOpen(true);

    auto* right_card = host->emplaceChild<guik::Card>("ANTI-ALIASED SDF CURVE & EQUALIZER (D3D11)", &app);
    right_card->style().flex_grow = 1.0f;
    right_card->style().gap = 10.0f;
    auto* eq = right_card->emplaceChild<guik::EqualizerGraph>(&app);
    eq->style().flex_grow = 1.0f;
    auto* curve = right_card->emplaceChild<guik::CurveEditor>(&app);
    curve->style().flex_grow = 1.0f;

    const auto stats = win->renderFrame(*gpu_ptr, app.tokens());
    CHECK(stats.glyph_quads > 40);

    std::vector<uint8_t> rgba;
    int32_t w = 0, h = 0;
    REQUIRE(gpu_ptr->readbackOffscreenRgba(win->renderSurface(), rgba, w, h));
    REQUIRE(w == 1040);
    REQUIRE(h == 440);

    // Verify resting brand accent text pixels inside TitleBar brand area (x: 18..200, y: 10..34)
    int orange_text_pixels = 0;
    for (int y = 10; y < 34; ++y) {
        for (int x = 18; x < 200; ++x) {
            const size_t off = (static_cast<size_t>(y) * w + x) * 4u;
            if (rgba[off + 0] > 160 && rgba[off + 1] > 60 && rgba[off + 2] < 80) {
                ++orange_text_pixels;
            }
        }
    }
    CHECK(orange_text_pixels > 150);

    // Export actual GPU render-target PNG before moving pointer onto brand area if requested
    const char* dump_path = std::getenv("GUIK_DUMP_GPU_PNG");
    if (!dump_path || !*dump_path) dump_path = std::getenv("GUIK_DUMP_D3D11_PNG");
    if (dump_path && *dump_path) {
        CHECK(gpu_ptr->saveOffscreenPng(win->renderSurface(), dump_path));
    }

    // Hover TitleBar brand area: verifies text highlights to text.primary with zero background pill
    {
        guik::PointerEvent hover_brand{};
        hover_brand.kind = guik::PointerEventKind::Move;
        hover_brand.pos = win->titleBar()->brandRect().center();
        win->eventRouter().dispatchPointer(win->rootWidget(), hover_brand);
        win->renderFrame(*gpu_ptr, app.tokens());
        std::vector<uint8_t> hover_rgba;
        int32_t hw = 0, hh = 0;
        REQUIRE(gpu_ptr->readbackOffscreenRgba(win->renderSurface(), hover_rgba, hw, hh));
        int bright_brand_pixels = 0;
        for (int y = 10; y < 34; ++y) {
            for (int x = 18; x < 200; ++x) {
                const size_t off = (static_cast<size_t>(y) * hw + x) * 4u;
                if (hover_rgba[off + 0] > 170 && hover_rgba[off + 1] > 170 && hover_rgba[off + 2] > 170) {
                    ++bright_brand_pixels;
                }
            }
        }
        CHECK(bright_brand_pixels > 100);
        // Top-left corner of brand pill must stay pure titlebar background (no pill rect drawn)
        const size_t bg_off = (static_cast<size_t>(8) * hw + 10) * 4u;
        CHECK(hover_rgba[bg_off + 0] < 35);
        CHECK(hover_rgba[bg_off + 2] < 40);
    }

    // Verify animated SplashWindow keeps Hybrid Power Loop in ActiveVSync continuously (60 FPS!)
    auto* splash = app.windows().createSplash({
        .app_name = "decent sampler editor",
        .backdrop_pattern = guik::SplashBackdropPattern::AutoByAccentHue,
        .headless_offscreen = true,
    });
    splash->renderFrame(*gpu_ptr, app.tokens());
    CHECK_FALSE(splash->needsRepaint());
    CHECK(app.computePowerState() == guik::LoopPowerState::ActiveVSync);
    splash->forceClose();
    app.windows().pruneClosedWindows();
}

TEST_CASE("WorkspaceSwitcher, TabBar, SegmentedButton & DropdownList animate smoothly and return to Sleeping", "[animation][ui]") {
    guik::ApplicationContext app({.headless = true});

    // 1. WorkspaceSwitcher & TabBar sliding spring underline
    auto ws = std::make_unique<guik::WorkspaceSwitcher>(&app);
    ws->setWorkspaces({{"a", "Tab A"}, {"b", "Tab B"}, {"c", "Tab C"}});
    ws->setActiveId("c", true);
    CHECK(app.animations().hasActiveAnimations());
    CHECK(app.computePowerState() == guik::LoopPowerState::ActiveVSync);

    auto tabs = std::make_unique<guik::TabBar>(&app);
    tabs->setTabs({"One", "Two", "Three"});
    tabs->setActiveIndex(2, true);

    auto seg = std::make_unique<guik::SegmentedButton>(&app);
    seg->setSegments({"Dark", "Light", "HC"});
    seg->setSelectedIndex(2, true);

    // 2. DropdownList animated open & close
    auto dd = std::make_unique<guik::DropdownList>(&app);
    dd->setOptions({"sRGB", "Display P3", "Adobe RGB"});
    dd->setOpen(true, true);
    CHECK(dd->openProgress() == Catch::Approx(0.0f));
    app.pumpOnce(50.0f);
    CHECK(dd->openProgress() > 0.3f);
    CHECK(dd->openProgress() < 1.0f);

    // Pump until all springs & tweens settle cleanly
    for (int i = 0; i < 60; ++i) app.pumpOnce(16.0f);
    CHECK(dd->openProgress() == Catch::Approx(1.0f));
    CHECK_FALSE(app.animations().hasActiveAnimations());
    CHECK(app.computePowerState() == guik::LoopPowerState::Sleeping);

    // 3. Verify WeakRef safety if widget is destroyed mid-animation!
    dd->setOpen(false, true);
    CHECK(app.animations().hasActiveAnimations());
    dd.reset();
    for (int i = 0; i < 20; ++i) app.pumpOnce(16.0f); // Must NOT crash!
    CHECK_FALSE(app.animations().hasActiveAnimations());
}

TEST_CASE("CollapsibleSection toggles child visibility and emits onExpandedChanged", "[widgets][collapsible]") {
    guik::ApplicationContext app({.headless = true});
    auto sec = std::make_unique<guik::CollapsibleSection>("Data", "2026-11-21", false, &app);
    REQUIRE(sec->content() != nullptr);
    CHECK_FALSE(sec->expanded());
    CHECK_FALSE(sec->content()->visible());

    auto* lbl = sec->content()->emplaceChild<guik::Label>("Inner content", &app);
    REQUIRE(lbl != nullptr);

    bool last_state = false;
    int signals = 0;
    sec->onExpandedChanged.connect([&](bool exp) {
        last_state = exp;
        ++signals;
    });

    sec->setBoundsDirect({0, 0, 300, 200});
    guik::PointerEvent click{};
    click.kind = guik::PointerEventKind::Down;
    click.button = guik::PointerButton::Left;
    click.pos = {100.0f, 20.0f}; // Inside header (46dp)
    sec->onPointerEvent(click);

    CHECK(sec->expanded());
    CHECK(sec->content()->visible());
    CHECK(signals == 1);
    CHECK(last_state);

    sec->toggle();
    CHECK_FALSE(sec->expanded());
    CHECK_FALSE(sec->content()->visible());
    CHECK(signals == 2);
    CHECK_FALSE(last_state);
}

TEST_CASE("CalendarPicker date math, month navigation, and day selection work accurately", "[widgets][calendar]") {
    CHECK(guik::CalendarPicker::daysInMonth(2024, 2) == 29); // Leap year
    CHECK(guik::CalendarPicker::daysInMonth(2026, 2) == 28); // Non-leap
    CHECK(guik::CalendarPicker::daysInMonth(2000, 2) == 29); // Century leap
    CHECK(guik::CalendarPicker::daysInMonth(1900, 2) == 28); // Century non-leap
    CHECK(guik::CalendarPicker::daysInMonth(2026, 11) == 30);
    // 2026-11-01 is a Sunday (0)
    CHECK(guik::CalendarPicker::weekdayOf(2026, 11, 1) == 0);

    guik::ApplicationContext app({.headless = true});
    auto cal = std::make_unique<guik::CalendarPicker>(&app);
    cal->setBoundsDirect({0, 0, 280, 240});
    cal->setYearMonthDay(2026, 11, 15, false);

    int nav_y = 0, nav_m = 0;
    cal->onMonthNavigated.connect([&](int y, int m) { nav_y = y; nav_m = m; });
    cal->nextMonth();
    CHECK(cal->viewYear() == 2026);
    CHECK(cal->viewMonth() == 12);
    CHECK(nav_y == 2026);
    CHECK(nav_m == 12);

    cal->nextMonth();
    CHECK(cal->viewYear() == 2027);
    CHECK(cal->viewMonth() == 1);

    cal->prevMonth();
    cal->prevMonth();
    CHECK(cal->viewYear() == 2026);
    CHECK(cal->viewMonth() == 11);

    int sel_y = 0, sel_m = 0, sel_d = 0;
    cal->onDateSelected.connect([&](int y, int m, int d) { sel_y = y; sel_m = m; sel_d = d; });

    // Click cell (row 0, col 0) = 2026-11-01 (Sunday)
    // Header is 32dp, weekday row is 20dp => grid starts at y=56. Cell height ~28.
    guik::PointerEvent click{};
    click.kind = guik::PointerEventKind::Down;
    click.button = guik::PointerButton::Left;
    click.pos = {20.0f, 68.0f};
    cal->onPointerEvent(click);

    CHECK(sel_y == 2026);
    CHECK(sel_m == 11);
    CHECK(sel_d == 1);
    CHECK(cal->day() == 1);
}

TEST_CASE("MapView Web Mercator projection, pan vs tap, wheel zoom, and fitToMarkers", "[widgets][map]") {
    const double lat = -29.6883;
    const double lon = -53.8069;
    const double zoom = 12.0;

    const auto world = guik::MapView::latLonToWorldPx(lat, lon, zoom);
    const auto roundtrip = guik::MapView::worldPxToLatLon(world.x, world.y, zoom);
    CHECK(roundtrip.x == Catch::Approx(lat).margin(1e-6));
    CHECK(roundtrip.y == Catch::Approx(lon).margin(1e-6));

    guik::ApplicationContext app({.headless = true});
    auto map = std::make_unique<guik::MapView>(&app);
    map->setBoundsDirect({0, 0, 600, 400});
    map->setCenter(lat, lon, zoom);

    const auto center_px = map->latLonToScreen(lat, lon);
    CHECK(center_px.x == Catch::Approx(300.0f).margin(0.5f));
    CHECK(center_px.y == Catch::Approx(200.0f).margin(0.5f));

    const auto ll_back = map->screenToLatLon({300.0f, 200.0f});
    CHECK(ll_back.x == Catch::Approx(lat).margin(1e-5));
    CHECK(ll_back.y == Catch::Approx(lon).margin(1e-5));

    // Tap without drag emits onMapClicked
    double clicked_lat = 0.0, clicked_lon = 0.0;
    int clicks = 0;
    map->onMapClicked.connect([&](double la, double lo) {
        clicked_lat = la; clicked_lon = lo; ++clicks;
    });
    guik::PointerEvent down{};
    down.kind = guik::PointerEventKind::Down;
    down.button = guik::PointerButton::Left;
    down.pos = {300.0f, 200.0f};
    map->onPointerEvent(down);
    guik::PointerEvent up = down;
    up.kind = guik::PointerEventKind::Up;
    map->onPointerEvent(up);
    CHECK(clicks == 1);
    CHECK(clicked_lat == Catch::Approx(lat).margin(1e-4));
    CHECK(clicked_lon == Catch::Approx(lon).margin(1e-4));

    // Drag pans center without emitting onMapClicked
    map->onPointerEvent(down);
    guik::PointerEvent move{};
    move.kind = guik::PointerEventKind::Move;
    move.pos = {360.0f, 240.0f};
    map->onPointerEvent(move);
    up.pos = {360.0f, 240.0f};
    map->onPointerEvent(up);
    CHECK(clicks == 1); // No extra click!
    CHECK(map->centerLon() < lon); // Dragging right moves viewport west

    // Wheel zooms in
    const double z_before = map->zoomLevel();
    guik::WheelEvent wheel{};
    wheel.pos = {300.0f, 200.0f};
    wheel.scroll_delta = {0.0f, 1.0f};
    map->onWheelEvent(wheel);
    CHECK(map->zoomLevel() > z_before);

    // fitToMarkers centers between two markers
    map->setMarkers({
        {-30.0, -54.0, 1, false, "A"},
        {-29.0, -53.0, 2, false, "B"},
    });
    map->fitToMarkers();
    CHECK(map->centerLat() == Catch::Approx(-29.5).margin(0.15));
    CHECK(map->centerLon() == Catch::Approx(-53.5).margin(0.15));
}

TEST_CASE("ThumbnailGrid virtualizes O(visible) items, handles O(1) click, and updates textures", "[widgets][thumbnails]") {
    guik::ApplicationContext app({.headless = true});
    auto grid = std::make_unique<guik::ThumbnailGrid>(&app);
    grid->setCellSize(100.0f, 120.0f);

    std::vector<guik::ThumbnailItem> items;
    items.reserve(2000);
    for (uint64_t i = 1; i <= 2000; ++i) {
        guik::ThumbnailItem it;
        it.id = i;
        it.filename = "IMG_" + std::to_string(i) + ".JPG";
        it.badge_text = "JPG";
        it.secondary_text = "2026-11-21";
        it.left_badge_text = (i % 2 == 0) ? "XMP" : "";
        items.push_back(std::move(it));
    }
    grid->setItems(std::move(items));
    grid->setBoundsDirect({0, 0, 440, 300});

    size_t vis_first = 999, vis_last = 0;
    grid->onVisibleRangeChanged.connect([&](size_t f, size_t l) { vis_first = f; vis_last = l; });

    guik::DrawList dl;
    grid->onRender(dl, app.tokens());
    app.pumpOnce(0.0f); // Deliver deferred onVisibleRangeChanged safely outside onRender()
    // With 440px width and 100+8 cell stride -> 4 columns, ~3 rows visible (~12 items), far fewer than 2000!
    CHECK(vis_first == 0);
    CHECK(vis_last > 0);
    CHECK(vis_last < 30);

    uint64_t selected = 0;
    grid->onSelectionChanged.connect([&](uint64_t id) { selected = id; });
    guik::PointerEvent click{};
    click.kind = guik::PointerEventKind::Down;
    click.button = guik::PointerButton::Left;
    click.pos = {130.0f, 40.0f}; // Second item (col 1, row 0)
    grid->onPointerEvent(click);
    CHECK(selected == 2);
    CHECK(grid->selectedId() == 2);
}

TEST_CASE("ScrollView offsets child bounds when scrolled and clamps scroll offset", "[widgets][scrollview]") {
    guik::ApplicationContext app({.headless = true});
    auto scroll = std::make_unique<guik::ScrollView>(&app);
    scroll->style().width = 260.0f;
    scroll->style().height = 180.0f;
    for (int i = 0; i < 6; ++i) {
        auto* row = scroll->emplaceChild<guik::Label>("Row " + std::to_string(i), &app);
        row->style().height = 60.0f;
    }

    scroll->computeLayout(260.0f, 180.0f);
    const float y0_before = scroll->children()[0]->bounds().y;
    CHECK(scroll->contentSize().y >= 360.0f);

    scroll->setScrollOffset({0.0f, 80.0f});
    scroll->syncBoundsFromYoga({0.0f, 0.0f});
    CHECK(scroll->scrollOffset().y == Catch::Approx(80.0f));
    CHECK(scroll->children()[0]->bounds().y == Catch::Approx(y0_before - 80.0f));

    // Clamp to max scroll
    scroll->setScrollOffset({0.0f, 10000.0f});
    CHECK(scroll->scrollOffset().y <= scroll->contentSize().y - 180.0f + 1.0f);
}

TEST_CASE("TitleBar trailing action emits onActionClick and is excluded from drag region", "[window][titlebar]") {
    guik::ApplicationContext app({.headless = true});
    auto tb = std::make_unique<guik::TitleBar>(&app);
    tb->setTitle("exif gui editor");
    tb->addTrailingAction("settings", "settings", "Settings");
    tb->setBoundsDirect({0, 0, 1000, 44});

    // WindowControls occupy right 138px (862..1000); trailing action sits just left of controls (~820..856)
    const guik::Vec2F action_pt{838.0f, 22.0f};
    CHECK_FALSE(tb->isPointInDragRegion(action_pt));

    std::string clicked_id;
    tb->onActionClick.connect([&](std::string_view id) { clicked_id = std::string(id); });
    guik::PointerEvent down{};
    down.kind = guik::PointerEventKind::Down;
    down.button = guik::PointerButton::Left;
    down.pos = action_pt;
    tb->onPointerEvent(down);
    CHECK(clicked_id == "settings");
}

TEST_CASE("InputStepper wheel/key stepping, Textbox clearable, and Dialog confirm/cancel buttons", "[widgets][inputs]") {
    guik::ApplicationContext app({.headless = true});

    auto stepper = std::make_unique<guik::InputStepper>(&app);
    stepper->setBoundsDirect({0, 0, 128, 32});
    stepper->setRange(-24.0, 24.0, 1.0);
    stepper->setValue(0.0, false);
    stepper->setSuffix("h");
    guik::WheelEvent wheel{};
    wheel.pos = {64.0f, 16.0f};
    wheel.scroll_delta = {0.0f, 1.0f};
    stepper->onWheelEvent(wheel);
    CHECK(stepper->value() == Catch::Approx(1.0));
    guik::KeyEvent down_key{};
    down_key.pressed = true;
    down_key.scancode = SDL_SCANCODE_DOWN;
    down_key.mods = guik::KeyMod::Shift;
    stepper->onKeyEvent(down_key);
    CHECK(stepper->value() == Catch::Approx(-9.0));

    auto tb = std::make_unique<guik::Textbox>("Search", &app);
    tb->setClearable(true);
    tb->setText("Canon", false);
    tb->setBoundsDirect({0, 0, 200, 34});
    int cleared = 0;
    tb->onClear.connect([&]() { ++cleared; });
    guik::PointerEvent clear_click{};
    clear_click.kind = guik::PointerEventKind::Down;
    clear_click.button = guik::PointerButton::Left;
    clear_click.pos = {186.0f, 17.0f};
    tb->onPointerEvent(clear_click);
    CHECK(cleared == 1);
    CHECK(tb->text().empty());

    auto dlg = std::make_unique<guik::Dialog>("Confirmar", &app);
    dlg->setBodyText("Deseja prosseguir?");
    dlg->setDialogSize(420.0f, 200.0f);
    dlg->setButtons("Confirmar", "Cancelar");
    dlg->setBoundsDirect({0, 0, 1000, 600});
    dlg->open();
    bool confirmed_val = false;
    int dlg_hits = 0;
    dlg->onConfirmed.connect([&](bool ok) { confirmed_val = ok; ++dlg_hits; });
    // Card is centered: x = 290..710, y = 200..400. Confirm button is bottom-right (~x=600..692, y=354..386)
    guik::PointerEvent ok_click{};
    ok_click.kind = guik::PointerEventKind::Down;
    ok_click.button = guik::PointerButton::Left;
    ok_click.pos = {650.0f, 370.0f};
    dlg->onPointerEvent(ok_click);
    CHECK(dlg_hits == 1);
    CHECK(confirmed_val);
    CHECK(dlg->isOpen()); // Confirm lets caller validate before closing

    // Cancel button sits left of Confirm (~x=490..590, y=354..386) and auto-closes
    guik::PointerEvent cancel_click = ok_click;
    cancel_click.pos = {540.0f, 370.0f};
    dlg->onPointerEvent(cancel_click);
    CHECK(dlg_hits == 2);
    CHECK_FALSE(confirmed_val);
    CHECK_FALSE(dlg->isOpen());

    // ContainerVariant, Label::setMuted, and Checkbox::setLabel dynamic updates
    auto box = std::make_unique<guik::Container>(&app);
    box->setVariant(guik::ContainerVariant::Surface);
    CHECK(box->variant() == guik::ContainerVariant::Surface);
    box->setBoundsDirect({0, 0, 120, 40});
    guik::DrawList dl;
    box->onRender(dl, app.tokens());
    CHECK_FALSE(dl.commands().empty());

    auto lbl = std::make_unique<guik::Label>("Info", &app);
    lbl->setMuted(true);
    CHECK(lbl->muted());

    auto chk = std::make_unique<guik::Checkbox>("Old", &app);
    chk->setLabel("New");
    CHECK(chk->label() == "New");
}

TEST_CASE("Dialog mounted in a real Window centers cleanly and lays out bodyHost children without overlap", "[widgets][dialog][layout]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    auto offscreen = std::make_unique<guik::OffscreenSdfRenderer>();
    auto* off_ptr = offscreen.get();
    app.setRenderer(std::move(offscreen));

    auto* win = app.windows().createWindow({
        .title = "dialog layout test",
        .size = {1200, 800},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });
    auto* dlg = win->rootWidget()->emplaceChild<guik::Dialog>("Settings", &app);
    dlg->setDialogSize(540.0f, 460.0f);
    dlg->setButtons("Done");

    auto* l1 = dlg->bodyHost()->emplaceChild<guik::Label>("Theme", &app);
    auto* s1 = dlg->bodyHost()->emplaceChild<guik::SegmentedButton>(&app);
    s1->setSegments({"Dark", "Light", "System"});
    s1->style().height = 30.0f;
    auto* l2 = dlg->bodyHost()->emplaceChild<guik::Label>("Language", &app);
    auto* s2 = dlg->bodyHost()->emplaceChild<guik::SegmentedButton>(&app);
    s2->setSegments({"System", "English", "Portugues"});
    s2->style().height = 30.0f;

    dlg->open();
    win->renderFrame(*off_ptr, app.tokens());

    // Overlay must span full window (1200x800)
    CHECK(dlg->bounds().x == Catch::Approx(0.0f));
    CHECK(dlg->bounds().y == Catch::Approx(0.0f));
    CHECK(dlg->bounds().w == Catch::Approx(1200.0f));
    CHECK(dlg->bounds().h == Catch::Approx(800.0f));

    // Centered modal box is at x = (1200-540)/2 = 330, y = (800-460)/2 = 170
    // bodyHost starts at (330+18, 170+46) = (348, 216), width = 504
    CHECK(dlg->bodyHost()->bounds().x == Catch::Approx(348.0f));
    CHECK(dlg->bodyHost()->bounds().y == Catch::Approx(216.0f));
    CHECK(dlg->bodyHost()->bounds().w == Catch::Approx(504.0f));

    // Children must be strictly stacked top-to-bottom without overlapping!
    CHECK(l1->bounds().y == Catch::Approx(216.0f));
    CHECK(s1->bounds().y >= l1->bounds().bottom() + 7.0f);
    CHECK(l2->bounds().y >= s1->bounds().bottom() + 7.0f);
    CHECK(s2->bounds().y >= l2->bounds().bottom() + 7.0f);
    CHECK(s2->bounds().w == Catch::Approx(504.0f));

    // Mid-open: card and bodyHost children slide vertically and fade together cleanly!
    app.pumpOnce(40.0f);
    REQUIRE(dlg->animProgress() > 0.05f);
    REQUIRE(dlg->animProgress() < 1.0f);
    {
        guik::DrawList dl;
        dlg->renderTree(dl, app.tokens());
        bool found_shifted_theme_label = false;
        for (const auto& cmd : dl.commands()) {
            if (cmd.kind == guik::DrawCmdKind::Text && cmd.text_or_asset == "Theme") {
                CHECK(cmd.rect.y > l1->bounds().y);
                CHECK(cmd.fill_color.a < 0.99f);
                found_shifted_theme_label = true;
            }
        }
        CHECK(found_shifted_theme_label);
    }

    // Finish open animation -> zero slide offset, full alpha
    for (int i = 0; i < 20; ++i) app.pumpOnce(16.0f);
    CHECK(dlg->animProgress() == Catch::Approx(1.0f));

    // Close: bodyHost stays visible so controls fade/slide smoothly out, yet hitTest ignores them immediately!
    dlg->close();
    CHECK_FALSE(dlg->isOpen());
    CHECK(dlg->visible());
    CHECK(dlg->bodyHost()->visible());
    CHECK(win->eventRouter().hitTest(dlg, s1->bounds().center()) == nullptr);
    {
        auto* root_hit = win->eventRouter().hitTest(win->rootWidget(), s1->bounds().center());
        CHECK(root_hit != dlg);
        CHECK(root_hit != s1);
    }

    app.pumpOnce(50.0f);
    CHECK(dlg->animProgress() > 0.01f);
    CHECK(dlg->animProgress() < 1.0f);
    {
        guik::DrawList dl;
        dlg->renderTree(dl, app.tokens());
        bool found_fading_child = false;
        for (const auto& cmd : dl.commands()) {
            if (cmd.kind == guik::DrawCmdKind::Text && cmd.text_or_asset == "Theme") {
                CHECK(cmd.rect.y > l1->bounds().y);
                CHECK(cmd.fill_color.a < 0.99f);
                found_fading_child = true;
            }
        }
        CHECK(found_fading_child);
    }

    // Settle to closed -> Sleeping (0% idle CPU)
    for (int i = 0; i < 20; ++i) app.pumpOnce(16.0f);
    CHECK(dlg->animProgress() == Catch::Approx(0.0f));
    CHECK_FALSE(dlg->visible());
    CHECK(app.computePowerState() == guik::LoopPowerState::Sleeping);
}

TEST_CASE("Auto-height Dialog with AppearanceSettings measures full height on first open without split frame", "[widgets][dialog][layout]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    auto offscreen = std::make_unique<guik::OffscreenSdfRenderer>();
    auto* off_ptr = offscreen.get();
    app.setRenderer(std::move(offscreen));

    auto* win = app.windows().createWindow({
        .title = "settings first open test",
        .size = {1200, 800},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });
    auto* dlg = win->rootWidget()->emplaceChild<guik::Dialog>("Settings", &app);
    dlg->setDialogWidth(560.0f);
    dlg->setButtons("Done");
    auto* app_sec = dlg->bodyHost()->emplaceChild<guik::AppearanceSettingsSection>(&app);
    auto* lbl = dlg->bodyHost()->emplaceChild<guik::Label>("Language", &app);
    auto* drop = dlg->bodyHost()->emplaceChild<guik::DropdownList>(&app);
    drop->setOptions({"System", "English", "Portugues"});
    drop->style().height = 32.0f;
    auto* chk = dlg->bodyHost()->emplaceChild<guik::Checkbox>("QuickTime UTC", &app);
    chk->style().height = 24.0f;

    // Frame 0 on very first open must already measure full height without clamping bodyHost to 110px!
    dlg->open();
    win->renderFrame(*off_ptr, app.tokens());
    const float first_frame_dialog_h = dlg->dialogRect().h;
    const float first_frame_body_h = dlg->bodyHost()->bounds().h;
    CHECK(app_sec->bounds().h >= 60.0f);
    CHECK(lbl->bounds().h >= 14.0f);
    CHECK(first_frame_body_h > 140.0f);
    CHECK(chk->bounds().bottom() <= dlg->bodyHost()->bounds().bottom() + 1.0f);

    // Frame 1 & second open must agree with Frame 0 (zero bipartite jump!)
    win->renderFrame(*off_ptr, app.tokens());
    CHECK(dlg->dialogRect().h == Catch::Approx(first_frame_dialog_h).margin(1.0f));

    // Verify open/close animation timing matches AboutDialog and card background has NO bipartite footer seam!
    auto* about = win->rootWidget()->emplaceChild<guik::AboutDialog>(&app);
    dlg->close();
    for (int i = 0; i < 20; ++i) app.pumpOnce(16.0f);
    app.theme().setPreset(guik::ThemePreset::LightDaylight, false);
    win->renderFrame(*off_ptr, app.tokens());

    dlg->open();
    about->open();
    for (int f = 0; f < 2; ++f) app.pumpOnce(16.0f);
    CHECK(dlg->animProgress() == Catch::Approx(about->animProgress()).margin(1e-4f));

    // Render Dialog alone mid-fade (~32ms) in Light theme and check body vs footer empty background parity
    about->close();
    for (int i = 0; i < 20; ++i) app.pumpOnce(16.0f);
    dlg->close();
    for (int i = 0; i < 20; ++i) app.pumpOnce(16.0f);
    dlg->open();
    for (int f = 0; f < 2; ++f) app.pumpOnce(16.0f);
    win->renderFrame(*off_ptr, app.tokens());

    const auto box = dlg->dialogRect();
    const int sample_x = static_cast<int>(box.x + 28.0f);
    const int body_bg_y = static_cast<int>(box.bottom() - 72.0f);
    const int footer_bg_y = static_cast<int>(box.bottom() - 28.0f);
    int32_t sw = 0, sh = 0;
    const auto* buf = off_ptr->surfacePixels(win->renderSurface(), sw, sh);
    REQUIRE(buf != nullptr);
    REQUIRE(sample_x >= 0);
    REQUIRE(sample_x < sw);
    REQUIRE(footer_bg_y < sh);
    const uint8_t* px = buf->data();
    const size_t body_idx = (static_cast<size_t>(body_bg_y) * static_cast<size_t>(sw) + sample_x) * 4u;
    const size_t foot_idx = (static_cast<size_t>(footer_bg_y) * static_cast<size_t>(sw) + sample_x) * 4u;
    // Both body and footer share the single unified surface_elevated card (never double-painted!)
    CHECK(std::abs(static_cast<int>(px[body_idx + 0]) - static_cast<int>(px[foot_idx + 0])) <= 2);
    CHECK(std::abs(static_cast<int>(px[body_idx + 1]) - static_cast<int>(px[foot_idx + 1])) <= 2);
    CHECK(std::abs(static_cast<int>(px[body_idx + 2]) - static_cast<int>(px[foot_idx + 2])) <= 2);
}

TEST_CASE("ThumbnailGrid hybrid mode separates empty-space marquee from thumbnail drag-reorder", "[widgets][grid][reorder]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    auto offscreen = std::make_unique<guik::OffscreenSdfRenderer>();
    auto* off_ptr = offscreen.get();
    app.setRenderer(std::move(offscreen));

    auto* win = app.windows().createWindow({
        .title = "grid reorder test",
        .size = {800, 500},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });
    auto* grid = win->contentHost()->emplaceChild<guik::ThumbnailGrid>(&app);
    grid->style().flex_grow = 1.0f;
    grid->setMultiSelectEnabled(true);
    grid->setReorderEnabled(true);
    grid->setCellSize(120.0f, 120.0f);
    std::vector<guik::ThumbnailItem> grid_items;
    for (uint64_t id = 1; id <= 4; ++id) {
        guik::ThumbnailItem it;
        it.id = id;
        it.filename = std::string(1, static_cast<char>('A' + id - 1)) + ".jpg";
        grid_items.push_back(std::move(it));
    }
    grid->setItems(std::move(grid_items));
    win->renderFrame(*off_ptr, app.tokens());
    REQUIRE(grid->bounds().h >= 300.0f);

    std::vector<uint64_t> last_moved;
    size_t last_insert = 999;
    int reorder_count = 0;
    grid->onItemsReordered.connect([&](const std::vector<uint64_t>& ids, size_t idx) {
        last_moved = ids;
        last_insert = idx;
        ++reorder_count;
    });

    auto sendMouse = [&](guik::PointerEventKind kind, guik::Vec2F pos) {
        guik::PointerEvent ev{};
        ev.kind = kind;
        ev.button = guik::PointerButton::Left;
        ev.pos = pos;
        grid->onPointerEvent(ev);
    };

    // 1. Drag from empty margin below row -> marquee select, zero reorder
    const float empty_y = grid->bounds().y + 180.0f;
    sendMouse(guik::PointerEventKind::Down, {grid->bounds().x + 40.0f, empty_y});
    sendMouse(guik::PointerEventKind::Move, {grid->bounds().x + 200.0f, grid->bounds().y + 80.0f});
    sendMouse(guik::PointerEventKind::Up, {grid->bounds().x + 200.0f, grid->bounds().y + 80.0f});
    CHECK(reorder_count == 0);
    CHECK(grid->selectedIds().size() >= 2);

    // 2. Drag from already-selected tile 0 (with {1, 2} selected) past tile 2 -> moves {1, 2} together!
    const guik::Vec2F tile0{grid->bounds().x + 60.0f, grid->bounds().y + 60.0f};
    const guik::Vec2F past_tile2{grid->bounds().x + 8.0f + 3.0f * 128.0f - 10.0f, grid->bounds().y + 60.0f};
    sendMouse(guik::PointerEventKind::Down, tile0);
    sendMouse(guik::PointerEventKind::Move, past_tile2);
    sendMouse(guik::PointerEventKind::Up, past_tile2);
    CHECK(reorder_count == 1);
    CHECK(last_moved == std::vector<uint64_t>({1, 2}));
    CHECK(last_insert == 3);

    // 3. Click on tile {1} without dragging collapses multi-selection to {1}; dragging tile {4} to slot 0 moves only {4}
    sendMouse(guik::PointerEventKind::Down, {grid->bounds().x + 8.0f + 1.0f * 128.0f + 60.0f, grid->bounds().y + 60.0f});
    sendMouse(guik::PointerEventKind::Up, {grid->bounds().x + 8.0f + 1.0f * 128.0f + 60.0f, grid->bounds().y + 60.0f});
    CHECK(grid->selectedIds() == std::vector<uint64_t>{1});

    const guik::Vec2F tile_last{grid->bounds().x + 8.0f + 3.0f * 128.0f + 60.0f, grid->bounds().y + 60.0f};
    const guik::Vec2F slot0{grid->bounds().x + 12.0f, grid->bounds().y + 60.0f};
    sendMouse(guik::PointerEventKind::Down, tile_last);
    sendMouse(guik::PointerEventKind::Move, slot0);
    sendMouse(guik::PointerEventKind::Up, slot0);
    CHECK(reorder_count == 2);
    CHECK(last_moved == std::vector<uint64_t>{4});
    CHECK(last_insert == 0);
}

TEST_CASE("ThumbnailGrid Filmstrip mode virtualizes horizontally, scrolls by wheel, and supports multi-select; DropdownMenu anchors cleanly", "[widgets][filmstrip][menu]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    auto offscreen = std::make_unique<guik::OffscreenSdfRenderer>();
    auto* off_ptr = offscreen.get();
    app.setRenderer(std::move(offscreen));

    auto* win = app.windows().createWindow({
        .title = "filmstrip and menu test",
        .size = {1000, 640},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });
    win->titleBar()->setMenuLabels({"Arquivo", "Editar", "Visualizar"});
    auto* strip = win->contentHost()->emplaceChild<guik::ThumbnailGrid>(&app);
    strip->setLayoutMode(guik::ThumbnailLayoutMode::Filmstrip);
    strip->setMultiSelectEnabled(true);
    strip->setCellSize(90.0f, 78.0f);
    std::vector<guik::ThumbnailItem> items;
    for (uint64_t i = 1; i <= 30; ++i) {
        guik::ThumbnailItem it;
        it.id = i;
        it.filename = "IMG_" + std::to_string(i) + ".jpg";
        it.placeholder_ext = "JPG";
        items.push_back(std::move(it));
    }
    strip->setItems(items);

    auto* menu = win->rootWidget()->emplaceChild<guik::DropdownMenu>(&app);
    int triggered = 0;
    menu->setItems({
        {"open", "Abrir pasta...", "Ctrl+O", "", true, false, false, {}, [&]() { ++triggered; }},
        {"sep", "", "", "", false, false, true, {}, {}},
        {"disabled", "Limpar", "", "", false, false, false, {}, [&]() { triggered += 100; }},
        {"quit", "Sair", "Alt+F4", "", true, false, false, {}, [&]() { triggered += 10; }},
    });

    win->renderFrame(*off_ptr, app.tokens());

    // Filmstrip selection, multi-select, wheel horizontal scroll & scrollToId
    uint64_t sel_id = 0;
    std::vector<uint64_t> multi_ids;
    strip->onSelectionChanged.connect([&](uint64_t id) { sel_id = id; });
    strip->onMultiSelectionChanged.connect([&](const std::vector<uint64_t>& ids) { multi_ids = ids; });
    guik::PointerEvent click{};
    click.kind = guik::PointerEventKind::Down;
    click.button = guik::PointerButton::Left;
    click.pos = {strip->bounds().x + 120.0f, strip->bounds().y + 30.0f}; // 2nd item
    strip->onPointerEvent(click);
    guik::PointerEvent up{};
    up.kind = guik::PointerEventKind::Up;
    up.button = guik::PointerButton::Left;
    up.pos = click.pos;
    strip->onPointerEvent(up);
    CHECK(sel_id == 2);
    CHECK(strip->selectedId() == 2);

    // Shift+Click on 4th item -> range {2, 3, 4}
    guik::PointerEvent sclick{};
    sclick.kind = guik::PointerEventKind::Down;
    sclick.button = guik::PointerButton::Left;
    sclick.mods = guik::KeyMod::Shift;
    sclick.pos = {strip->bounds().x + 310.0f, strip->bounds().y + 30.0f}; // 4th item
    strip->onPointerEvent(sclick);
    up.pos = sclick.pos;
    strip->onPointerEvent(up);
    CHECK(multi_ids == std::vector<uint64_t>{2, 3, 4});

    // Primary+A selects all 30 items
    guik::KeyEvent ka{};
    ka.pressed = true;
    ka.scancode = SDL_SCANCODE_A;
    ka.mods = guik::KeyMod::Primary;
    strip->onKeyEvent(ka);
    CHECK(strip->selectedIds().size() == 30);

    // scrollToId scrolls horizontally to far item
    strip->scrollToId(20);
    CHECK(strip->scrollOffset().x > 500.0f);
    strip->setScrollOffset({0.0f, 0.0f});

    guik::WheelEvent wheel{};
    wheel.pos = strip->bounds().center();
    wheel.scroll_delta = {0.0f, -2.0f};
    strip->onWheelEvent(wheel);
    CHECK(strip->scrollOffset().x > 50.0f);

    // DropdownMenu anchored below TitleBar "Arquivo" menu handles separators & disabled items cleanly
    const auto mr = win->titleBar()->menuItemRect(0);
    CHECK(mr.w > 30.0f);
    menu->openAt({mr.x, mr.bottom() + 4.0f}, 210.0f);
    win->renderFrame(*off_ptr, app.tokens());
    CHECK(menu->bounds().w == Catch::Approx(1000.0f));
    const auto box = menu->menuRect();
    CHECK(box.x == Catch::Approx(mr.x));
    CHECK(box.y == Catch::Approx(mr.bottom() + 4.0f));

    // Clicking disabled item (after item 0 = 28dp + sep = 9dp -> y = box.y + 6 + 37 + 10) must NOT trigger
    guik::PointerEvent dis_click = click;
    dis_click.pos = {box.x + 40.0f, box.y + 6.0f + 28.0f + 9.0f + 12.0f};
    menu->onPointerEvent(dis_click);
    CHECK(triggered == 0);
    CHECK(menu->isOpen());

    // Clicking item 3 ("Sair", at y = box.y + 6 + 28 + 9 + 28 + 12) triggers and closes!
    guik::PointerEvent ok_click = click;
    ok_click.pos = {box.x + 40.0f, box.y + 6.0f + 28.0f + 9.0f + 28.0f + 12.0f};
    menu->onPointerEvent(ok_click);
    CHECK(triggered == 10);
    CHECK_FALSE(menu->isOpen());
}

TEST_CASE("Toggle, Checkbox, RadioButton, Dialog & Menu animate bidirectionally and settle to Sleeping", "[animation][inputs][overlays]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});

    // 1. Toggle on/off spring animation
    auto tog = std::make_unique<guik::Toggle>("Habilitar", &app);
    CHECK(tog->checkProgress() == Catch::Approx(0.0f));
    tog->setChecked(true, true);
    CHECK(app.animations().hasActiveAnimations());
    app.pumpOnce(40.0f);
    CHECK(tog->checkProgress() > 0.1f);
    CHECK(tog->checkProgress() < 1.0f);
    for (int i = 0; i < 60; ++i) app.pumpOnce(16.0f);
    CHECK(tog->checkProgress() == Catch::Approx(1.0f));
    tog->setChecked(false, true);
    app.pumpOnce(40.0f);
    CHECK(tog->checkProgress() < 0.9f);
    CHECK(tog->checkProgress() > 0.0f);
    for (int i = 0; i < 60; ++i) app.pumpOnce(16.0f);
    CHECK(tog->checkProgress() == Catch::Approx(0.0f));

    // 2. Checkbox check/uncheck smooth transition
    auto chk = std::make_unique<guik::Checkbox>("UTC", &app);
    chk->setCheckState(guik::CheckState::Checked, true);
    app.pumpOnce(50.0f);
    CHECK(chk->checkProgress() > 0.2f);
    CHECK(chk->checkProgress() < 1.0f);
    for (int i = 0; i < 20; ++i) app.pumpOnce(16.0f);
    CHECK(chk->checkProgress() == Catch::Approx(1.0f));
    chk->setCheckState(guik::CheckState::Unchecked, true);
    app.pumpOnce(50.0f);
    CHECK(chk->checkProgress() < 0.8f);
    CHECK(chk->checkProgress() > 0.0f);
    for (int i = 0; i < 20; ++i) app.pumpOnce(16.0f);
    CHECK(chk->checkProgress() == Catch::Approx(0.0f));

    // 3. RadioButton select/deselect smooth transition
    auto rad = std::make_unique<guik::RadioButton>("Opcao A", &app);
    rad->setSelected(true, true);
    app.pumpOnce(40.0f);
    CHECK(rad->selectProgress() > 0.1f);
    CHECK(rad->selectProgress() < 1.0f);
    for (int i = 0; i < 60; ++i) app.pumpOnce(16.0f);
    CHECK(rad->selectProgress() == Catch::Approx(1.0f));
    rad->setSelected(false, true);
    for (int i = 0; i < 60; ++i) app.pumpOnce(16.0f);
    CHECK(rad->selectProgress() == Catch::Approx(0.0f));

    // 4. ThemeManager animated fade preserves custom accent color across Dark <-> Light
    const auto cobalt = guik::Color::fromHex("#2B64EB");
    app.theme().setAccentColor(cobalt);
    app.theme().setPreset(guik::ThemePreset::LightDaylight, true);
    CHECK(app.theme().isMorphing());
    CHECK(app.computePowerState() == guik::LoopPowerState::ActiveVSync);
    app.pumpOnce(125.0f);
    CHECK(app.theme().isMorphing());
    for (int i = 0; i < 20; ++i) app.pumpOnce(16.0f);
    CHECK_FALSE(app.theme().isMorphing());
    CHECK_FALSE(app.tokens().is_dark);
    CHECK(app.tokens().color.accent.primary.b > 0.80f);
    CHECK(app.computePowerState() == guik::LoopPowerState::Sleeping);
}

TEST_CASE("DropdownList popup wins overlay hit-test above siblings and closes smoothly on focus loss", "[widgets][dropdown][overlay]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    auto offscreen = std::make_unique<guik::OffscreenSdfRenderer>();
    auto* off_ptr = offscreen.get();
    app.setRenderer(std::move(offscreen));

    auto* win = app.windows().createWindow({
        .title = "dropdown overlay test",
        .size = {600, 400},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });
    auto* host = win->contentHost();
    host->style().direction = guik::FlexDirection::Column;
    host->style().padding = guik::Insets::all(20.0f);
    host->style().gap = 8.0f;

    auto* dd = host->emplaceChild<guik::DropdownList>(&app);
    dd->setOptions({"System", "English", "Portugues (BR)"});
    auto* below_btn = host->emplaceChild<guik::Button>("Below sibling", guik::ButtonVariant::Secondary, &app);
    below_btn->style().height = 36.0f;
    int below_clicks = 0;
    below_btn->onClick.connect([&]() { ++below_clicks; });

    win->renderFrame(*off_ptr, app.tokens());
    REQUIRE(dd->bounds().h > 20.0f);
    REQUIRE(below_btn->bounds().y > dd->bounds().bottom());

    auto sendClick = [&](guik::Vec2F pos) {
        guik::PointerEvent dn{};
        dn.kind = guik::PointerEventKind::Down;
        dn.button = guik::PointerButton::Left;
        dn.pos = pos;
        win->eventRouter().dispatchPointer(win->rootWidget(), dn);
        guik::PointerEvent up{};
        up.kind = guik::PointerEventKind::Up;
        up.button = guik::PointerButton::Left;
        up.pos = pos;
        win->eventRouter().dispatchPointer(win->rootWidget(), up);
    };

    // Open DropdownList via click so focus lands on dd
    sendClick(dd->bounds().center());
    for (int i = 0; i < 20; ++i) app.pumpOnce(16.0f);
    CHECK(dd->isOpen());
    CHECK(dd->hasActivePopup());

    // Clicking over below_btn's Y coordinate (which is covered by dd's floating popup!) must hit dd, NOT below_btn!
    const guik::Vec2F popup_pt{dd->bounds().x + 40.0f, below_btn->bounds().center().y};
    CHECK(win->eventRouter().hitTest(win->rootWidget(), popup_pt) == dd);
    sendClick(popup_pt);
    CHECK(below_clicks == 0);
    CHECK_FALSE(dd->isOpen()); // Option selected -> smooth animated close!
    CHECK(dd->openProgress() > 0.0f); // Closing animation is in flight!
    for (int i = 0; i < 20; ++i) app.pumpOnce(16.0f);
    CHECK(dd->openProgress() == Catch::Approx(0.0f));
    CHECK(app.computePowerState() == guik::LoopPowerState::Sleeping);

    // Re-open DropdownList and click far outside -> focus loss auto-closes with animation!
    sendClick(dd->bounds().center());
    for (int i = 0; i < 20; ++i) app.pumpOnce(16.0f);
    CHECK(dd->isOpen());
    sendClick({500.0f, 360.0f});
    CHECK_FALSE(dd->isOpen());
    for (int i = 0; i < 20; ++i) app.pumpOnce(16.0f);
    CHECK(dd->openProgress() == Catch::Approx(0.0f));
}

TEST_CASE("AppWindowShell opens Splash-aesthetic AboutDialog on brand click and hover-switches TitleBar menus", "[shell][about][menu]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    auto offscreen = std::make_unique<guik::OffscreenSdfRenderer>();
    auto* off_ptr = offscreen.get();
    app.setRenderer(std::move(offscreen));

    auto* win = app.windows().createWindow({
        .title = "exif gui editor",
        .size = {1000, 640},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });
    guik::AppWindowShell shell(app, win, /*headless=*/true);
    shell.setAboutInfo({
        .app_name = "exif gui editor",
        .subtitle = {},
        .version_text = "v1.0.0",
        .engine_tag = "gauderio ui kit • C++20",
        .copyright_text = "© 2026 Huilian Patrik Seidel",
        .license_text = "GNU LGPL v3",
        .close_label = "Close",
    });
    shell.setMenus({"File", "Edit", "View"}, [](size_t idx) {
        std::vector<guik::MenuItem> items;
        items.push_back({"item_" + std::to_string(idx), "Action " + std::to_string(idx), "", "", true, false, false, {}, {}});
        return items;
    });

    win->renderFrame(*off_ptr, app.tokens());

    auto sendClick = [&](guik::Vec2F pos) {
        guik::PointerEvent dn{};
        dn.kind = guik::PointerEventKind::Down;
        dn.button = guik::PointerButton::Left;
        dn.pos = pos;
        win->eventRouter().dispatchPointer(win->rootWidget(), dn);
        guik::PointerEvent up{};
        up.kind = guik::PointerEventKind::Up;
        up.button = guik::PointerButton::Left;
        up.pos = pos;
        win->eventRouter().dispatchPointer(win->rootWidget(), up);
    };

    // 1. Brand rect is excluded from drag region and opens AboutDialog on click!
    const auto br = win->titleBar()->brandRect();
    CHECK(br.w > 80.0f);
    CHECK_FALSE(win->titleBar()->isPointInDragRegion(br.center()));

    sendClick(br.center());
    REQUIRE(shell.aboutDialog()->isOpen());

    // Render AboutDialog and confirm smooth animation + close settles back to Sleeping (0% idle CPU)
    const auto about_stats = win->renderFrame(*off_ptr, app.tokens());
    CHECK(about_stats.glyph_quads > 15);
    shell.closeAbout();
    CHECK_FALSE(shell.aboutDialog()->isOpen());
    for (int i = 0; i < 20; ++i) app.pumpOnce(16.0f);
    CHECK_FALSE(shell.aboutDialog()->visible());
    CHECK(app.computePowerState() == guik::LoopPowerState::Sleeping);

    // 2. Click "File" menu -> hover over "Edit" -> automatic hover-switching!
    const auto r_file = win->titleBar()->menuItemRect(0);
    const auto r_edit = win->titleBar()->menuItemRect(1);
    sendClick(r_file.center());
    REQUIRE(shell.topMenu()->isOpen());
    CHECK(shell.activeMenuIndex() == 0);
    win->renderFrame(*off_ptr, app.tokens());

    guik::PointerEvent move{};
    move.kind = guik::PointerEventKind::Move;
    move.pos = r_edit.center();
    win->eventRouter().dispatchPointer(win->rootWidget(), move);
    CHECK(shell.topMenu()->isOpen());
    CHECK(shell.activeMenuIndex() == 1);
    REQUIRE(shell.topMenu()->items().size() == 1);
    CHECK(shell.topMenu()->items()[0].id == "item_1");

    // Closing menu animates smoothly and settles back to Sleeping!
    shell.closeMenu();
    CHECK_FALSE(shell.topMenu()->isOpen());
    for (int i = 0; i < 20; ++i) app.pumpOnce(16.0f);
    CHECK_FALSE(shell.topMenu()->visible());
    CHECK(app.computePowerState() == guik::LoopPowerState::Sleeping);
}

TEST_CASE("Centralized SvgAssetCache embeds and rasterizes all SVG icons cleanly", "[svg][icons]") {
    const auto icons = guik::SvgAssetCache::availableIcons();
    REQUIRE(icons.size() >= 80);

    // Core, Exif & Audio/DS icons must all be present
    CHECK(guik::SvgAssetCache::hasIcon("close"));
    CHECK(guik::SvgAssetCache::hasIcon("export"));
    CHECK(guik::SvgAssetCache::hasIcon("fit_view"));
    CHECK(guik::SvgAssetCache::hasIcon("pin"));
    CHECK(guik::SvgAssetCache::hasIcon("grid"));
    CHECK(guik::SvgAssetCache::hasIcon("zoom_reset"));
    CHECK(guik::SvgAssetCache::hasIcon("node_master"));
    CHECK(guik::SvgAssetCache::hasIcon("node_group"));
    CHECK(guik::SvgAssetCache::hasIcon("node_fx"));
    CHECK(guik::SvgAssetCache::hasIcon("wave_saw"));
    CHECK(guik::SvgAssetCache::hasIcon("filter_lp"));

    guik::SvgAssetCache cache;
    for (const auto name : icons) {
        const auto& bmp = cache.getOrRasterize(name, 24);
        CHECK(bmp.width == 24);
        CHECK(bmp.height == 24);
        REQUIRE(bmp.rgba.size() == 24u * 24u * 4u);

        bool any_opaque = false;
        for (size_t i = 3; i < bmp.rgba.size(); i += 4) {
            if (bmp.rgba[i] > 0) {
                any_opaque = true;
                break;
            }
        }
        INFO("Icon failed rasterization opacity check: " << name);
        CHECK(any_opaque);
    }
}

TEST_CASE("Button::setIconOnly renders centered SVG command", "[widgets][icons]") {
    guik::ApplicationContext app({.headless = true});
    auto btn = std::make_unique<guik::Button>("", guik::ButtonVariant::Ghost, &app);
    btn->setIconOnly("close", "Clear field");
    btn->setBoundsDirect({0.0f, 0.0f, 32.0f, 32.0f});

    guik::DrawList dl;
    btn->onRender(dl, app.tokens());
    bool found_svg = false;
    for (const auto& cmd : dl.commands()) {
        if (cmd.kind == guik::DrawCmdKind::SvgIcon && cmd.text_or_asset == "close") {
            found_svg = true;
            break;
        }
    }
    CHECK(found_svg);
}

TEST_CASE("Enhanced NodeGraphCanvas supports typed ports, subgraphs, multi-select, and fitToContent", "[widgets][node_graph]") {
    guik::ApplicationContext app({.headless = true});
    guik::NodeGraphCanvas canvas(&app);
    canvas.setBoundsDirect({0.0f, 0.0f, 960.0f, 600.0f});

    guik::GraphNodeDesc n1;
    n1.id = 101;
    n1.title = "Synth Rack";
    n1.is_group_node = true;
    n1.child_count = 4;
    n1.icon_name = "node_group";
    n1.pos = {100.0f, 120.0f};
    n1.size = {210.0f, 118.0f};
    n1.outputs.push_back({"audio_out", "Audio Out", true, guik::GraphPortKind::Audio, false});

    guik::GraphNodeDesc n2;
    n2.id = 102;
    n2.title = "Master Output";
    n2.deletable = false;
    n2.icon_name = "node_master";
    n2.pos = {500.0f, 120.0f};
    n2.size = {200.0f, 108.0f};
    n2.inputs.push_back({"audio_in", "In", false, guik::GraphPortKind::Audio, true});

    canvas.setNodes({n1, n2});
    canvas.setEdges({{.id = 1, .src_node = 101, .src_port = "audio_out", .dst_node = 102, .dst_port = "audio_in", .kind = guik::GraphPortKind::Audio, .label = "Audio"}});

    canvas.fitToContent();
    CHECK(canvas.zoom() >= 0.35f);
    CHECK(canvas.zoom() <= 2.5f);

    uint64_t dbl_clicked = 0;
    canvas.onNodeDoubleClicked.connect([&](uint64_t id) { dbl_clicked = id; });

    const auto p1 = canvas.worldToScreen({140.0f, 150.0f});
    const auto p2 = canvas.worldToScreen({540.0f, 150.0f});

    // Click node 1
    guik::PointerEvent ev{};
    ev.kind = guik::PointerEventKind::Down;
    ev.button = guik::PointerButton::Left;
    ev.pos = p1;
    canvas.onPointerEvent(ev);
    CHECK(canvas.selectedNodeId() == 101);

    // Shift+click node 2 -> both selected!
    guik::PointerEvent up{};
    up.kind = guik::PointerEventKind::Up;
    up.button = guik::PointerButton::Left;
    up.pos = p1;
    canvas.onPointerEvent(up);

    guik::PointerEvent shift_dn{};
    shift_dn.kind = guik::PointerEventKind::Down;
    shift_dn.button = guik::PointerButton::Left;
    shift_dn.pos = p2;
    shift_dn.mods = guik::KeyMod::Shift;
    canvas.onPointerEvent(shift_dn);
    guik::PointerEvent shift_up{};
    shift_up.kind = guik::PointerEventKind::Up;
    shift_up.button = guik::PointerButton::Left;
    shift_up.pos = p2;
    canvas.onPointerEvent(shift_up);
    const auto sel = canvas.selectedNodeIds();
    REQUIRE(sel.size() == 2);

    // Non-deletable single selected node must NOT fire delete request
    canvas.setSelectedNode(102, false);
    int delete_calls = 0;
    canvas.onDeleteRequested.connect([&](uint64_t, uint64_t) { ++delete_calls; });
    guik::KeyEvent del_ev{};
    del_ev.pressed = true;
    del_ev.scancode = SDL_SCANCODE_DELETE;
    canvas.onKeyEvent(del_ev);
    CHECK(delete_calls == 0);

    // Double-click fires onNodeDoubleClicked (two rapid Down clicks on node 1)
    canvas.onPointerEvent(ev);
    canvas.onPointerEvent(up);
    canvas.onPointerEvent(ev);
    CHECK(dbl_clicked == 101);

    guik::DrawList dl;
    canvas.onRender(dl, app.tokens());
    CHECK(!dl.commands().empty());
}

TEST_CASE("WaveformPlot and FilterResponsePlot render visual curves cleanly", "[widgets][music]") {
    guik::ApplicationContext app({.headless = true});

    guik::WaveformPlot wf(&app);
    wf.setBoundsDirect({0.0f, 0.0f, 320.0f, 120.0f});
    wf.setWaveform(guik::OscVisualWave::Harmonic);
    guik::DrawList dl_wf;
    wf.onRender(dl_wf, app.tokens());
    CHECK(!dl_wf.commands().empty());

    guik::FilterResponsePlot fp(&app);
    fp.setBoundsDirect({0.0f, 0.0f, 320.0f, 120.0f});
    fp.setCutoffHz(2200.0f);
    fp.setCurveEvaluator([](float freq_hz) {
        return freq_hz < 2200.0f ? 0.0f : -12.0f;
    });
    guik::DrawList dl_fp;
    fp.onRender(dl_fp, app.tokens());
    CHECK(!dl_fp.commands().empty());
}

TEST_CASE("CalendarPicker centers grid horizontally and supports Range clicks, drag, and clear", "[widgets][calendar][range]") {
    guik::ApplicationContext app({.headless = true});
    auto cal = std::make_unique<guik::CalendarPicker>(&app);
    cal->setSelectionMode(guik::CalendarSelectionMode::Range);
    cal->setViewMonth(2026, 12); // 2026-12-01 is Tuesday (col 2, row 0)
    cal->setBoundsDirect({0.0f, 0.0f, 420.0f, 260.0f});

    // At w=420: avail_w = 396 -> cell_w = min(56, 52) = 52 -> grid_w = 364 -> grid_x = (420 - 364)/2 = 28
    // grid_y = 56, cell_h = (260 - 56 - 24 - 8 - 6) / 6 = 27.667
    std::optional<guik::CalendarDate> last_s, last_e;
    int signals = 0;
    cal->onDateRangeSelected.connect([&](std::optional<guik::CalendarDate> s, std::optional<guik::CalendarDate> e) {
        last_s = s;
        last_e = e;
        ++signals;
    });

    auto sendPtr = [&](guik::PointerEventKind k, float x, float y) {
        guik::PointerEvent ev{};
        ev.kind = k;
        ev.button = guik::PointerButton::Left;
        ev.pos = {x, y};
        cal->onPointerEvent(ev);
    };

    // Row 1 (2026-12-06..12): y = 56 + 1*27.7 + 12 = ~95.7
    // First click col 5 (Dec 11): x = 28 + 5*52 + 26 = 314
    sendPtr(guik::PointerEventKind::Down, 314.0f, 96.0f);
    sendPtr(guik::PointerEventKind::Up, 314.0f, 96.0f);
    REQUIRE(cal->rangeStart().has_value());
    CHECK(*cal->rangeStart() == guik::CalendarDate{2026, 12, 11});
    CHECK_FALSE(cal->rangeEnd().has_value());
    CHECK(cal->isAwaitingRangeEnd());

    // Second click earlier day col 1 (Dec 7): x = 28 + 1*52 + 26 = 106 -> swaps cleanly!
    sendPtr(guik::PointerEventKind::Down, 106.0f, 96.0f);
    sendPtr(guik::PointerEventKind::Up, 106.0f, 96.0f);
    REQUIRE(cal->rangeStart().has_value());
    REQUIRE(cal->rangeEnd().has_value());
    CHECK(*cal->rangeStart() == guik::CalendarDate{2026, 12, 7});
    CHECK(*cal->rangeEnd() == guik::CalendarDate{2026, 12, 11});
    CHECK_FALSE(cal->isAwaitingRangeEnd());

    // Drag gesture from col 2 row 2 (Dec 15, x=158, y=124) to col 6 row 2 (Dec 19, x=366, y=124)
    sendPtr(guik::PointerEventKind::Down, 158.0f, 124.0f);
    sendPtr(guik::PointerEventKind::Move, 366.0f, 124.0f);
    sendPtr(guik::PointerEventKind::Up, 366.0f, 124.0f);
    REQUIRE(cal->rangeStart().has_value());
    REQUIRE(cal->rangeEnd().has_value());
    CHECK(*cal->rangeStart() == guik::CalendarDate{2026, 12, 15});
    CHECK(*cal->rangeEnd() == guik::CalendarDate{2026, 12, 19});

    // Clear resets both dates and restores active endpoint to Start
    cal->clearDateRange(true);
    CHECK_FALSE(cal->rangeStart().has_value());
    CHECK_FALSE(cal->rangeEnd().has_value());
    CHECK_FALSE(last_s.has_value());
    CHECK_FALSE(last_e.has_value());
    CHECK(cal->activeRangeEndpoint() == guik::CalendarRangeEndpoint::Start);
    CHECK(signals >= 4);

    // Explicit From/To endpoint editing preserves opposite endpoint & open-ended To-only filtering
    cal->setActiveRangeEndpoint(guik::CalendarRangeEndpoint::End, false);
    sendPtr(guik::PointerEventKind::Down, 314.0f, 96.0f); // Dec 11 as To only!
    sendPtr(guik::PointerEventKind::Up, 314.0f, 96.0f);
    CHECK_FALSE(cal->rangeStart().has_value());
    REQUIRE(cal->rangeEnd().has_value());
    CHECK(*cal->rangeEnd() == guik::CalendarDate{2026, 12, 11});

    cal->setActiveRangeEndpoint(guik::CalendarRangeEndpoint::Start, false);
    sendPtr(guik::PointerEventKind::Down, 106.0f, 96.0f); // Dec 7 as From -> preserves Dec 11!
    sendPtr(guik::PointerEventKind::Up, 106.0f, 96.0f);
    REQUIRE(cal->rangeStart().has_value());
    REQUIRE(cal->rangeEnd().has_value());
    CHECK(*cal->rangeStart() == guik::CalendarDate{2026, 12, 7});
    CHECK(*cal->rangeEnd() == guik::CalendarDate{2026, 12, 11});
    CHECK(cal->activeRangeEndpoint() == guik::CalendarRangeEndpoint::End);

    // Symmetry render check: header Today button & grid stay horizontally centered inside 420w
    guik::DrawList dl;
    cal->setDateRange(guik::CalendarDate{2026, 12, 7}, guik::CalendarDate{2026, 12, 11}, false);
    cal->onRender(dl, app.tokens());
    bool found_centered_today = false;
    for (const auto& cmd : dl.commands()) {
        if (cmd.rect.w > 350.0f && cmd.rect.w < 370.0f && cmd.rect.h == Catch::Approx(24.0f)) {
            CHECK(cmd.rect.x == Catch::Approx(28.0f));
            found_centered_today = true;
        }
    }
    CHECK(found_centered_today);
}

TEST_CASE("ThumbnailGrid multi-select supports Shift+Click, Ctrl+Click, drag marquee, Ctrl+A, and Shift+Arrow", "[widgets][thumbnails][multiselect]") {
    guik::ApplicationContext app({.headless = true});
    auto grid = std::make_unique<guik::ThumbnailGrid>(&app);
    grid->setCellSize(100.0f, 120.0f);
    grid->setMultiSelectEnabled(true);

    std::vector<guik::ThumbnailItem> items;
    for (uint64_t i = 1; i <= 12; ++i) {
        guik::ThumbnailItem it;
        it.id = i;
        it.filename = "IMG_" + std::to_string(i) + ".JPG";
        items.push_back(std::move(it));
    }
    grid->setItems(std::move(items));
    grid->setBoundsDirect({0.0f, 0.0f, 440.0f, 420.0f}); // 4 cols (stride 108 x 128), 3 rows

    std::vector<uint64_t> last_multi;
    grid->onMultiSelectionChanged.connect([&](const std::vector<uint64_t>& ids) { last_multi = ids; });

    auto sendPtr = [&](guik::PointerEventKind k, float x, float y, guik::KeyMod m = guik::KeyMod::None) {
        guik::PointerEvent ev{};
        ev.kind = k;
        ev.button = guik::PointerButton::Left;
        ev.pos = {x, y};
        ev.mods = m;
        grid->onPointerEvent(ev);
    };

    // Click item 2 (row 0, col 1 -> x=130, y=40)
    sendPtr(guik::PointerEventKind::Down, 130.0f, 40.0f);
    sendPtr(guik::PointerEventKind::Up, 130.0f, 40.0f);
    CHECK(grid->selectedIds() == std::vector<uint64_t>{2});

    // Shift+Click item 7 (row 1, col 2 -> x=240, y=160) -> selects 2..7
    sendPtr(guik::PointerEventKind::Down, 240.0f, 160.0f, guik::KeyMod::Shift);
    sendPtr(guik::PointerEventKind::Up, 240.0f, 160.0f, guik::KeyMod::Shift);
    CHECK(grid->selectedIds() == std::vector<uint64_t>{2, 3, 4, 5, 6, 7});

    // Ctrl+Click item 4 (row 0, col 3 -> x=350, y=40) toggles 4 off
    sendPtr(guik::PointerEventKind::Down, 350.0f, 40.0f, guik::KeyMod::Ctrl);
    sendPtr(guik::PointerEventKind::Up, 350.0f, 40.0f, guik::KeyMod::Ctrl);
    CHECK(grid->selectedIds() == std::vector<uint64_t>{2, 3, 5, 6, 7});

    // Marquee drag from empty margin (x=4, y=4) across col 0..1 row 0..1 (to x=180, y=200) -> items 1,2,5,6
    sendPtr(guik::PointerEventKind::Down, 4.0f, 4.0f);
    sendPtr(guik::PointerEventKind::Move, 180.0f, 200.0f);
    sendPtr(guik::PointerEventKind::Up, 180.0f, 200.0f);
    CHECK(grid->selectedIds() == std::vector<uint64_t>{1, 2, 5, 6});

    // Ctrl+A selects all 12
    guik::KeyEvent ctrl_a{};
    ctrl_a.pressed = true;
    ctrl_a.scancode = SDL_SCANCODE_A;
    ctrl_a.mods = guik::KeyMod::Ctrl;
    grid->onKeyEvent(ctrl_a);
    CHECK(grid->selectedIds().size() == 12);

    // Click item 1 then Shift+Down -> selects 1..5
    sendPtr(guik::PointerEventKind::Down, 30.0f, 40.0f);
    sendPtr(guik::PointerEventKind::Up, 30.0f, 40.0f);
    guik::KeyEvent s_down{};
    s_down.pressed = true;
    s_down.scancode = SDL_SCANCODE_DOWN;
    s_down.mods = guik::KeyMod::Shift;
    grid->onKeyEvent(s_down);
    CHECK(grid->selectedIds() == std::vector<uint64_t>{1, 2, 3, 4, 5});
}

TEST_CASE("ShortcutEntry::skip_when_text_input yields Ctrl+A to focused Textbox", "[shortcuts]") {
    guik::ShortcutManager sm;
    int fired = 0;
    sm.bind({
        .command_id = "edit.select_all",
        .label = "Select all",
        .chord = {SDL_SCANCODE_A, guik::KeyMod::Ctrl},
        .scope = guik::ShortcutScope::ActiveWindow,
        .handler = [&]() { ++fired; return true; },
        .skip_when_text_input = true,
    });

    CHECK_FALSE(sm.dispatch(SDL_SCANCODE_A, guik::KeyMod::Ctrl, true));
    CHECK(fired == 0);
    CHECK(sm.dispatch(SDL_SCANCODE_A, guik::KeyMod::Ctrl, false));
    CHECK(fired == 1);
}

TEST_CASE("ThemeTokens text_on_surface passes WCAG on dark chrome and Dialog leaves TitleBar un-scrimmed", "[theme][dialog][wcag]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    app.theme().setAccentColor(guik::Color::fromHex("#2B64EB"));
    const auto failures = guik::ThemeManager::auditWcag(app.tokens());
    CHECK(failures.empty());
    CHECK(guik::Color::contrastRatio(app.tokens().color.accent.text_on_surface,
                                     app.tokens().color.window.titlebar_bg) >= 4.5f);
    CHECK(guik::Color::contrastRatio(app.tokens().color.accent.text_on_surface,
                                     app.tokens().color.bg.surface_elevated) >= 4.5f);

    auto offscreen = std::make_unique<guik::OffscreenSdfRenderer>();
    auto* off_ptr = offscreen.get();
    app.setRenderer(std::move(offscreen));
    auto* win = app.windows().createWindow({
        .title = "exif gui editor",
        .size = {1200, 800},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });
    auto* dlg = win->rootWidget()->emplaceChild<guik::Dialog>("Filter by Date", &app);
    dlg->setDialogSize(348.0f, 446.0f);
    dlg->open();
    win->renderFrame(*off_ptr, app.tokens());

    // Dialog keeps full bounds for layout invariants, yet yields hitTest over WindowControls!
    CHECK(dlg->bounds() == guik::RectF{0.0f, 0.0f, 1200.0f, 800.0f});
    CHECK(dlg->hitTestSelf({100.0f, 100.0f}));
    const auto wc_bounds = win->titleBar()->windowControls()->bounds();
    CHECK_FALSE(dlg->hitTestSelf(wc_bounds.center()));

    // Backdrop scrim DrawCommand starts below the 44dp TitleBar!
    guik::DrawList dl;
    dlg->onRender(dl, app.tokens());
    bool checked_scrim = false;
    for (const auto& cmd : dl.commands()) {
        if (cmd.kind == guik::DrawCmdKind::RoundedBox &&
            cmd.rect.w >= 1199.0f && cmd.rect.h >= 700.0f && cmd.fill_color.a > 0.01f) {
            CHECK(cmd.rect.y >= win->titleBar()->bounds().bottom() - 0.5f);
            checked_scrim = true;
        }
    }
    CHECK(checked_scrim);
}

TEST_CASE("Label wordWrap auto-computes Yoga height and Dialog::setDialogWidth auto-sizes wrapped body", "[widgets][label][dialog][layout]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    auto offscreen = std::make_unique<guik::OffscreenSdfRenderer>();
    auto* off_ptr = offscreen.get();
    app.setRenderer(std::move(offscreen));

    auto* win = app.windows().createWindow({
        .title = "auto layout test",
        .size = {900, 640},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });
    auto* col = win->contentHost()->emplaceChild<guik::Container>(&app);
    col->style().direction = guik::FlexDirection::Column;
    col->style().width = 240.0f;
    auto* short_lbl = col->emplaceChild<guik::Label>("Short line", &app);
    short_lbl->setWordWrap(true);
    auto* long_lbl = col->emplaceChild<guik::Label>(
        "This is a significantly longer wrapped paragraph that must span multiple lines when constrained to 240dp width inside a Yoga column without clipping.",
        &app);
    long_lbl->setWordWrap(true);

    auto* dlg = win->rootWidget()->emplaceChild<guik::Dialog>("Confirm", &app);
    dlg->setBodyText("Multiple lines of confirmation message that automatically expand the modal height based on the chosen width.");
    dlg->setButtons({"Cancel", "Confirm"});
    dlg->setDialogWidth(340.0f);
    dlg->open();

    win->renderFrame(*off_ptr, app.tokens());

    CHECK(long_lbl->bounds().h > short_lbl->bounds().h * 2.0f);
    CHECK(dlg->dialogRect().w == Catch::Approx(340.0f));
    CHECK(dlg->dialogRect().h >= 140.0f);
}

TEST_CASE("DataTable and Listbox inherit SelectableListBase multi-select and keyboard navigation", "[widgets][table][listbox][multiselect]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    auto offscreen = std::make_unique<guik::OffscreenSdfRenderer>();
    auto* off_ptr = offscreen.get();
    app.setRenderer(std::move(offscreen));

    auto* win = app.windows().createWindow({
        .title = "selectable list test",
        .size = {800, 600},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });

    auto* table = win->contentHost()->emplaceChild<guik::DataTable>(&app);
    table->style().height = 200.0f;
    table->setMultiSelectEnabled(true);
    table->setColumns({{"name", "Name", 200.0f, false}});
    table->setRows({
        {10, {"alpha.jpg"}},
        {20, {"beta.jpg"}},
        {30, {"gamma.jpg"}},
        {40, {"delta.jpg"}},
    });

    auto* list = win->contentHost()->emplaceChild<guik::Listbox>(&app);
    list->style().height = 160.0f;
    list->setMultiSelectEnabled(true);
    list->setItems({"One", "Two", "Three", "Four"});

    win->renderFrame(*off_ptr, app.tokens());

    std::vector<guik::RowId> table_multi;
    table->onMultiSelectionChanged.connect([&](const std::vector<guik::RowId>& ids) { table_multi = ids; });

    // Click row 0 then Shift+Down -> selects {10, 20}
    guik::PointerEvent tclick{};
    tclick.kind = guik::PointerEventKind::Down;
    tclick.button = guik::PointerButton::Left;
    tclick.pos = {table->bounds().x + 20.0f, table->bounds().y + 34.0f};
    table->onPointerEvent(tclick);
    CHECK(table->selectedRow() == 10);

    guik::KeyEvent sdown{};
    sdown.pressed = true;
    sdown.scancode = SDL_SCANCODE_DOWN;
    sdown.mods = guik::KeyMod::Shift;
    table->onKeyEvent(sdown);
    CHECK(table_multi == std::vector<guik::RowId>{10, 20});

    // Primary+A selects all 4 rows
    guik::KeyEvent pa{};
    pa.pressed = true;
    pa.scancode = SDL_SCANCODE_A;
    pa.mods = guik::KeyMod::Primary;
    table->onKeyEvent(pa);
    CHECK(table->selectedIds().size() == 4);

    // Listbox single click then Primary+A
    guik::PointerEvent lclick{};
    lclick.kind = guik::PointerEventKind::Down;
    lclick.button = guik::PointerButton::Left;
    lclick.pos = {list->bounds().x + 20.0f, list->bounds().y + 12.0f};
    list->onPointerEvent(lclick);
    CHECK(list->selectedIndex() == 0);
    list->onKeyEvent(pa);
    CHECK(list->selectedIds().size() == 4);
}

TEST_CASE("UndoStack exposes cursor, descriptions, and multi-step jumpTo", "[undo]") {
    guik::UndoStack stack(10, 0);
    int val = 0;
    stack.push(std::make_unique<guik::LambdaCommand>("Step 1", [&]() { val = 1; }, [&]() { val = 0; }));
    stack.push(std::make_unique<guik::LambdaCommand>("Step 2", [&]() { val = 2; }, [&]() { val = 1; }));
    stack.push(std::make_unique<guik::LambdaCommand>("Step 3", [&]() { val = 3; }, [&]() { val = 2; }));

    CHECK(val == 3);
    CHECK(stack.cursor() == 3);
    CHECK(stack.descriptions() == std::vector<std::string>{"Step 1", "Step 2", "Step 3"});

    CHECK(stack.jumpTo(1));
    CHECK(val == 1);
    CHECK(stack.cursor() == 1);

    CHECK(stack.jumpTo(0));
    CHECK(val == 0);
    CHECK(stack.cursor() == 0);

    CHECK(stack.jumpTo(3));
    CHECK(val == 3);
    CHECK(stack.cursor() == 3);

    CHECK_FALSE(stack.jumpTo(3));
}

TEST_CASE("ExpandableMenu opens cascading submenu on hover and triggers submenu action", "[widgets][menu]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    auto offscreen = std::make_unique<guik::OffscreenSdfRenderer>();
    auto* off_ptr = offscreen.get();
    app.setRenderer(std::move(offscreen));

    auto* win = app.windows().createWindow({
        .title = "menu submenu test",
        .size = {800, 600},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });

    auto* menu = win->rootWidget()->emplaceChild<guik::ExpandableMenu>(&app);
    int jumped_to = -1;
    menu->setItems({
        {"undo", "Undo", "", "", true, false, false, {}, {}},
        {"history", "History", "", "", true, false, false, {
            {"h0", "Initial state", "", "", true, false, false, {}, [&]() { jumped_to = 0; }},
            {"h1", "Set pin", "", "", true, true, false, {}, [&]() { jumped_to = 1; }},
        }, {}},
    });
    menu->openAt({40.0f, 40.0f});
    app.pumpOnce(16.0f);
    win->renderFrame(*off_ptr, app.tokens());

    const guik::RectF box = menu->menuRect();
    // Hover second row ("History") to open cascading submenu
    guik::PointerEvent mv{};
    mv.kind = guik::PointerEventKind::Move;
    mv.pos = {box.x + 24.0f, box.y + 6.0f + 28.0f + 12.0f};
    menu->onPointerEvent(mv);
    app.pumpOnce(200.0f);
    win->renderFrame(*off_ptr, app.tokens());

    // Click first row ("Initial state") inside submenu
    guik::PointerEvent mvSub{};
    mvSub.kind = guik::PointerEventKind::Move;
    mvSub.pos = {box.right() + 24.0f, box.y + 6.0f + 28.0f + 12.0f};
    menu->onPointerEvent(mvSub);

    guik::PointerEvent clk{};
    clk.kind = guik::PointerEventKind::Down;
    clk.button = guik::PointerButton::Left;
    clk.pos = mvSub.pos;
    menu->onPointerEvent(clk);

    CHECK(jumped_to == 0);
    CHECK_FALSE(menu->isOpen());
}

TEST_CASE("MapView supports route polyline, marker clicks, and dragging drop_pin", "[widgets][map]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    auto offscreen = std::make_unique<guik::OffscreenSdfRenderer>();
    auto* off_ptr = offscreen.get();
    app.setRenderer(std::move(offscreen));

    auto* win = app.windows().createWindow({
        .title = "map interactions test",
        .size = {800, 600},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });

    auto* map = win->contentHost()->emplaceChild<guik::MapView>(&app);
    map->style().flex_grow = 1.0f;
    map->setCenter(-29.718, -53.715, 14.0);
    map->setMarkers({
        {-29.718, -53.715, 2, true, "Santa Maria"},
    });
    map->setRoutePath({
        {-29.717, -53.713},
        {-29.719, -53.717},
    }, true);
    map->setDropPin(guik::GeoPin{"Pin", -29.718, -53.720});
    win->renderFrame(*off_ptr, app.tokens());

    double clicked_marker_lat = 0.0;
    map->onMarkerClicked.connect([&](double lat, double) { clicked_marker_lat = lat; });

    // Click blue marker -> emits onMarkerClicked without falling through to onMapClicked
    const guik::Vec2F msp = map->latLonToScreen(-29.718, -53.715);
    guik::PointerEvent ev{};
    ev.kind = guik::PointerEventKind::Down;
    ev.button = guik::PointerButton::Left;
    ev.pos = msp;
    map->onPointerEvent(ev);
    ev.kind = guik::PointerEventKind::Up;
    map->onPointerEvent(ev);
    CHECK(clicked_marker_lat == Catch::Approx(-29.718));

    // Drag red drop_pin -> updates pin coordinates and emits onDropPinDragged
    double dragged_lat = 0.0;
    double dragged_lon = 0.0;
    map->onDropPinDragged.connect([&](double lat, double lon) {
        dragged_lat = lat;
        dragged_lon = lon;
    });
    const guik::Vec2F psp = map->latLonToScreen(-29.718, -53.720);
    ev.kind = guik::PointerEventKind::Down;
    ev.pos = {psp.x, psp.y - 20.0f};
    map->onPointerEvent(ev);
    ev.kind = guik::PointerEventKind::Move;
    ev.pos = {psp.x + 40.0f, psp.y - 40.0f};
    map->onPointerEvent(ev);
    ev.kind = guik::PointerEventKind::Up;
    map->onPointerEvent(ev);
    CHECK(dragged_lat != 0.0);
    CHECK(dragged_lon != 0.0);
}

TEST_CASE("TitleBar brand hover highlights text without pill rect and ScrollView preserves bar heights", "[widgets][layout][titlebar]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    auto off = std::make_unique<guik::OffscreenSdfRenderer>();
    auto* off_ptr = off.get();
    app.setRenderer(std::move(off));

    auto* win = app.windows().createWindow({
        .title = "test app",
        .size = {960, 620},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });
    auto* tb = win->titleBar();
    REQUIRE(tb != nullptr);
    auto* host = win->contentHost();
    host->style().direction = guik::FlexDirection::Column;

    auto* row = host->emplaceChild<guik::Widget>(&app);
    row->style().flex_grow = 1.0f;
    row->style().min_height = 0.0f;
    row->style().direction = guik::FlexDirection::Row;

    auto* sidebar = row->emplaceChild<guik::Container>(&app);
    sidebar->style().width = 300.0f;
    sidebar->style().min_height = 0.0f;
    sidebar->style().direction = guik::FlexDirection::Column;

    auto* scroll = sidebar->emplaceChild<guik::ScrollView>(&app);
    scroll->style().flex_grow = 1.0f;
    for (int i = 0; i < 16; ++i) {
        auto* child = scroll->emplaceChild<guik::Container>(&app);
        child->style().height = 60.0f; // 960 dp total > 620 dp window height!
    }

    auto* footer = sidebar->emplaceChild<guik::Container>(&app);
    footer->style().flex_shrink = 0.0f;
    footer->style().padding = guik::Insets::all(10.0f);
    auto* btn = footer->emplaceChild<guik::Button>("Review & Export", guik::ButtonVariant::Primary, &app);
    btn->style().height = 36.0f;

    auto* status = host->emplaceChild<guik::StatusBar>(&app);
    win->renderFrame(*off_ptr, app.tokens());

    CHECK(tb->bounds().h == Catch::Approx(44.0f));
    CHECK(status->bounds().h == Catch::Approx(26.0f));
    CHECK(btn->bounds().h == Catch::Approx(36.0f));
    CHECK(scroll->contentSize().y > scroll->bounds().h);

    // TitleBar hover emits zero background rectangle over brandRect
    guik::DrawList dl;
    const auto brandPos = tb->brandRect().center();
    guik::PointerEvent mv{};
    mv.kind = guik::PointerEventKind::Move;
    mv.pos = brandPos;
    tb->onPointerEvent(mv);
    tb->onRender(dl, app.tokens());
    int rectsInBrand = 0;
    bool brandHighlighted = false;
    for (const auto& cmd : dl.commands()) {
        if (cmd.kind == guik::DrawCmdKind::RoundedBox &&
            std::abs(cmd.rect.x - tb->brandRect().x) < 2.0f &&
            std::abs(cmd.rect.w - tb->brandRect().w) < 2.0f) {
            ++rectsInBrand;
        }
        if (cmd.kind == guik::DrawCmdKind::Text && cmd.text_or_asset == "test app") {
            brandHighlighted = (cmd.fill_color.r == app.tokens().color.text.primary.r &&
                                cmd.fill_color.g == app.tokens().color.text.primary.g &&
                                cmd.fill_color.b == app.tokens().color.text.primary.b);
        }
    }
    CHECK(rectsInBrand == 0);
    CHECK(brandHighlighted);
}

TEST_CASE("AboutDialog renders tabbed About/Third-Party/Licenses view with scrolling and credits", "[widgets][about]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    auto off = std::make_unique<guik::OffscreenSdfRenderer>();
    auto* off_ptr = off.get();
    app.setRenderer(std::move(off));

    auto* win = app.windows().createWindow({
        .title = "exif gui editor",
        .size = {960, 720},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });
    guik::AppWindowShell shell(app, win, true);
    shell.setAboutInfo({
        .app_name = "exif gui editor",
        .subtitle = {},
        .version_text = "v1.0.0",
        .copyright_text = "© 2026 Huilian Patrik Seidel",
        .license_text = "GNU LGPL v3",
        .app_license_body = "GNU Lesser General Public License v3...",
        .third_party = {
            {"ExifTool", "13.59", "Artistic License / GNU GPL v1+", "Copyright (c) Phil Harvey", "Metadata read/write engine"},
            {"stb_image", "Public Domain", "MIT / Public Domain (Unlicense)", "Sean Barrett", "Raster image decode/encode"},
        },
        .tab_about_label = "About",
        .tab_third_party_label = "Third-Party",
        .tab_licenses_label = "Licenses",
    });

    const auto credits = guik::AboutDialog::frameworkCredits();
    REQUIRE(credits.size() >= 7);
    CHECK(credits[0].version == "1.0.0");
    CHECK(credits[0].license == "GNU LGPL v3");
    CHECK(credits[0].copyright.find("Huilian Patrik Seidel") != std::string::npos);
    auto* about = shell.aboutDialog();
    about->open();
    for (int i = 0; i < 15; ++i) app.pumpOnce(16.0f);
    win->renderFrame(*off_ptr, app.tokens());
    CHECK(about->activeTab() == 0);

    // Switch across Third-Party and Licenses tabs via keyboard & verify long license pills stay within card width
    guik::KeyEvent right1{};
    right1.pressed = true;
    right1.scancode = SDL_SCANCODE_RIGHT;
    win->eventRouter().dispatchKey(win->rootWidget(), right1);
    CHECK(about->activeTab() == 1);
    const auto st1 = win->renderFrame(*off_ptr, app.tokens());
    CHECK(st1.glyph_quads > 30);

    const guik::RectF card_r = about->cardRect();
    CHECK(card_r.w <= 624.0f);
    const float unlicenseBadgeW =
        guik::measureLayoutTextWidth(&app, "MIT / Public Domain (Unlicense)", guik::FontFamilyKind::DisplayMono, 11.0f, 500) + 20.0f;
    CHECK(unlicenseBadgeW > 134.0f);
    CHECK(unlicenseBadgeW < card_r.w - 48.0f);

    guik::KeyEvent right2{};
    right2.pressed = true;
    right2.scancode = SDL_SCANCODE_RIGHT;
    win->eventRouter().dispatchKey(win->rootWidget(), right2);
    CHECK(about->activeTab() == 2);
    const auto st2 = win->renderFrame(*off_ptr, app.tokens());
    CHECK(st2.glyph_quads > 20);
    about->close();
}

TEST_CASE("AppearanceSettingsSection exposes only Theme and fractional UI Scale without Corner Radius or Reduced Motion", "[widgets][settings]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    guik::AppearanceSettingsSection sec(&app);
    CHECK(sec.children().size() == 2); // Theme FormField + UI Scale FormField only!
    sec.refreshLabels("Theme", "UI Scale", {"Dark", "Light", "System"});

    guik::Slider* scaleSlider = nullptr;
    auto findSlider = [&](auto& self, const guik::Widget* node) -> void {
        if (!node || scaleSlider) return;
        for (const auto& sc : node->children()) {
            if (auto* s = dynamic_cast<guik::Slider*>(sc.get())) {
                scaleSlider = s;
                return;
            }
            self(self, sc.get());
        }
    };
    findSlider(findSlider, &sec);
    REQUIRE(scaleSlider != nullptr);
    scaleSlider->setValue(1.25, true);
    app.theme().setUiScale(1.25f);
    CHECK(app.tokens().effect.user_ui_scale == Catch::Approx(1.25f));
}
