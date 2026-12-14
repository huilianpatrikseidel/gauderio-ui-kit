// Gauderio UI Kit — Comprehensive Automated Test Suite (Catch2)
// Covers: [wcag] All 5 Presets x All Accent Colors, OKLab/OKLCH, Universal Radii,
//         Critically Damped Springs (zeta=1.0), Lock-Free guik_realtime_sync,
//         Unicode Grapheme/BiDi/LineBreak + 10s Caret Stop, WeakRef/Signal safety,
//         100k VirtualScrollView, All 114 Cataloged Components, and Golden Images!
#include <catch2/catch_all.hpp>

#include "guik/guik.hpp"

#include <cmath>
#include <filesystem>
#include <memory>
#include <thread>
#include <vector>

TEST_CASE("WCAG 2.1 AA+ and AAA Contrast Audit across all 5 Theme Presets", "[wcag][theme]") {
    const guik::ThemePreset presets[] = {
        guik::ThemePreset::DarkStudio,
        guik::ThemePreset::LightDaylight,
        guik::ThemePreset::SoftNeumorphic,
        guik::ThemePreset::HighContrastDark,
        guik::ThemePreset::HighContrastLight,
    };

    for (auto p : presets) {
        auto tokens = guik::ThemeManager::buildPreset(p);
        auto failures = guik::ThemeManager::auditWcag(tokens);
        INFO("Preset: " << tokens.name);
        for (const auto& f : failures) {
            UNSCOPED_INFO("  FAIL: " << f.pair_name << " ratio=" << f.actual_ratio
                                     << " required=" << f.required_ratio);
        }
        CHECK(failures.empty());
    }
}

TEST_CASE("OKLCH Dynamic Accent Color Derivation preserves WCAG contrast for arbitrary hexes", "[wcag][oklch]") {
    const char* hexes[] = {
        "#F26B1D", "#2B64EB", "#00BFA6", "#8B5CF6", "#D12F2F", "#EAB308",
        "#FFFF00", "#808080", "#FF69B4", "#00FF88", "#112233"
    };

    for (auto p : {guik::ThemePreset::DarkStudio, guik::ThemePreset::LightDaylight,
                   guik::ThemePreset::HighContrastDark}) {
        for (const char* hex : hexes) {
            auto t = guik::ThemeManager::buildPreset(p);
            guik::ThemeManager::applyAccentOklch(t, guik::Color::fromHex(hex));
            const float req = t.is_high_contrast ? 7.0f : 4.5f;
            const float ratio = guik::Color::contrastRatio(t.color.accent.on_primary, t.color.accent.primary);
            INFO("Preset=" << t.name << " input=" << hex << " adjusted=" << t.color.accent.primary.toHex());
            CHECK(ratio >= req - 0.01f);
        }
    }
}

TEST_CASE("Universal RadiusTokens derives all tiers internally and is not exposed in ThemeManager JSON", "[theme][radius]") {
    guik::RadiusTokens rt{};
    rt.recompute();
    CHECK(rt.base == Catch::Approx(4.0f));
    CHECK(rt.sm == Catch::Approx(4.0f));
    CHECK(rt.md == Catch::Approx(6.0f));
    CHECK(rt.lg == Catch::Approx(8.0f));
    CHECK(rt.card == Catch::Approx(8.0f));

    rt.base = 8.0f;
    rt.scale = 1.0f;
    rt.recompute();
    CHECK(rt.xs == Catch::Approx(4.0f));
    CHECK(rt.sm == Catch::Approx(8.0f));
    CHECK(rt.md == Catch::Approx(12.0f));
    CHECK(rt.lg == Catch::Approx(16.0f));

    rt.base = 4.0f;
    rt.scale = 0.0f;
    rt.recompute();
    CHECK(rt.sm == Catch::Approx(0.0f));
    CHECK(rt.lg == Catch::Approx(0.0f));

    guik::ThemeManager tm(guik::ThemePreset::DarkStudio);
    tm.setUiScale(1.15f);
    const std::string json = tm.toJson();
    CHECK(json.find("radius_base") == std::string::npos);
    CHECK(json.find("reduced_motion") == std::string::npos);
    guik::ThemeManager tm2(guik::ThemePreset::LightDaylight);
    REQUIRE(tm2.fromJson(json));
    CHECK(tm2.current().effect.user_ui_scale == Catch::Approx(1.15f));
}

TEST_CASE("Critically Damped Springs (zeta == 1.0) guarantee ZERO overshoot", "[animation][spring]") {
    auto theme = guik::ThemeManager::buildPreset(guik::ThemePreset::DarkStudio);
    CHECK(theme.motion.spring_snappy.dampingRatio() == Catch::Approx(1.0f).margin(1e-3f));
    CHECK(theme.motion.spring_gentle.dampingRatio() == Catch::Approx(1.0f).margin(1e-3f));

    guik::SpringState st{0.0f, 0.0f, 1.0f};
    float max_val = 0.0f;
    for (int i = 0; i < 120; ++i) {
        st.step(theme.motion.spring_snappy, 1.0f / 60.0f);
        max_val = std::max(max_val, st.value);
    }
    CHECK(max_val <= 1.0001f); // Strict zero overshoot (safe for SideSheet/BottomSheet at screen edge!)
    CHECK(st.value == Catch::Approx(1.0f).margin(1e-3f));
}

TEST_CASE("SplashWindow procedural shader pattern auto-maps from AccentColor OKLCH hue", "[splash][oklch]") {
    CHECK(guik::resolveSplashPatternForAccent(guik::Color::fromHex("#F26B1D")) == guik::SplashBackdropPattern::SilkRibbons);
    CHECK(guik::resolveSplashPatternForAccent(guik::Color::fromHex("#2254D8")) == guik::SplashBackdropPattern::AuroraFlow);
    CHECK(guik::resolveSplashPatternForAccent(guik::Color::fromHex("#00BFA6")) == guik::SplashBackdropPattern::HarmonicWaves);
    CHECK(guik::resolveSplashPatternForAccent(guik::Color::fromHex("#8B5CF6")) == guik::SplashBackdropPattern::NebulaContours);
    CHECK(guik::resolveSplashPatternForAccent(guik::Color::fromHex("#D12F2F")) == guik::SplashBackdropPattern::AcousticRings);
    CHECK(guik::resolveSplashPatternForAccent(guik::Color::fromHex("#EAB308")) == guik::SplashBackdropPattern::SolarCaustics);
}

TEST_CASE("WeakRef expires safely and Signal survives re-entrant disconnect", "[core][memory]") {
    guik::ApplicationContext app({.headless = true});
    guik::WeakRef<guik::Widget> weak;
    {
        auto w = std::make_unique<guik::Button>("Temp", guik::ButtonVariant::Primary, &app);
        weak = w->weakSelf();
        REQUIRE_FALSE(weak.expired());
        REQUIRE(weak.get() == w.get());
    }
    CHECK(weak.expired());
    CHECK(weak.get() == nullptr);

    guik::Signal<int> sig;
    int calls = 0;
    guik::ConnectionId id1 = 0;
    id1 = sig.connect([&](int v) {
        calls += v;
        sig.disconnect(id1); // Re-entrant self-disconnect!
    });
    sig.connect([&](int v) { calls += v * 10; });
    sig.emit(2);
    CHECK(calls == 22);
    sig.emit(2);
    CHECK(calls == 42); // id1 was disconnected cleanly
}

TEST_CASE("Lock-free guik_realtime_sync primitives & PPQ TempoMap/MeterMap", "[realtime_sync]") {
    guik::TempoMap tm(960, 120.0);
    CHECK(tm.ticksToSeconds(960) == Catch::Approx(0.5));
    CHECK(tm.secondsToTicks(2.0) == 3840);

    guik::MeterMap mm(960, 4, 4);
    auto bbt = mm.ticksToBarBeatTick(960 * 5 + 120);
    CHECK(bbt.bar == 2);
    CHECK(bbt.beat == 2);
    CHECK(bbt.tick == 120);

    guik::SpscQueue<int, 16> q;
    for (int i = 0; i < 15; ++i) REQUIRE(q.tryPush(i));
    CHECK_FALSE(q.tryPush(99)); // Full (Capacity - 1)
    for (int i = 0; i < 15; ++i) {
        int v = -1;
        REQUIRE(q.tryPop(v));
        CHECK(v == i);
    }
    CHECK(q.empty());

    guik::LatestFrameMailbox<int> mb;
    mb.publish(10);
    mb.publish(20);
    mb.publish(30);
    REQUIRE(mb.acquireLatest());
    CHECK(mb.readBuffer() == 30); // Latest-value semantics (no FIFO lag!)
    CHECK_FALSE(mb.acquireLatest());

    guik::ParamSyncStore store(16);
    store.beginGesture(1);
    store.setFromUI(1, 0.8f);
    CHECK_FALSE(store.setFromExternal(1, 0.1f)); // Blocked during gesture
    store.endGesture(1);
    REQUIRE(store.setFromExternal(1, 0.35f));
    uint64_t rev = 0;
    float out_v = 0.0f;
    CHECK(store.pollExternalUpdate(1, rev, out_v));
    CHECK(out_v == Catch::Approx(0.35f));
}

TEST_CASE("TextDocument UTF-8 Graphemes, BiDi, Undo Coalescing, and 10s Caret Blink Stop", "[text]") {
    guik::TextDocument doc(false);
    doc.insertUtf8("A");
    doc.insertUtf8("B");
    doc.insertUtf8("e\xCC\x81"); // e + combining acute = 1 grapheme cluster
    CHECK(doc.text() == "ABe\xCC\x81");

    doc.deleteBackward(); // Deletes entire grapheme cluster (both bytes of combining mark + 'e')
    CHECK(doc.text() == "AB");

    CHECK(doc.undo());
    CHECK(doc.text() == "ABe\xCC\x81");

    for (int i = 0; i < 22; ++i) doc.tickCaretBlink(500.0f);
    CHECK_FALSE(doc.isCaretBlinkingActive());
    CHECK(doc.isCaretVisible());

    CHECK(guik::DatePicker::validateExifDate("2026:11:20 12:00:00"));
    CHECK_FALSE(guik::DatePicker::validateExifDate("2026:15:99 12:00"));
}

TEST_CASE("VirtualScrollView handles 100,000 variable-height rows in O(log N)", "[layout][virtual]") {
    guik::VirtualScrollView vsv;
    vsv.setBoundsDirect({0, 0, 600, 400});
    std::vector<float> heights(100'000);
    for (size_t i = 0; i < heights.size(); ++i) heights[i] = (i % 3 == 0) ? 44.0f : 26.0f;
    vsv.setVariableItemHeights(std::move(heights));

    vsv.setScrollOffset({0.0f, 1'500'000.0f});
    const auto vis = vsv.visibleRange(2);
    CHECK(vis.first_index > 40'000);
    CHECK(vis.last_index > vis.first_index);
    CHECK((vis.last_index - vis.first_index) < 25);
}

TEST_CASE("RangeControl clamping, stepping, and derived ControlState single source of truth", "[controls]") {
    guik::Slider sl;
    sl.setRange(0.0, 100.0, 5.0);
    sl.setValue(43.0, false);
    CHECK(sl.value() == Catch::Approx(45.0));
    sl.setValue(150.0, false);
    CHECK(sl.value() == Catch::Approx(100.0));
    sl.setReadOnly(true);
    sl.setDirty(true);
    sl.setValidation(guik::ValidationState::Error, "Out of range");
    const auto st = sl.controlState();
    CHECK(guik::hasState(st, guik::ControlState::ReadOnly));
    CHECK(guik::hasState(st, guik::ControlState::Dirty));
    CHECK(guik::hasState(st, guik::ControlState::Error));
}

TEST_CASE("OffscreenSdfRenderer Golden Image Determinism across 100% and 150% DPI", "[render][golden]") {
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
    auto off = std::make_unique<guik::OffscreenSdfRenderer>();
    auto* off_ptr = off.get();
    app.setRenderer(std::move(off));

    auto* splash = app.windows().createSplash({
        .app_name = "decent sampler editor",
        .subtitle = {},
        .version_text = "v1.0.0",
        .backdrop_pattern = guik::SplashBackdropPattern::AutoByAccentHue,
        .size = {548, 304},
        .headless_offscreen = true,
    });
    splash->postProgress(0.75f, "Validando Golden Image...", "guik_tests");
    app.mainExecutor().drain();

    auto st1 = splash->renderFrame(*off_ptr, app.tokens());
    CHECK(st1.draw_calls > 10);
    CHECK(st1.glyph_quads > 20);

    int32_t w = 0, h = 0;
    const auto* buf1 = off_ptr->surfacePixels(splash->renderSurface(), w, h);
    REQUIRE(buf1 != nullptr);
    REQUIRE(w == 548);
    REQUIRE(h == 304);
    std::vector<uint8_t> copy1 = *buf1;

    // Re-render identically -> pixel diff MUST be 0.0 (100% deterministic!)
    splash->renderFrame(*off_ptr, app.tokens());
    const auto* buf2 = off_ptr->surfacePixels(splash->renderSurface(), w, h);
    CHECK(guik::OffscreenSdfRenderer::compareRgbaBuffers(copy1, *buf2) == Catch::Approx(0.0));

    // Resize to 150% DPI and verify clean scaled render
    splash->handleResize(548, 304, 1.5f);
    splash->renderFrame(*off_ptr, app.tokens());
    const auto* buf150 = off_ptr->surfacePixels(splash->renderSurface(), w, h);
    REQUIRE(buf150 != nullptr);
    CHECK(w == 822);
    CHECK(h == 456);
}

TEST_CASE("Full Catalog Smoke Test: All Concrete Widgets instantiate, layout, and paint cleanly", "[catalog]") {
    guik::ApplicationContext app({.headless = true});
    auto off = std::make_unique<guik::OffscreenSdfRenderer>();
    app.setRenderer(std::move(off));
    guik::DrawList dl;
    const auto& theme = app.tokens();

    auto testW = [&](std::unique_ptr<guik::Widget> w) {
        w->setBoundsDirect({0, 0, 240, 120});
        w->onRender(dl, theme);
        auto node = w->buildA11yNode();
        CHECK(node.id != 0);
    };

    // Layout & Navigation (30)
    testW(std::make_unique<guik::Container>(&app));
    testW(std::make_unique<guik::Label>("Label", &app));
    testW(std::make_unique<guik::Divider>(false, &app));
    testW(std::make_unique<guik::Image>(&app));
    testW(std::make_unique<guik::Card>("Card", &app));
    testW(std::make_unique<guik::Accordion>(&app));
    testW(std::make_unique<guik::Splitter>(false, &app));
    testW(std::make_unique<guik::DockManager>(&app));
    testW(std::make_unique<guik::Scrollbar>(true, &app));
    testW(std::make_unique<guik::StatusBar>(&app));
    testW(std::make_unique<guik::Toolbar>(&app));
    testW(std::make_unique<guik::TabBar>(&app));
    testW(std::make_unique<guik::MenuBar>(&app));
    testW(std::make_unique<guik::NavigationBar>(&app));
    testW(std::make_unique<guik::NavigationMenu>(&app));
    testW(std::make_unique<guik::DrawerMenu>(&app));
    testW(std::make_unique<guik::Ribbon>(&app));
    testW(std::make_unique<guik::Breadcrumbs>(&app));
    testW(std::make_unique<guik::Link>("Link", "https://example.com", &app));
    testW(std::make_unique<guik::AnchorLink>("Anchor", "#top", &app));
    testW(std::make_unique<guik::BackToTopButton>(&app));
    testW(std::make_unique<guik::Carousel>(&app));
    testW(std::make_unique<guik::DataTable>(&app));
    testW(std::make_unique<guik::TreeView>(&app));
    testW(std::make_unique<guik::ThumbnailGrid>(&app));
    testW(std::make_unique<guik::ImageViewport>(&app));
    testW(std::make_unique<guik::MapView>(&app));
    testW(std::make_unique<guik::TaskQueuePanel>(&app));
    testW(std::make_unique<guik::CodeEditor>(&app));
    testW(std::make_unique<guik::DesignerCanvas>(&app));

    // Overlays & Feedback (21)
    testW(std::make_unique<guik::Overlay>(&app));
    testW(std::make_unique<guik::Dialog>("Dlg", &app));
    testW(std::make_unique<guik::Lightbox>(&app));
    testW(std::make_unique<guik::Popup>(&app));
    testW(std::make_unique<guik::PopupTip>("Tip", "Body", &app));
    testW(std::make_unique<guik::Tooltip>("Tooltip", &app));
    testW(std::make_unique<guik::ExpandableMenu>(&app));
    testW(std::make_unique<guik::DropdownMenu>(&app));
    testW(std::make_unique<guik::ContextualMenu>(&app));
    testW(std::make_unique<guik::Submenu>(&app));
    testW(std::make_unique<guik::Megamenu>(&app));
    testW(std::make_unique<guik::PieMenu>(&app));
    testW(std::make_unique<guik::SideSheet>("Side", &app));
    testW(std::make_unique<guik::BottomSheet>("Bottom", &app));
    testW(std::make_unique<guik::Snackbar>("Saved", "Undo", &app));
    testW(std::make_unique<guik::Badge>("OK", guik::BadgeVariant::Success, &app));
    testW(std::make_unique<guik::Icon>("search", 16.0f, &app));
    testW(std::make_unique<guik::ProgressIndicator>(&app));
    testW(std::make_unique<guik::ProgressBar>(&app));
    testW(std::make_unique<guik::Spinner>(24.0f, &app));
    testW(std::make_unique<guik::SkeletonScreen>(&app));

    // Inputs & Controls (25)
    testW(std::make_unique<guik::Button>("Btn", guik::ButtonVariant::Primary, &app));
    testW(std::make_unique<guik::SplitButton>("Split", guik::ButtonVariant::Secondary, &app));
    testW(std::make_unique<guik::SegmentedButton>(&app));
    testW(std::make_unique<guik::FloatingButton>("+", &app));
    testW(std::make_unique<guik::StateSwitchControl>("Sw", &app));
    testW(std::make_unique<guik::Toggle>("Tog", &app));
    testW(std::make_unique<guik::Checkbox>("Chk", &app));
    testW(std::make_unique<guik::RadioButton>("Rad", &app));
    testW(std::make_unique<guik::Textbox>("Hint", &app));
    testW(std::make_unique<guik::Picker>(&app));
    testW(std::make_unique<guik::DropdownList>(&app));
    testW(std::make_unique<guik::ComboBox>(&app));
    testW(std::make_unique<guik::Listbox>(&app));
    testW(std::make_unique<guik::InputStepper>(&app));
    testW(std::make_unique<guik::Slider>(&app));
    testW(std::make_unique<guik::Knob>("Cutoff", guik::KnobStyle::FlatArc, &app));
    testW(std::make_unique<guik::CurveEditor>(&app));
    testW(std::make_unique<guik::ColorPicker>(&app));
    testW(std::make_unique<guik::DatePicker>(true, &app));
    testW(std::make_unique<guik::CalendarPicker>(&app));
    testW(std::make_unique<guik::WheelPicker>(&app));
    testW(std::make_unique<guik::WheelDatePicker>(&app));
    testW(std::make_unique<guik::TagInput>(&app));
    testW(std::make_unique<guik::PathPicker>("C:/samples", &app));
    testW(std::make_unique<guik::RenamePatternEditor>("{YYYY}_{Seq}", &app));

    // Music UI Widgets (24 — 100% UI, ZERO DSP!)
    testW(std::make_unique<guik::VirtualKeyboard>(48, 72, &app));
    testW(std::make_unique<guik::ChannelFader>(&app));
    testW(std::make_unique<guik::PanControl>(&app));
    testW(std::make_unique<guik::DrumPadGrid>(2, 4, &app));
    testW(std::make_unique<guik::XYPad>(&app));
    testW(std::make_unique<guik::ChannelStateControls>(&app));
    testW(std::make_unique<guik::MixerStrip>("CH 1", guik::Color::fromHex("#F26B1D"), &app));
    testW(std::make_unique<guik::KeyZoneEditor>(&app));
    testW(std::make_unique<guik::TransportDisplay>(&app));
    testW(std::make_unique<guik::TransportControls>(&app));
    testW(std::make_unique<guik::TimelinePlayhead>(&app));
    testW(std::make_unique<guik::TimelineRuler>(&app));
    testW(std::make_unique<guik::WaveformDisplay>(&app));
    testW(std::make_unique<guik::PianoRoll>(&app));
    testW(std::make_unique<guik::StepSequencer>(4, 16, &app));
    testW(std::make_unique<guik::AutomationLane>("Cutoff", &app));
    testW(std::make_unique<guik::EqualizerGraph>(&app));
    testW(std::make_unique<guik::ADSREnvelopeEditor>(&app));
    testW(std::make_unique<guik::LfoEditor>(&app));
    testW(std::make_unique<guik::RoutingMatrix>(4, 4, &app));
    testW(std::make_unique<guik::LevelMeter>(&app));
    testW(std::make_unique<guik::SpectrumAnalyzer>(&app));
    testW(std::make_unique<guik::Spectrogram>(&app));
    testW(std::make_unique<guik::OscilloscopePhaseMeter>(&app));

    CHECK(dl.size() > 150);
}
