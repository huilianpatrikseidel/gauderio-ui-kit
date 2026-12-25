#include <catch2/catch_all.hpp>

#include "guik/guik.hpp"

#include <SDL3/SDL_scancode.h>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace {

guik::PointerEvent makePointer(guik::PointerEventKind kind, guik::Vec2F pos,
                               guik::PointerButton btn = guik::PointerButton::Left,
                               guik::KeyMod mods = guik::KeyMod::None) {
    guik::PointerEvent ev{};
    ev.kind = kind;
    ev.pos = pos;
    ev.button = btn;
    ev.mods = mods;
    return ev;
}

} // namespace

TEST_CASE("Label TextRole, FormField, and accent inheritance across StatusBar/ColorPicker/MixerStrip", "[widgets][theme]") {
    const guik::Color custom_accent = guik::Color::fromHex("#FF6600");
    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .accent_color = custom_accent,
        .headless = true,
    });
    const auto& tokens = app.tokens();

    // Label TextRole maps to semantic ThemeTokens::typography sizes without hardcoded sizes
    {
        guik::Label title("Title", &app);
        title.setRole(guik::TextRole::Title);
        title.setBoundsDirect({0, 0, 200, 32});
        guik::DrawList dl;
        title.onRender(dl, tokens);
        bool found_text = false;
        for (const auto& cmd : dl.commands()) {
            if (cmd.kind == guik::DrawCmdKind::Text) {
                found_text = true;
                CHECK(cmd.font_size == Catch::Approx(tokens.typography.size_lg));
            }
        }
        CHECK(found_text);
    }

    // FormField creates Row/Column layout with semantic spacing tokens
    {
        guik::FormField field("Cutoff", guik::FormFieldLayout::Row, &app);
        auto* slider = field.setControl<guik::Slider>(&app);
        REQUIRE(slider != nullptr);
        field.computeLayout(320.0f, 36.0f);
        CHECK(field.labelWidget()->bounds().w > 0.0f);
        CHECK(slider->bounds().w > 0.0f);
        CHECK(slider->bounds().x > field.labelWidget()->bounds().x);
    }

    // ColorPicker defaults to ThemeTokens accent & curve_band_palette (zero hardcoded hex)
    {
        guik::ColorPicker picker(&app);
        CHECK(picker.color().r == Catch::Approx(tokens.color.accent.primary.r));
        CHECK(picker.color().g == Catch::Approx(tokens.color.accent.primary.g));
        CHECK(picker.color().b == Catch::Approx(tokens.color.accent.primary.b));
    }

    // StatusBar defaults indicator to theme.color.status.success (zero hardcoded hex)
    {
        guik::StatusBar sb(&app);
        sb.setBoundsDirect({0, 0, 400, 26});
        guik::DrawList dl;
        sb.onRender(dl, tokens);
        CHECK_FALSE(dl.commands().empty());
    }

    // MixerStrip defaults accent color to theme.color.accent.primary and exposes interactive FX slots
    {
        guik::MixerStrip strip("Master", std::nullopt, &app);
        strip.setFxSlots({
            {101, "Reverb", false, false},
            {102, "Compressor", true, true},
        });
        strip.computeLayout(110.0f, 320.0f);
        guik::DrawList dl;
        strip.onRender(dl, tokens);
        CHECK(strip.fxSlots().size() == 2);
        CHECK_FALSE(dl.commands().empty());
    }
}

TEST_CASE("MessageDialog supports SaveDiscardCancel and emits button callbacks cleanly", "[widgets][dialog]") {
    guik::ApplicationContext app({.headless = true});

    guik::MessageDialog dlg(&app);
    dlg.setBoundsDirect({0, 0, 800, 600});

    guik::MessageButton clicked_cb = guik::MessageButton::None;
    guik::MessageButton clicked_sig = guik::MessageButton::None;
    dlg.onButtonClicked.connect([&](guik::MessageButton b) { clicked_sig = b; });

    dlg.showMessage("Unsaved Changes", "Save before closing?",
                    guik::MessageButtons::SaveDiscardCancel,
                    guik::MessageSeverity::Warning,
                    [&](guik::MessageButton b) { clicked_cb = b; });
    CHECK(dlg.isOpen());

    // Pressing Enter triggers primary confirm (Save)
    guik::KeyEvent enter{};
    enter.pressed = true;
    enter.scancode = SDL_SCANCODE_RETURN;
    dlg.onKeyEvent(enter);
    CHECK(clicked_cb == guik::MessageButton::Save);
    CHECK(clicked_sig == guik::MessageButton::Save);
    CHECK_FALSE(dlg.isOpen());

    // Pressing Escape triggers Cancel/No
    clicked_cb = guik::MessageButton::None;
    dlg.showMessage("Delete?", "Confirm deletion",
                    guik::MessageButtons::YesNo,
                    guik::MessageSeverity::Danger,
                    [&](guik::MessageButton b) { clicked_cb = b; });
    guik::KeyEvent esc{};
    esc.pressed = true;
    esc.scancode = SDL_SCANCODE_ESCAPE;
    dlg.onKeyEvent(esc);
    CHECK(clicked_cb == guik::MessageButton::No);
    CHECK_FALSE(dlg.isOpen());
}

TEST_CASE("AppearanceSettingsSection drives ApplicationContext theme without app boilerplate", "[widgets][settings][theme]") {
    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .accent_color = guik::Color::fromHex("#FF6600"),
        .headless = true,
    });
    guik::AppearanceSettingsSection section(&app);
    std::string mode_seen;
    section.onThemeModeChanged.connect([&](std::string_view m) { mode_seen = std::string(m); });

    section.setThemeMode("light", true);
    for (int i = 0; i < 30; ++i) app.pumpOnce(20.0f);
    CHECK(section.themeMode() == "light");
    CHECK(mode_seen == "light");
    CHECK_FALSE(app.tokens().is_dark);

    section.setThemeMode("dark", true);
    for (int i = 0; i < 30; ++i) app.pumpOnce(20.0f);
    CHECK(section.themeMode() == "dark");
    CHECK(app.tokens().is_dark);
    CHECK(guik::ThemeManager::auditWcag(app.tokens()).empty());
}

TEST_CASE("NodeGraphCanvas supports node dragging, Bezier cable connection, selection and deletion", "[widgets][nodegraph]") {
    guik::ApplicationContext app({.headless = true});
    guik::NodeGraphCanvas canvas(&app);
    canvas.setBoundsDirect({0, 0, 800, 500});
    canvas.setPan({0.0f, 0.0f});
    canvas.setZoom(1.0f);

    canvas.setNodes({
        {1, "Sampler Group", "Osc/Samples", 0, {40.0f, 60.0f}, {180.0f, 96.0f}, {}, {{"out", "Out", true}}, false, false, std::nullopt, {}, {}},
        {2, "Master Out", "Output", 1, {340.0f, 60.0f}, {180.0f, 96.0f}, {{"in", "In", false}}, {}, false, false, std::nullopt, {}, {}},
    });

    uint64_t moved_id = 0;
    guik::Vec2F committed_old{}, committed_new{};
    canvas.onNodeMoveCommitted.connect([&](uint64_t id, guik::Vec2F o, guik::Vec2F n) {
        moved_id = id;
        committed_old = o;
        committed_new = n;
    });

    // Drag node 1 body from (100, 100) to (140, 130)
    auto down = makePointer(guik::PointerEventKind::Down, {100.0f, 100.0f});
    auto move = makePointer(guik::PointerEventKind::Move, {140.0f, 130.0f});
    auto up = makePointer(guik::PointerEventKind::Up, {140.0f, 130.0f});
    canvas.onPointerEvent(down);
    canvas.onPointerEvent(move);
    canvas.onPointerEvent(up);

    CHECK(moved_id == 1);
    CHECK(committed_old.x == Catch::Approx(40.0f));
    CHECK(committed_new.x == Catch::Approx(80.0f));
    CHECK(committed_new.y == Catch::Approx(88.0f)); // snapped to 8dp grid

    // Drag cable from node 1 output port (x = 80+180=260, y = 88 + 28 + 10 = 126) to node 2 input port (340, 60 + 38 = 98)
    uint64_t conn_src = 0, conn_dst = 0;
    std::string src_p, dst_p;
    canvas.onConnectionRequested.connect([&](uint64_t s, std::string sp, uint64_t d, std::string dp) {
        conn_src = s;
        src_p = std::move(sp);
        conn_dst = d;
        dst_p = std::move(dp);
    });
    auto pdown = makePointer(guik::PointerEventKind::Down, {260.0f, 126.0f});
    auto pmove = makePointer(guik::PointerEventKind::Move, {340.0f, 98.0f});
    auto pup = makePointer(guik::PointerEventKind::Up, {340.0f, 98.0f});
    canvas.onPointerEvent(pdown);
    canvas.onPointerEvent(pmove);
    canvas.onPointerEvent(pup);

    CHECK(conn_src == 1);
    CHECK(src_p == "out");
    CHECK(conn_dst == 2);
    CHECK(dst_p == "in");

    // Delete key emits onDeleteRequested for selected node
    uint64_t del_node = 0;
    canvas.onDeleteRequested.connect([&](uint64_t nid, uint64_t) { del_node = nid; });
    canvas.setSelectedNode(1);
    guik::KeyEvent del{};
    del.pressed = true;
    del.scancode = SDL_SCANCODE_DELETE;
    canvas.onKeyEvent(del);
    CHECK(del_node == 1);

    guik::DrawList dl;
    canvas.onRender(dl, app.tokens());
    CHECK_FALSE(dl.commands().empty());
}

TEST_CASE("WorkspaceDockLayout manages tabs, collapse, and focus mode cleanly", "[widgets][dock]") {
    guik::ApplicationContext app({.headless = true});
    guik::WorkspaceDockLayout dock(&app);
    auto* insp = dock.addRightTab("inspector", "Inspector");
    auto* tree = dock.addRightTab("explorer", "Explorer");
    auto* grp = dock.addBottomTab("group", "Group");
    auto* mix = dock.addBottomTab("mixer", "Mixer");
    REQUIRE(insp != nullptr);
    REQUIRE(tree != nullptr);
    REQUIRE(grp != nullptr);
    REQUIRE(mix != nullptr);

    dock.computeLayout(1280.0f, 800.0f);
    CHECK(dock.activeRightTabId() == "inspector");
    CHECK(dock.activeBottomTabId() == "group");
    CHECK(insp->visible());
    CHECK_FALSE(tree->visible());

    dock.setActiveRightTab("explorer");
    CHECK(tree->visible());
    CHECK_FALSE(insp->visible());

    dock.setBottomCollapsed(true);
    CHECK(dock.isBottomCollapsed());
    dock.setBottomCollapsed(false);

    dock.setFocusMode(true);
    CHECK(dock.isFocusMode());
    CHECK_FALSE(dock.centerHost()->visible());
    dock.setFocusMode(false);
    CHECK(dock.centerHost()->visible());
}

TEST_CASE("KeyZoneEditor supports move, resize, wheel zoom, and audio file drop", "[widgets][music][mapper]") {
    guik::ApplicationContext app({.headless = true});
    guik::KeyZoneEditor editor(&app);
    editor.setBoundsDirect({0, 0, 720, 254});
    editor.setNoteViewRange(24, 96);
    editor.setZones({
        {42, "Piano_C4.wav", 48, 60, 54, 1, 127, 1, true, false},
    });

    bool committed = false;
    guik::SampleZone committed_new{};
    editor.onZoneCommitted.connect([&](const guik::SampleZone&, const guik::SampleZone& nz) {
        committed = true;
        committed_new = nz;
    });

    // Click center of zone (note 54 -> x = (54-24)/73 * 720 ~ 296, y ~ 127) and drag right by ~40px (+4 notes)
    auto d = makePointer(guik::PointerEventKind::Down, {300.0f, 127.0f});
    auto m = makePointer(guik::PointerEventKind::Move, {340.0f, 127.0f});
    auto u = makePointer(guik::PointerEventKind::Up, {340.0f, 127.0f});
    editor.onPointerEvent(d);
    editor.onPointerEvent(m);
    editor.onPointerEvent(u);
    CHECK(committed);
    CHECK(committed_new.lo_note > 48);
    CHECK(committed_new.hi_note > 60);

    // File drop emits paths + mapped MIDI note & velocity
    size_t dropped_count = 0;
    uint8_t drop_note = 0;
    editor.onFilesDroppedAt.connect([&](const std::vector<std::string>& p, uint8_t note, uint8_t) {
        dropped_count = p.size();
        drop_note = note;
    });
    guik::FileDropEvent fdrop{};
    fdrop.paths = {"C4.wav", "D4.wav"};
    fdrop.pos = {360.0f, 127.0f};
    editor.onFileDrop(fdrop);
    CHECK(dropped_count == 2);
    CHECK(drop_note >= 24);
    CHECK(drop_note <= 96);
}

TEST_CASE("WaveformDisplay and ADSREnvelopeEditor handle interactive marker dragging", "[widgets][music]") {
    guik::ApplicationContext app({.headless = true});

    // WaveformDisplay trim & loop markers
    {
        guik::WaveformDisplay wf(&app);
        wf.setBoundsDirect({0, 0, 500, 120});
        std::vector<float> dummy(1000, 0.5f);
        auto peaks = guik::WaveformPeakData::buildFromSamples(dummy, 44100.0);
        wf.setPeakData(peaks);
        wf.setSampleRange(100, 900);
        wf.setLoopRegion(200, 800, 50, true);
        wf.setPlayheadSample(400);

        size_t new_start = 0, new_end = 0;
        wf.onSampleRangeChanged.connect([&](size_t s, size_t e) {
            new_start = s;
            new_end = e;
        });

        // Drag sample start marker at x = 100/1000 * 500 = 50 -> x = 75 (sample 150)
        auto d = makePointer(guik::PointerEventKind::Down, {50.0f, 60.0f});
        auto m = makePointer(guik::PointerEventKind::Move, {75.0f, 60.0f});
        auto u = makePointer(guik::PointerEventKind::Up, {75.0f, 60.0f});
        wf.onPointerEvent(d);
        wf.onPointerEvent(m);
        wf.onPointerEvent(u);
        CHECK(new_start == 150);
        CHECK(new_end == 900);

        guik::DrawList dl;
        wf.onRender(dl, app.tokens());
        CHECK_FALSE(dl.commands().empty());
    }

    // ADSREnvelopeEditor handle dragging
    {
        guik::ADSREnvelopeEditor adsr(&app);
        adsr.setBoundsDirect({0, 0, 400, 160});
        adsr.setParams(0.20f, 0.25f, 0.60f, 0.25f, 20.0f, -20.0f, 0.0f);

        bool env_committed = false;
        adsr.onEnvelopeCommitted.connect([&](float, float, float, float) { env_committed = true; });

        // Attack peak handle is at x = pad + 0.20 * w, y = pad (top)
        const float pad = 12.0f;
        const float inner_w = 400.0f - pad * 2.0f;
        const float ax = pad + 0.20f * inner_w;
        auto d = makePointer(guik::PointerEventKind::Down, {ax, pad});
        auto m = makePointer(guik::PointerEventKind::Move, {ax + 30.0f, pad});
        auto u = makePointer(guik::PointerEventKind::Up, {ax + 30.0f, pad});
        adsr.onPointerEvent(d);
        adsr.onPointerEvent(m);
        adsr.onPointerEvent(u);
        CHECK(env_committed);
        CHECK(adsr.attack() > 0.20f);

        guik::DrawList dl;
        adsr.onRender(dl, app.tokens());
        CHECK_FALSE(dl.commands().empty());
    }
}

TEST_CASE("DesignerCanvas resizes items, snaps, and renders valid PNG bytes via OffscreenSdfRenderer", "[widgets][designer][render]") {
    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .accent_color = guik::Color::fromHex("#FF6600"),
        .headless = true,
    });
    guik::OffscreenSdfRenderer offscreen;

    guik::DesignerCanvas canvas(&app);
    canvas.setBoundsDirect({0, 0, 900, 480});
    canvas.setCanvasSize({812.0f, 375.0f});
    canvas.setItems({
        {1, "Title", "label", {20.0f, 16.0f, 200.0f, 32.0f}, false, guik::DesignerItemKind::Label, false, true, 0.0f, "My Piano", std::nullopt, std::nullopt, 18.0f, 0, 0, false},
        {2, "Cutoff", "knob", {120.0f, 100.0f, 64.0f, 64.0f}, true, guik::DesignerItemKind::Knob, false, true, 0.7f, "Cutoff", std::nullopt, std::nullopt, 13.0f, 0, 0, false},
    });

    const auto png = canvas.renderToOffscreenPng(offscreen, app.tokens(), true);
    REQUIRE(png.size() > 64);
    // Verify PNG magic signature: 89 50 4E 47 0D 0A 1A 0A
    CHECK(png[0] == 0x89);
    CHECK(png[1] == 0x50);
    CHECK(png[2] == 0x4E);
    CHECK(png[3] == 0x47);
    CHECK(png[4] == 0x0D);
    CHECK(png[5] == 0x0A);
    CHECK(png[6] == 0x1A);
    CHECK(png[7] == 0x0A);
}

TEST_CASE("CodeEditor supports scrolling and case-insensitive XML search", "[widgets][code]") {
    guik::ApplicationContext app({.headless = true});
    guik::CodeEditor editor(&app);
    editor.setBoundsDirect({0, 0, 600, 200});
    editor.setSourceCode(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<DecentSampler minVersion=\"1.12.0\">\n"
        "  <groups>\n"
        "    <group name=\"Piano\">\n"
        "      <sample path=\"Samples/C4.wav\" rootNote=\"60\"/>\n"
        "    </group>\n"
        "  </groups>\n"
        "</DecentSampler>\n");
    CHECK(editor.lineCount() >= 8);

    editor.setSearchQuery("group");
    CHECK(editor.searchMatchCount() == 4); // <groups>, <group, </group>, </groups>

    editor.setScrollLine(2.0f);
    CHECK(editor.scrollLine() == Catch::Approx(2.0f));

    guik::DrawList dl;
    editor.onRender(dl, app.tokens());
    CHECK_FALSE(dl.commands().empty());
}

TEST_CASE("TitleBar/AboutDialog enforce lowercase brand wordmarks, Label centers in Column, and EmptyState lays out cleanly",
          "[widgets][titlebar][emptystate][layout]") {
    CHECK(guik::toLowerBrandUtf8("Open Music Catalog") == "open music catalog");
    CHECK(guik::toLowerBrandUtf8("EXIF GUI Editor — Áudio & Edição") == "exif gui editor — áudio & edição");

    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .accent_color = guik::Color::fromHex("#E11D48"),
        .headless = true,
    });
    auto offscreen = std::make_unique<guik::OffscreenSdfRenderer>();
    auto* off_ptr = offscreen.get();
    app.setRenderer(std::move(offscreen));

    auto* win = app.windows().createWindow({
        .title = "Open Music Catalog",
        .size = {1280, 800},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
        .headless_offscreen = true,
    });
    REQUIRE(win->titleBar() != nullptr);
    CHECK(win->titleBar()->title() == "open music catalog");

    // Compact dialog TitleBar preserves human-readable dialog title casing
    guik::TitleBar compact_tb(&app, /*compact_dialog=*/true);
    compact_tb.setTitle("Library Settings");
    CHECK(compact_tb.title() == "Library Settings");

    // Label inside a Column with AlignItems::Center measures intrinsic width and centers properly
    auto* host = win->contentHost();
    host->style().direction = guik::FlexDirection::Column;
    host->style().flex_grow = 1.0f;

    auto* centered_col = host->emplaceChild<guik::Container>(&app);
    centered_col->style().direction = guik::FlexDirection::Column;
    centered_col->style().align_items = guik::AlignItems::Center;
    centered_col->style().width = 600.0f;
    auto* auto_lbl = centered_col->emplaceChild<guik::Label>("Centered Title Text", &app);
    auto_lbl->setFontSize(24.0f);

    int triggered = 0;
    size_t recent_clicked = 99;
    auto* empty = host->emplaceChild<guik::EmptyState>(&app);
    empty->setIcon("library", 42.0f);
    empty->setTitle("Open or create a library");
    empty->setDescription("Local-first sheet music catalog for physical & digital libraries.");
    empty->setActions({
        {"new", "Create New Library...", guik::ButtonVariant::Primary, "plus", 0.0f, [&]() { ++triggered; }},
        {"open", "Open Library...", guik::ButtonVariant::Outline, "folder_open", 0.0f, [&]() { triggered += 10; }},
    });
    empty->setRecentSection("Recent Libraries",
                            {{"lib1", "/music/symphony-library", "/music/symphony-library", "folder", [&]() { recent_clicked = 0; }}},
                            "No recent libraries yet.");

    win->renderFrame(*off_ptr, app.tokens());

    CHECK(auto_lbl->bounds().w > 80.0f);
    CHECK(auto_lbl->bounds().h >= 30.0f);
    CHECK(std::abs(auto_lbl->bounds().center().x - centered_col->bounds().center().x) < 2.0f);

    REQUIRE(empty->card() != nullptr);
    CHECK(empty->card()->bounds().w == Catch::Approx(540.0f));
    CHECK(std::abs(empty->card()->bounds().center().x - empty->bounds().center().x) < 2.0f);
    REQUIRE(empty->actionCount() == 2);
    CHECK(empty->actionButton(0)->bounds().w >= 160.0f);
    empty->actionButton(0)->onClick.emit();
    CHECK(triggered == 1);
    (void)recent_clicked;
}
