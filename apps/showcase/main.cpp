// Gauderio UI Kit — Interactive Showcase Application (100% UI Exclusive — Zero DSP / Zero Audio I/O!)
// Supports both live interactive desktop window mode AND `--render-preview <dir>` headless PNG verification.
#include "guik/guik.hpp"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

/// Pure mathematical visual mock generator (NO audio, NO DSP, NO sound card!)
/// Drives LevelMeter, SpectrumAnalyzer, Oscilloscope, TransportSnapshot, and WaveformPeakData in showcase.
struct VisualMockFeeder {
    std::shared_ptr<guik::AtomicMeterData> meter_ch1 = std::make_shared<guik::AtomicMeterData>();
    std::shared_ptr<guik::AtomicMeterData> meter_ch2 = std::make_shared<guik::AtomicMeterData>();
    std::shared_ptr<guik::LatestFrameMailbox<guik::SpectrumFrame<>>> spectrum =
        std::make_shared<guik::LatestFrameMailbox<guik::SpectrumFrame<>>>();
    std::shared_ptr<guik::LatestFrameMailbox<guik::ScopeFrame<>>> scope =
        std::make_shared<guik::LatestFrameMailbox<guik::ScopeFrame<>>>();
    std::shared_ptr<guik::TransportSnapshot> transport = std::make_shared<guik::TransportSnapshot>();
    std::shared_ptr<const guik::WaveformPeakData> waveform_peaks;

    VisualMockFeeder() {
        std::vector<float> mock_wave(96000);
        for (size_t i = 0; i < mock_wave.size(); ++i) {
            const float t = static_cast<float>(i) / 96000.0f;
            const float env = std::exp(-t * 2.2f) * std::min(1.0f, t * 40.0f);
            mock_wave[i] = env * (0.65f * std::sin(t * 220.0f * 6.28318f) +
                                  0.25f * std::sin(t * 660.0f * 6.28318f) +
                                  0.12f * std::sin(t * 1320.0f * 6.28318f));
        }
        waveform_peaks = guik::WaveformPeakData::buildFromSamples(mock_wave, 48000.0, 64);
        step(0.45f);
    }

    void step(float t_sec) {
        const float p1 = -4.0f + 3.5f * std::sin(t_sec * 3.1f);
        const float p2 = -10.5f + 5.0f * std::cos(t_sec * 2.3f);
        meter_ch1->publish(p1, p1 - 5.5f, p1 + 0.2f, p1 > -0.8f);
        meter_ch2->publish(p2, p2 - 6.0f, p2, false);

        auto& sf = spectrum->writeBuffer();
        sf.bin_count = 64;
        for (uint32_t i = 0; i < 64; ++i) {
            const float f = static_cast<float>(i) / 64.0f;
            sf.magnitudes_db[i] = -72.0f + 58.0f * std::exp(-f * 2.1f) *
                                  (0.65f + 0.35f * std::sin(f * 14.0f - t_sec * 4.0f));
        }
        spectrum->publish();

        auto& sc = scope->writeBuffer();
        sc.sample_count = 128;
        sc.phase_correlation = 0.78f;
        for (uint32_t i = 0; i < 128; ++i) {
            const float u = static_cast<float>(i) / 128.0f;
            sc.left[i] = 0.75f * std::sin(u * 12.566f + t_sec * 6.0f);
            sc.right[i] = 0.72f * std::sin(u * 12.566f + t_sec * 6.0f + 0.35f);
        }
        scope->publish();

        const int64_t ppq = static_cast<int64_t>(t_sec * 2.0 * guik::kDefaultPpq) % (guik::kDefaultPpq * 16);
        transport->publish({ppq + guik::kDefaultPpq * 13, 124.0, 48000.0, guik::kDefaultPpq,
                            4, 4, true, false, true, 14.0f, 0});
    }
};

struct ShowcaseUi {
    std::shared_ptr<guik::AppWindowShell> shell;
    guik::Widget* ws_core{nullptr};
    guik::Widget* ws_exif{nullptr};
    guik::Widget* ws_sampler{nullptr};
    guik::Widget* ws_settings{nullptr};
    guik::StatusBar* status_bar{nullptr};
    guik::MixerStrip* strip1{nullptr};
    guik::MixerStrip* strip2{nullptr};
    guik::TransportControls* transport_ctrl{nullptr};
    guik::Label* json_preview{nullptr};
    bool live_mock_playing{false};
    float mock_clock_sec{0.45f};

    void switchWorkspace(std::string_view id) {
        if (ws_core)     ws_core->setVisible(id == "core");
        if (ws_exif)     ws_exif->setVisible(id == "exif");
        if (ws_sampler)  ws_sampler->setVisible(id == "sampler");
        if (ws_settings) ws_settings->setVisible(id == "settings");
    }
};

ShowcaseUi buildShowcaseUi(guik::ApplicationContext& app, guik::Window* win, VisualMockFeeder& mock,
                           bool headless = false) {
    ShowcaseUi ui{};

    // Sober 44dp Custom TitleBar + Built-In AppWindowShell (clickable Brand -> AboutDialog,
    // hover-switching File/Edit/View menus, Settings gear action, auto Win32 dark frame sync!)
    auto* tb = win->titleBar();
    tb->setTitle("decent sampler editor");
    tb->workspaceSwitcher()->setWorkspaces({
        {"sampler",  "1. Sampler Studio"},
        {"exif",     "2. Exif Prototype"},
        {"core",     "3. Core & Inputs"},
        {"settings", "4. Aparência"},
    });
    tb->workspaceSwitcher()->setActiveId("sampler", false);

    ui.shell = std::make_shared<guik::AppWindowShell>(app, win, headless);
    ui.shell->setAboutInfo({
        .app_name = "decent sampler editor",
        .subtitle = "instrument authoring studio",
        .version_text = "v2.0.0",
        .engine_tag = "gauderio ui kit • C++20",
        .copyright_text = "© 2026 Gauderio Audio & UI",
        .license_text = "GPU SDF Renderer • Direct3D 11 • Zero Qt",
        .close_label = "Fechar",
    });
    ui.shell->setSettingsAction("Configurações", [tb]() {
        if (tb->workspaceSwitcher()) {
            tb->workspaceSwitcher()->setActiveId("settings", true);
        }
    });
    ui.shell->setMenus({"File", "Edit", "View"}, [&app, win, tb](size_t idx) {
        std::vector<guik::MenuItem> items;
        if (idx == 0) {
            items.push_back({"open_folder", "Abrir pasta...", "Ctrl+O", "", true, false, false, {}, [&app, win]() {
                guik::FileDialogs::openFolder(app, win, {}, [](std::string) {});
            }});
            items.push_back({"sep1", "", "", "", false, false, true, {}, {}});
            items.push_back({"quit", "Sair", "Alt+F4", "", true, false, false, {}, [win]() { win->requestClose(); }});
        } else if (idx == 1) {
            items.push_back({"ws_exif", "Ir para Exif Prototype", "Ctrl+2", "", true, false, false, {}, [tb]() {
                tb->workspaceSwitcher()->setActiveId("exif", true);
            }});
        } else {
            const bool is_dark = app.tokens().is_dark;
            items.push_back({"toggle_theme", is_dark ? "Tema Claro" : "Tema Escuro", "", "", true, false, false, {}, [&app, is_dark]() {
                app.theme().setPreset(is_dark ? guik::ThemePreset::LightDaylight : guik::ThemePreset::DarkStudio, true);
            }});
            items.push_back({"yoga_dbg", "Alternar Yoga Debug Overlay", "F12", "", true, false, false, {}, [&app]() {
                app.toggleYogaDebugOverlay();
            }});
        }
        return items;
    });

    auto* host = win->contentHost();
    host->style().direction = guik::FlexDirection::Column;
    host->style().flex_grow = 1.0f;

    auto* main_area = host->emplaceChild<guik::Widget>(&app);
    main_area->style().flex_grow = 1.0f;
    main_area->style().direction = guik::FlexDirection::Column;
    main_area->style().padding = guik::Insets::all(12.0f);

    // =========================================================================
    // WORKSPACE 1: DECENT SAMPLER PROTOTYPE (100% UI — Visual Mock Feeder!)
    // =========================================================================
    ui.ws_sampler = main_area->emplaceChild<guik::Widget>(&app);
    ui.ws_sampler->style().flex_grow = 1.0f;
    ui.ws_sampler->style().direction = guik::FlexDirection::Column;
    ui.ws_sampler->style().gap = 10.0f;

    // Top Row: Flat Transport + LCD + 4 Flat Architectural Knobs
    auto* top_row = ui.ws_sampler->emplaceChild<guik::Widget>(&app);
    top_row->style().direction = guik::FlexDirection::Row;
    top_row->style().gap = 10.0f;
    top_row->style().height = 148.0f;

    auto* transport_card = top_row->emplaceChild<guik::Card>("TRANSPORT (PLANO SEM SOMBRA) & DISPLAY LCD", &app);
    transport_card->style().flex_grow = 1.15f;
    transport_card->style().direction = guik::FlexDirection::Row;
    transport_card->style().align_items = guik::AlignItems::Center;
    transport_card->style().gap = 14.0f;
    auto* t_ctrl = transport_card->emplaceChild<guik::TransportControls>(&app);
    t_ctrl->setPlaying(true);
    ui.transport_ctrl = t_ctrl;
    auto* t_disp = transport_card->emplaceChild<guik::TransportDisplay>(&app);
    t_disp->setTransportSource(mock.transport);
    t_disp->style().flex_grow = 1.0f;

    auto* knobs_card = top_row->emplaceChild<guik::Card>("KNOB UNIFICADO — DESIGN PLANO COESO", &app);
    knobs_card->style().flex_grow = 1.0f;
    knobs_card->style().direction = guik::FlexDirection::Row;
    knobs_card->style().justify_content = guik::JustifyContent::SpaceAround;
    knobs_card->style().align_items = guik::AlignItems::Center;
    auto* k1 = knobs_card->emplaceChild<guik::Knob>("Cutoff", guik::KnobStyle::FlatArc, &app);
    k1->setRange(20.0, 20000.0); k1->setScale(guik::RangeScale::Logarithmic); k1->setValue(4200.0, false); k1->setUnit("Hz"); k1->setModulationOffset(0.14f);
    auto* k2 = knobs_card->emplaceChild<guik::Knob>("Pan", guik::KnobStyle::FlatTicks, &app);
    k2->setRange(-50.0, 50.0); k2->setBipolar(true); k2->setValue(18.0, false); k2->setUnit("R");
    auto* k3 = knobs_card->emplaceChild<guik::Knob>("Reverb", guik::KnobStyle::FlatArc, &app);
    k3->setValue(34.2, false); k3->setUnit("%");
    auto* k4 = knobs_card->emplaceChild<guik::Knob>("Drive", guik::KnobStyle::ArcWithValue, &app);
    k4->setValue(67.0, false);

    // Middle Row: MixerStrips + Waveform/ADSR + Equalizer/Spectrum
    auto* mid_row = ui.ws_sampler->emplaceChild<guik::Widget>(&app);
    mid_row->style().direction = guik::FlexDirection::Row;
    mid_row->style().flex_grow = 1.0f;
    mid_row->style().gap = 10.0f;

    auto* mixer_card = mid_row->emplaceChild<guik::Card>("MIXER STRIPS — FADER PLANO & M/S/R WCAG", &app);
    mixer_card->style().direction = guik::FlexDirection::Row;
    mixer_card->style().width = 356.0f;
    mixer_card->style().gap = 10.0f;
    ui.strip1 = mixer_card->emplaceChild<guik::MixerStrip>("CH 1 • Piano", guik::Color::fromHex("#F26B1D"), &app);
    ui.strip1->panControl()->setValue(-18.0, false);
    ui.strip1->stateControls()->setStates(false, false, true, false);
    ui.strip1->meter()->setSources(mock.meter_ch1, mock.meter_ch1);
    ui.strip1->meter()->tickDisplay(0.016f);

    ui.strip2 = mixer_card->emplaceChild<guik::MixerStrip>("CH 2 • Strings", guik::Color::fromHex("#38BDF8"), &app);
    ui.strip2->fader()->setValue(-9.2, false);
    ui.strip2->stateControls()->setStates(false, true, false, true); // Hatched MuteImplicit + Rec!
    ui.strip2->meter()->setSources(mock.meter_ch2, mock.meter_ch2);
    ui.strip2->meter()->tickDisplay(0.016f);

    auto* wave_card = mid_row->emplaceChild<guik::Card>("WAVEFORM PEAK PYRAMID & ADSR", &app);
    wave_card->style().flex_grow = 1.0f;
    wave_card->style().direction = guik::FlexDirection::Column;
    wave_card->style().gap = 8.0f;
    auto* wf = wave_card->emplaceChild<guik::WaveformDisplay>(&app);
    wf->setPeakData(mock.waveform_peaks);
    wf->setLoopRegion(18000, 62000, 2400);
    wf->setSlices({12000, 34000, 54000, 74000});
    wf->style().flex_grow = 1.0f;
    auto* adsr = wave_card->emplaceChild<guik::ADSREnvelopeEditor>(&app);
    adsr->style().height = 104.0f;

    auto* eq_card = mid_row->emplaceChild<guik::Card>("EQUALIZER GRAPH + SPECTRUM + KEY ZONES", &app);
    eq_card->style().flex_grow = 1.0f;
    eq_card->style().direction = guik::FlexDirection::Column;
    eq_card->style().gap = 8.0f;
    auto* eq = eq_card->emplaceChild<guik::EqualizerGraph>(&app);
    eq->setSpectrumBackdrop(mock.spectrum);
    eq->style().flex_grow = 1.0f;
    auto* kze = eq_card->emplaceChild<guik::KeyZoneEditor>(&app);
    kze->style().height = 104.0f;
    kze->setZones({
        {1, "Grand_C3_mf.wav", 48, 59, 52, 40, 105, 1, true},
        {2, "Grand_C4_ff.wav", 60, 72, 64, 80, 127, 1, false},
        {3, "Pedal_Noise.wav", 36, 47, 40, 1, 64, 2, false},
    });

    // Bottom Row: Sober Architectural VirtualKeyboard
    auto* kb_card = ui.ws_sampler->emplaceChild<guik::Card>("VIRTUAL KEYBOARD SÓBRIO (C3–C5)", &app);
    kb_card->style().height = 166.0f;
    auto* kb = kb_card->emplaceChild<guik::VirtualKeyboard>(48, 72, &app);
    kb->style().flex_grow = 1.0f;
    std::bitset<128> c_maj, roots;
    for (int n = 48; n <= 72; ++n) {
        const int m = n % 12;
        if (m == 0) roots.set(n);
        if (m == 0 || m == 2 || m == 4 || m == 5 || m == 7 || m == 9 || m == 11) c_maj.set(n);
    }
    kb->setScaleHighlights(c_maj, roots);
    kb->setNoteActive(52, 0.82f, false);
    kb->setNoteActive(56, 0.70f, false);

    // =========================================================================
    // WORKSPACE 2: EXIF GUI PROTOTYPE (ThumbnailGrid + MapView + CollapsibleSections!)
    // =========================================================================
    ui.ws_exif = main_area->emplaceChild<guik::Widget>(&app);
    ui.ws_exif->style().flex_grow = 1.0f;
    ui.ws_exif->style().direction = guik::FlexDirection::Row;
    ui.ws_exif->style().gap = 10.0f;
    ui.ws_exif->setVisible(false);

    auto* thumb_card = ui.ws_exif->emplaceChild<guik::Card>("THUMBNAIL GRID (2D VIRTUAL + BADGES + XMP)", &app);
    thumb_card->style().width = 296.0f;
    auto* thumbs = thumb_card->emplaceChild<guik::ThumbnailGrid>(&app);
    thumbs->setCellSize(124.0f, 146.0f);
    thumbs->style().flex_grow = 1.0f;
    {
        guik::ThumbnailItem t1;
        t1.id = 1; t1.filename = "IMG_4821.CR3"; t1.badge_text = "RAW"; t1.placeholder_tint = guik::Color::fromHex("#252932");
        t1.secondary_text = "2026-11-20 14:22";
        t1.tertiary_text = "Canon EOS R5";
        t1.left_badge_text = "XMP";
        t1.placeholder_ext = "CR3";
        t1.show_geo_dot = true;
        t1.tooltip_text = "IMG_4821.CR3 — 45 MP RAW + XMP sidecar";

        guik::ThumbnailItem t2;
        t2.id = 2; t2.filename = "CLIP_0912.MP4"; t2.badge_text = "MP4"; t2.placeholder_tint = guik::Color::fromHex("#232A2E");
        t2.secondary_text = "2026-11-20 16:05";
        t2.tertiary_text = "Sony FX3";
        t2.placeholder_ext = "MP4";
        t2.is_video = true;
        t2.show_play_indicator = true;
        t2.show_geo_dot = true;
        t2.tooltip_text = "CLIP_0912.MP4 — 4K60 QuickTime GPS";

        guik::ThumbnailItem t3;
        t3.id = 3; t3.filename = "IMG_4823.DNG"; t3.badge_text = "P3"; t3.placeholder_tint = guik::Color::fromHex("#2A2624");
        t3.secondary_text = "2026-11-21 08:10";
        t3.tertiary_text = "iPhone 16 Pro";
        t3.placeholder_ext = "DNG";

        guik::ThumbnailItem t4;
        t4.id = 4; t4.filename = "IMG_4824.JPG"; t4.badge_text = "JPG"; t4.placeholder_tint = guik::Color::fromHex("#242830");
        t4.secondary_text = "2026-11-21 09:45";
        t4.tertiary_text = "Fujifilm X-T5";
        t4.placeholder_ext = "JPG";
        t4.show_geo_dot = true;

        thumbs->setItems({t1, t2, t3, t4});

        auto* filmstrip = thumb_card->emplaceChild<guik::Filmstrip>(&app);
        filmstrip->style().height = 92.0f;
        filmstrip->setItemSize(84.0f, 74.0f);
        filmstrip->setItems({t1, t2, t3, t4});
        filmstrip->setSelectedId(1, false);
        thumbs->onSelectionChanged.connect([filmstrip](uint64_t id) {
            filmstrip->setSelectedId(id, false);
            filmstrip->scrollToId(id);
        });
        filmstrip->onSelectionChanged.connect([thumbs](uint64_t id) {
            thumbs->setSelectedId(id, false);
        });
    }

    auto* exif_mid = ui.ws_exif->emplaceChild<guik::Widget>(&app);
    exif_mid->style().flex_grow = 1.15f;
    exif_mid->style().direction = guik::FlexDirection::Column;
    exif_mid->style().gap = 10.0f;

    auto* map_card = exif_mid->emplaceChild<guik::Card>("MAPVIEW (GPU WEB MERCATOR — PAN / ZOOM / DROP PIN)", &app);
    map_card->style().flex_grow = 1.0f;
    auto* map_view = map_card->emplaceChild<guik::MapView>(&app);
    map_view->style().flex_grow = 1.0f;
    map_view->setCenter(-29.6883, -53.8069, 11.0);
    map_view->setMarkers({
        {-29.6883, -53.8069, 12, false, "Santa Maria, RS"},
        {-29.7130, -53.7160, 4, true, "UFSM Campus"},
    });
    map_view->onMapClicked.connect([map_view](double lat, double lon) {
        map_view->setDropPin(guik::GeoPin{"Pin selecionado", lat, lon});
    });

    auto* tbl_card = exif_mid->emplaceChild<guik::Card>("EXIF DATA TABLE (100.000 LINHAS VIRTUALIZADAS)", &app);
    tbl_card->style().flex_grow = 1.0f;
    auto* table = tbl_card->emplaceChild<guik::DataTable>(&app);
    table->style().flex_grow = 1.0f;
    table->setColumns({{"tag", "Tag EXIF", 170, true}, {"val", "Valor", 200, true}});
    table->setVirtualRowProvider(100'000, [](size_t idx) {
        if (idx == 0) return guik::TableRow{1, {"EXIF.Make", "Canon"}};
        if (idx == 1) return guik::TableRow{2, {"EXIF.Model", "EOS R5"}};
        if (idx == 2) return guik::TableRow{3, {"EXIF.DateTimeOriginal", "2026:11:20 20:30:00"}};
        if (idx == 3) return guik::TableRow{4, {"ICC.Profile", "Display P3"}};
        return guik::TableRow{idx + 1, {"EXIF.CustomTag_" + std::to_string(idx), "Value #" + std::to_string(idx)}};
    });
    table->setSelectedRow(3);

    auto* exif_right = ui.ws_exif->emplaceChild<guik::Card>("COLLAPSIBLE SECTIONS + SCROLLVIEW + CALENDAR", &app);
    exif_right->style().width = 330.0f;
    auto* opt_scroll = exif_right->emplaceChild<guik::ScrollView>(&app);
    opt_scroll->style().flex_grow = 1.0f;
    opt_scroll->style().gap = 8.0f;

    auto* sec_date = opt_scroll->emplaceChild<guik::CollapsibleSection>("Data e Hora", "2026-11-20", true, &app);
    auto* cal = sec_date->content()->emplaceChild<guik::CalendarPicker>(&app);
    cal->setYearMonthDay(2026, 11, 20, false);
    cal->onDateSelected.connect([sec_date](int y, int m, int d) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", y, m, d);
        sec_date->setSubtitle(buf);
    });
    auto* stepper_h = sec_date->content()->emplaceChild<guik::InputStepper>(&app);
    stepper_h->setRange(-24.0, 24.0, 1.0);
    stepper_h->setValue(-3.0, false);
    stepper_h->setLabel("Offset");
    stepper_h->setSuffix("h");

    auto* sec_out = opt_scroll->emplaceChild<guik::CollapsibleSection>("Destino de Saída", "Pasta personalizada", false, &app);
    auto* out_path = sec_out->content()->emplaceChild<guik::PathPicker>("", &app);
    out_path->setPlaceholder("Selecionar pasta de saída...");
    out_path->onBrowseRequested.connect([&app, win, out_path]() {
        guik::FileDialogs::openFolder(app, win, {},
            [out_path](std::string selected) {
                if (!selected.empty()) out_path->setPath(std::move(selected));
            });
    });

    auto* sec_meta = opt_scroll->emplaceChild<guik::CollapsibleSection>("Metadados & Privacidade", "Opcional", false, &app);
    auto* author_tb = sec_meta->content()->emplaceChild<guik::Textbox>("Autor / Fotógrafo", &app);
    author_tb->setClearable(true);
    sec_meta->content()->emplaceChild<guik::Checkbox>("Remover dados de GPS", &app);

    // =========================================================================
    // WORKSPACE 3: CORE & INPUTS SHOWCASE (Segmented / Dropdown / Badges / Tags)
    // =========================================================================
    ui.ws_core = main_area->emplaceChild<guik::Widget>(&app);
    ui.ws_core->style().flex_grow = 1.0f;
    ui.ws_core->style().direction = guik::FlexDirection::Row;
    ui.ws_core->style().gap = 10.0f;
    ui.ws_core->setVisible(false);

    auto* left_c = ui.ws_core->emplaceChild<guik::Card>("BUTTONS, SEGMENTED & DROPDOWN (FILL + LINHA 2DP)", &app);
    left_c->style().flex_grow = 1.0f;
    left_c->style().gap = 12.0f;

    auto* btn_row = left_c->emplaceChild<guik::Widget>(&app);
    btn_row->style().direction = guik::FlexDirection::Row;
    btn_row->style().gap = 8.0f;
    btn_row->emplaceChild<guik::Button>("Primário", guik::ButtonVariant::Primary, &app);
    btn_row->emplaceChild<guik::Button>("Outline", guik::ButtonVariant::Outline, &app);
    btn_row->emplaceChild<guik::Button>("Excluir", guik::ButtonVariant::Danger, &app);
    auto* sb = btn_row->emplaceChild<guik::SplitButton>("Exportar", guik::ButtonVariant::Secondary, &app);
    sb->style().width = 124.0f;

    auto* seg = left_c->emplaceChild<guik::SegmentedButton>(&app);
    seg->setSegments({"Lista", "Grade", "Detalhes"});

    auto* chk_row = left_c->emplaceChild<guik::Widget>(&app);
    chk_row->style().direction = guik::FlexDirection::Row;
    chk_row->style().gap = 16.0f;
    auto* tog = chk_row->emplaceChild<guik::Toggle>("Ativo", &app); tog->setChecked(true, false); tog->style().width = 96.0f;
    auto* cb1 = chk_row->emplaceChild<guik::Checkbox>("EXIF Auto", &app); cb1->setCheckState(guik::CheckState::Checked, false); cb1->style().width = 105.0f;
    auto* rb1 = chk_row->emplaceChild<guik::RadioButton>("Opção A", &app); rb1->setSelected(true, false); rb1->style().width = 96.0f;

    auto* tb1 = left_c->emplaceChild<guik::Textbox>("DateTimeOriginal", &app);
    tb1->setText("DateTimeOriginal");
    tb1->setLeadingIcon("search");
    tb1->setClearable(true);

    auto* tags = left_c->emplaceChild<guik::TagInput>(&app);
    tags->setTags({"paisagem", "canon-r5", "raw"});

    auto* dd = left_c->emplaceChild<guik::DropdownList>(&app);
    dd->setOptions({"sRGB IEC61966-2.1", "Display P3 (ICC)", "Adobe RGB (1998)", "ProPhoto RGB"});
    dd->setSelectedIndex(1, false);
    dd->setOpen(true);

    auto* right_c = ui.ws_core->emplaceChild<guik::Card>("SLIDERS, PROGRESSO, BADGES WCAG & CODE EDITOR", &app);
    right_c->style().flex_grow = 1.0f;
    right_c->style().gap = 12.0f;

    right_c->emplaceChild<guik::Slider>(&app);
    auto* pbar = right_c->emplaceChild<guik::ProgressBar>(&app);
    pbar->setLabel("Exportando lote EXIF");
    pbar->setProgress(0.64f);

    auto* badge_row = right_c->emplaceChild<guik::Widget>(&app);
    badge_row->style().direction = guik::FlexDirection::Row;
    badge_row->style().gap = 8.0f;
    badge_row->emplaceChild<guik::Badge>("Primary", guik::BadgeVariant::Primary, &app);
    badge_row->emplaceChild<guik::Badge>("Success", guik::BadgeVariant::Success, &app);
    badge_row->emplaceChild<guik::Badge>("Warning", guik::BadgeVariant::Warning, &app);
    badge_row->emplaceChild<guik::Badge>("Danger",  guik::BadgeVariant::Danger,  &app);
    badge_row->emplaceChild<guik::Badge>("Info",    guik::BadgeVariant::Info,    &app);

    right_c->emplaceChild<guik::Snackbar>("24 tags EXIF gravadas com sucesso.", "Desfazer", &app);

    auto* code = right_c->emplaceChild<guik::CodeEditor>(&app);
    code->style().flex_grow = 1.0f;
    code->setSourceCode(
        "<DecentSampler minVersion=\"1.11\">\n"
        "  <ui bgColor=\"FF121316\">\n"
        "    <tab name=\"main\">\n"
        "      <labeled-knob x=\"40\" y=\"60\" label=\"Cutoff\" value=\"4200\"/>\n"
        "    </tab>\n"
        "  </ui>\n"
        "</DecentSampler>");

    // =========================================================================
    // WORKSPACE 4: LIVE APPEARANCE SETTINGS (Theme / Accent OKLCH / Universal Radius / Scale!)
    // =========================================================================
    ui.ws_settings = main_area->emplaceChild<guik::Widget>(&app);
    ui.ws_settings->style().flex_grow = 1.0f;
    ui.ws_settings->style().direction = guik::FlexDirection::Row;
    ui.ws_settings->style().gap = 12.0f;
    ui.ws_settings->setVisible(false);

    auto* set_card = ui.ws_settings->emplaceChild<guik::Card>("CONFIGURAÇÕES DE APARÊNCIA (AO VIVO)", &app);
    set_card->style().flex_grow = 1.0f;
    set_card->style().gap = 12.0f;

    set_card->emplaceChild<guik::Label>("Tema Global (4 Presets WCAG 2.1 AA+/AAA)", &app);
    auto* theme_seg = set_card->emplaceChild<guik::SegmentedButton>(&app);
    theme_seg->setSegments({"Dark Studio", "Light Daylight", "Soft Neum.", "High Contrast"});
    theme_seg->onSelectionChanged.connect([&app](size_t idx) {
        static constexpr guik::ThemePreset kP[4] = {
            guik::ThemePreset::DarkStudio, guik::ThemePreset::LightDaylight,
            guik::ThemePreset::SoftNeumorphic, guik::ThemePreset::HighContrastDark
        };
        app.theme().setPreset(kP[idx % 4], true);
    });

    set_card->emplaceChild<guik::Label>("Accent Color (Derivação OKLCH + Contraste Automático)", &app);
    auto* cp = set_card->emplaceChild<guik::ColorPicker>(&app);
    cp->onValueChanged.connect([&app](guik::Color c) { app.theme().setAccentColor(c); });

    auto* comp_rad_lbl = set_card->emplaceChild<guik::Label>(
        "Raio dos Componentes (Botões, Inputs, Segmented, Dropdowns) — 4.0 dp", &app);
    auto* comp_rad_slider = set_card->emplaceChild<guik::Slider>(&app);
    comp_rad_slider->setRange(0.0, 12.0, 0.5);
    comp_rad_slider->setValue(4.0, false);
    comp_rad_slider->onValueChanged.connect([&app, comp_rad_lbl](double val, double) {
        app.theme().setComponentCornerRadius(static_cast<float>(val), 1.0f);
        std::ostringstream oss;
        oss << "Raio dos Componentes (Botões, Inputs, Segmented, Dropdowns) — "
            << std::fixed << std::setprecision(1) << val << " dp";
        comp_rad_lbl->setText(oss.str());
    });

    auto* card_rad_lbl = set_card->emplaceChild<guik::Label>(
        "Raio dos Cards & Painéis (Cards, Dialogs, SplashWindow) — 8.0 dp", &app);
    auto* card_rad_slider = set_card->emplaceChild<guik::Slider>(&app);
    card_rad_slider->setRange(0.0, 20.0, 0.5);
    card_rad_slider->setValue(8.0, false);
    card_rad_slider->onValueChanged.connect([&app, card_rad_lbl](double val, double) {
        app.theme().setCardCornerRadius(static_cast<float>(val));
        std::ostringstream oss;
        oss << "Raio dos Cards & Painéis (Cards, Dialogs, SplashWindow) — "
            << std::fixed << std::setprecision(1) << val << " dp";
        card_rad_lbl->setText(oss.str());
    });

    auto* splash_btn = set_card->emplaceChild<guik::Button>("Testar SplashWindow (Shader Procedural Ao Vivo)", guik::ButtonVariant::Primary, &app);
    splash_btn->style().width = 330.0f;
    splash_btn->onClick.connect([&app]() {
        auto* sp = app.windows().createSplash({
            .app_name = "decent sampler editor",
            .subtitle = "instrument authoring studio",
            .version_text = "v2.0.0",
            .transparent_bg = true,
            .blur_mode = guik::SplashBlurMode::OsDesktopBackdrop,
            .backdrop_pattern = guik::SplashBackdropPattern::AutoByAccentHue,
            .size = {548, 304},
        });
        guik::Win32WindowChrome::enableBackdropBlur(sp, app.tokens().is_dark);
        sp->postProgress(0.18f, "Inicializando shader procedural OKLCH...", "sdf_splash_bg");
        app.taskPool().submitTask(
            guik::TaskPriority::High, "Preview Splash",
            [sp](const guik::CancellationToken& tok, auto) {
                using namespace std::chrono_literals;
                if (tok.isCancelled()) return;
                std::this_thread::sleep_for(650ms);
                sp->postProgress(0.52f, "Carregando bibliotecas de samples (42/68)...", "sample_library_index");
                if (tok.isCancelled()) return;
                std::this_thread::sleep_for(650ms);
                sp->postProgress(0.84f, "Preparando KeyZoneEditor & VirtualKeyboard...", "guik_widgets_music");
                if (tok.isCancelled()) return;
                std::this_thread::sleep_for(550ms);
                sp->postProgress(1.0f, "Pronto!", "ready");
                std::this_thread::sleep_for(250ms);
            },
            [sp]() { sp->finishAndClose(true); });
    });

    auto* json_card = ui.ws_settings->emplaceChild<guik::Card>("JSON THEME EXPORT & TELEMETRIA", &app);
    json_card->style().flex_grow = 1.0f;
    ui.json_preview = json_card->emplaceChild<guik::Label>(app.theme().toJson(), &app);
    ui.json_preview->setFontFamily(guik::FontFamilyKind::DisplayMono);
    ui.json_preview->setFontSize(11.0f);
    ui.json_preview->style().flex_grow = 1.0f;

    auto* json_lbl = ui.json_preview;
    app.theme().onThemeChanged.connect([&app, json_lbl](const guik::ThemeTokens&) {
        if (json_lbl) json_lbl->setText(app.theme().toJson());
    });

    // StatusBar
    ui.status_bar = host->emplaceChild<guik::StatusBar>(&app);
    ui.status_bar->setLeftText("Ready — 114 componentes catalogados • 100% UI (Zero DSP)");
    ui.status_bar->setRightText("SLEEPING <0.1% CPU  •  Jost / Space Mono  •  F12 Debug");

    tb->workspaceSwitcher()->onSelectionChanged.connect([ui, win](std::string_view new_id, std::string_view) mutable {
        ui.switchWorkspace(new_id);
        win->requestRepaint();
    });

    return ui;
}

} // namespace

int main(int argc, char** argv) {
    // Headless PNG preview export mode for instant visual inspection & CI verification!
    if (argc >= 3 && std::string(argv[1]) == "--render-preview") {
        const std::filesystem::path out_dir(argv[2]);
        std::filesystem::create_directories(out_dir);

        guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = true});
        auto offscreen = std::make_unique<guik::OffscreenSdfRenderer>();
        auto* off_ptr = offscreen.get();
        app.setRenderer(std::move(offscreen));

        VisualMockFeeder mock;

        // 1. Render Dark Studio SplashWindow (Orange Accent -> SilkRibbons shader!)
        auto* splash_dark = app.windows().createSplash({
            .app_name = "decent sampler editor",
            .subtitle = "instrument authoring studio",
            .version_text = "v2.0.0",
            .transparent_bg = true,
            .backdrop_pattern = guik::SplashBackdropPattern::AutoByAccentHue,
            .size = {548, 304},
            .headless_offscreen = true,
        });
        splash_dark->postProgress(0.62f, "Carregando bibliotecas de samples (42/68)...", "sample_library_index");
        app.mainExecutor().drain();
        splash_dark->renderFrame(*off_ptr, app.tokens());
        off_ptr->saveSurfacePng(splash_dark->renderSurface(), (out_dir / "preview_splash_dark_orange.png").string());
        splash_dark->forceClose();

        // 1b. Render Light Daylight SplashWindow (Blue Accent -> AuroraFlow shader!)
        app.theme().setPreset(guik::ThemePreset::LightDaylight, false);
        auto* splash_light = app.windows().createSplash({
            .app_name = "decent sampler editor",
            .subtitle = "instrument authoring studio",
            .version_text = "v2.0.0",
            .transparent_bg = true,
            .backdrop_pattern = guik::SplashBackdropPattern::AutoByAccentHue,
            .size = {548, 304},
            .headless_offscreen = true,
        });
        splash_light->postProgress(0.62f, "Carregando bibliotecas de samples (42/68)...", "sample_library_index");
        app.mainExecutor().drain();
        splash_light->renderFrame(*off_ptr, app.tokens());
        off_ptr->saveSurfacePng(splash_light->renderSurface(), (out_dir / "preview_splash_light_blue.png").string());
        splash_light->forceClose();
        app.theme().setPreset(guik::ThemePreset::DarkStudio, false);

        // 2. Render Main Window — Sampler Studio (Dark Studio)
        auto* win = app.windows().createWindow({
            .title = "decent sampler editor",
            .size = {1280, 760},
            .chrome_mode = guik::WindowChromeMode::CustomStandard,
            .headless_offscreen = true,
        });
        auto ui = buildShowcaseUi(app, win, mock, /*headless=*/true);
        ui.switchWorkspace("sampler");
        win->titleBar()->workspaceSwitcher()->setActiveId("sampler", false);
        win->renderFrame(*off_ptr, app.tokens());
        off_ptr->saveSurfacePng(win->renderSurface(), (out_dir / "preview_sampler_dark.png").string());

        // 3. Render Core & Inputs (Light Daylight!)
        app.theme().setPreset(guik::ThemePreset::LightDaylight, false);
        ui.switchWorkspace("core");
        win->titleBar()->workspaceSwitcher()->setActiveId("core", false);
        win->renderFrame(*off_ptr, app.tokens());
        off_ptr->saveSurfacePng(win->renderSurface(), (out_dir / "preview_core_light.png").string());

        // 4. Render Exif GUI Prototype (Dark Studio + Blue Accent)
        app.theme().setPreset(guik::ThemePreset::DarkStudio, false);
        app.theme().setAccentColor(guik::Color::fromHex("#2B64EB"));
        ui.switchWorkspace("exif");
        win->titleBar()->workspaceSwitcher()->setActiveId("exif", false);
        win->renderFrame(*off_ptr, app.tokens());
        off_ptr->saveSurfacePng(win->renderSurface(), (out_dir / "preview_exif_dark.png").string());

        std::cout << "[Showcase] Exported 5 real rendered PNG previews to: " << out_dir.string() << "\n";
        return 0;
    }

    // Live Interactive Desktop Mode (Direct3D 11 + Win32 Custom Borderless Chrome + Win11 Snap!)
    guik::ApplicationContext app({.initial_theme = guik::ThemePreset::DarkStudio, .headless = false});
    app.setRenderer(guik::createDefaultRenderer(false));

    VisualMockFeeder mock;
    auto* win = app.windows().createWindow({
        .title = "decent sampler editor",
        .size = {1280, 780},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
    });
    auto ui = buildShowcaseUi(app, win, mock, /*headless=*/false);
    ui.live_mock_playing = false;
    if (ui.transport_ctrl) {
        ui.transport_ctrl->setPlaying(false);
        ui.transport_ctrl->onPlay.connect([&ui, win]() {
            ui.live_mock_playing = !ui.live_mock_playing;
            if (ui.status_bar) {
                ui.status_bar->setRightText(
                    ui.live_mock_playing ? "ACTIVE 60 FPS (Visual Mock)  •  Jost / Space Mono  •  F12 Debug"
                                         : "SLEEPING <0.1% CPU  •  Jost / Space Mono  •  F12 Debug");
            }
            win->requestRepaint();
        });
        ui.transport_ctrl->onStop.connect([&ui, win]() {
            ui.live_mock_playing = false;
            if (ui.status_bar) {
                ui.status_bar->setRightText("SLEEPING <0.1% CPU  •  Jost / Space Mono  •  F12 Debug");
            }
            win->requestRepaint();
        });
    }

    // Hybrid Power Loop demo: sleeps at <0.1% CPU when Stopped; animates visual mock smoothly when Playing!
    app.registerRealtimeWatch([&ui, &mock, win]() -> bool {
        if (!ui.live_mock_playing) return false;
        ui.mock_clock_sec += 0.016f;
        mock.step(ui.mock_clock_sec);
        if (ui.strip1) ui.strip1->meter()->tickDisplay(0.016f);
        if (ui.strip2) ui.strip2->meter()->tickDisplay(0.016f);
        win->requestRepaint();
        return true;
    });

    return app.run();
}
