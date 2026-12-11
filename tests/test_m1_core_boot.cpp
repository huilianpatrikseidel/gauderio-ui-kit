#include <catch2/catch_all.hpp>

#include "guik/guik.hpp"

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

bool drawListContainsText(const guik::DrawList& dl, std::string_view needle) {
    for (const auto& cmd : dl.commands()) {
        if (cmd.kind == guik::DrawCmdKind::Text &&
            cmd.text_or_asset.find(needle) != std::string::npos) {
            return true;
        }
    }
    return false;
}

template <typename Pred>
bool pumpUntil(guik::ApplicationContext& app, Pred&& pred, int max_iters = 400, float dt_ms = 16.0f) {
    for (int i = 0; i < max_iters; ++i) {
        if (pred()) return true;
        app.pumpOnce(dt_ms);
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return pred();
}

} // namespace

TEST_CASE("ThemeManager::applyAccentOklch syncs curve_band_palette[0] and preserves bands 1..5", "[wcag][theme][oklch]") {
    const guik::ThemePreset presets[] = {
        guik::ThemePreset::DarkStudio,
        guik::ThemePreset::LightDaylight,
        guik::ThemePreset::SoftNeumorphic,
        guik::ThemePreset::HighContrastDark,
        guik::ThemePreset::HighContrastLight,
    };

    for (auto p : presets) {
        const auto tokens = guik::ThemeManager::buildPreset(p);
        INFO("Preset=" << tokens.name);
        CHECK(tokens.color.music.curve_band_palette[0].r == Catch::Approx(tokens.color.accent.primary.r));
        CHECK(tokens.color.music.curve_band_palette[0].g == Catch::Approx(tokens.color.accent.primary.g));
        CHECK(tokens.color.music.curve_band_palette[0].b == Catch::Approx(tokens.color.accent.primary.b));
        CHECK(guik::ThemeManager::auditWcag(tokens).empty());
    }

    auto t = guik::ThemeManager::buildPreset(guik::ThemePreset::DarkStudio);
    const auto original_bands = t.color.music.curve_band_palette;
    guik::ThemeManager::applyAccentOklch(t, guik::Color::fromHex("#FF6600"));

    CHECK(t.color.music.curve_band_palette[0].r == Catch::Approx(t.color.accent.primary.r));
    CHECK(t.color.music.curve_band_palette[0].g == Catch::Approx(t.color.accent.primary.g));
    CHECK(t.color.music.curve_band_palette[0].b == Catch::Approx(t.color.accent.primary.b));
    for (size_t i = 1; i < original_bands.size(); ++i) {
        CHECK(t.color.music.curve_band_palette[i].r == Catch::Approx(original_bands[i].r));
        CHECK(t.color.music.curve_band_palette[i].g == Catch::Approx(original_bands[i].g));
        CHECK(t.color.music.curve_band_palette[i].b == Catch::Approx(original_bands[i].b));
    }
    CHECK(guik::ThemeManager::auditWcag(t).empty());
}

TEST_CASE("ThemeManager normalizes low-alpha accent inputs and keeps curve_band_palette[0] synced mid-morph", "[wcag][theme][oklch]") {
    const guik::ThemePreset presets[] = {
        guik::ThemePreset::DarkStudio,
        guik::ThemePreset::LightDaylight,
        guik::ThemePreset::SoftNeumorphic,
        guik::ThemePreset::HighContrastDark,
        guik::ThemePreset::HighContrastLight,
    };
    const guik::Color low_alpha_accents[] = {
        guik::Color::fromHex("#FF660010"),
        guik::Color::fromHex("#00000000"),
        guik::Color::fromHex("#38BDF808"),
    };

    for (auto p : presets) {
        for (const auto& c : low_alpha_accents) {
            auto t = guik::ThemeManager::buildPreset(p);
            guik::ThemeManager::applyAccentOklch(t, c);

            const float min_contrast = t.is_high_contrast ? 7.0f : 4.5f;
            CHECK(t.color.accent.primary.a == Catch::Approx(1.0f));
            CHECK(t.color.music.curve_band_palette[0].a == Catch::Approx(1.0f));
            CHECK(t.color.border.accent.a == Catch::Approx(1.0f));
            CHECK(t.color.window.dirty_indicator.a == Catch::Approx(1.0f));
            CHECK(t.color.music.curve_primary.a == Catch::Approx(1.0f));
            CHECK(t.color.music.knob_arc_fill.a == Catch::Approx(1.0f));

            const guik::Color composited = guik::Color::compositeOver(t.color.accent.primary, t.color.bg.surface);
            CHECK(guik::Color::contrastRatio(t.color.accent.on_primary, composited) >= min_contrast - 1e-3f);
            CHECK(guik::ThemeManager::auditWcag(t).empty());

            guik::ApplicationContext app({
                .initial_theme = p,
                .accent_color = c,
                .locale = "en-US",
                .headless = true,
            });
            CHECK(app.tokens().color.accent.primary.a == Catch::Approx(1.0f));
            CHECK(app.tokens().color.music.curve_band_palette[0].a == Catch::Approx(1.0f));
            const guik::Color app_comp = guik::Color::compositeOver(
                app.tokens().color.accent.primary, app.tokens().color.bg.surface);
            CHECK(guik::Color::contrastRatio(app.tokens().color.accent.on_primary, app_comp) >= min_contrast - 1e-3f);
        }
    }

    // Mid-morph sync at dt = 50ms
    guik::ApplicationContext morph_app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .locale = "en-US",
        .headless = true,
    });
    morph_app.theme().setPreset(guik::ThemePreset::LightDaylight, true);
    morph_app.pumpOnce(50.0f);
    const auto& mid = morph_app.tokens();
    CHECK(mid.color.music.curve_band_palette[0].r == Catch::Approx(mid.color.accent.primary.r));
    CHECK(mid.color.music.curve_band_palette[0].g == Catch::Approx(mid.color.accent.primary.g));
    CHECK(mid.color.music.curve_band_palette[0].b == Catch::Approx(mid.color.accent.primary.b));
    CHECK(mid.color.music.curve_band_palette[0].a == Catch::Approx(mid.color.accent.primary.a));
    CHECK(mid.color.music.curve_primary == mid.color.accent.primary);
    CHECK(mid.color.music.knob_arc_fill == mid.color.accent.primary);
    CHECK(mid.color.music.fader_unity_mark == mid.color.accent.primary);
    CHECK(mid.color.music.transport_loop == mid.color.accent.primary);
    CHECK(mid.color.music.midi_note_selected == mid.color.accent.primary);
    CHECK(mid.color.window.dirty_indicator == mid.color.accent.primary);
    CHECK(mid.color.music.curve_fill.a == Catch::Approx(0.18f));
}

TEST_CASE("ApplicationConfig::accent_color applies startup accent and survives preset morphs", "[core][theme][wcag]") {
    const guik::Color input_accent = guik::Color::fromHex("#FF6600");

    {
        guik::ApplicationContext default_app({
            .initial_theme = guik::ThemePreset::LightDaylight,
            .headless = true,
        });
        const auto light_default = guik::ThemeManager::buildPreset(guik::ThemePreset::LightDaylight);
        CHECK(default_app.tokens().color.accent.primary.r == Catch::Approx(light_default.color.accent.primary.r));
        CHECK(default_app.tokens().color.music.curve_band_palette[0].r ==
              Catch::Approx(light_default.color.music.curve_band_palette[0].r));
    }

    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::DarkStudio,
        .accent_color = input_accent,
        .locale = "en-US",
        .headless = true,
    });

    auto expected_dark = guik::ThemeManager::buildPreset(guik::ThemePreset::DarkStudio);
    guik::ThemeManager::applyAccentOklch(expected_dark, input_accent);

    CHECK(app.tokens().color.accent.primary.r == Catch::Approx(expected_dark.color.accent.primary.r));
    CHECK(app.tokens().color.accent.primary.g == Catch::Approx(expected_dark.color.accent.primary.g));
    CHECK(app.tokens().color.accent.primary.b == Catch::Approx(expected_dark.color.accent.primary.b));
    CHECK(app.tokens().color.music.curve_band_palette[0].r ==
          Catch::Approx(expected_dark.color.accent.primary.r));
    CHECK(guik::ThemeManager::auditWcag(app.tokens()).empty());

    // Instant preset switch keeps custom accent
    app.theme().setPreset(guik::ThemePreset::LightDaylight, false);
    auto expected_light = guik::ThemeManager::buildPreset(guik::ThemePreset::LightDaylight);
    guik::ThemeManager::applyAccentOklch(expected_light, input_accent);
    CHECK(app.tokens().color.accent.primary.r == Catch::Approx(expected_light.color.accent.primary.r));
    CHECK(app.tokens().color.music.curve_band_palette[0].r ==
          Catch::Approx(expected_light.color.accent.primary.r));
    CHECK(guik::ThemeManager::auditWcag(app.tokens()).empty());

    // Animated preset morph keeps custom accent
    app.theme().setPreset(guik::ThemePreset::DarkStudio, true);
    for (int i = 0; i < 30; ++i) app.pumpOnce(20.0f);
    CHECK(app.tokens().color.accent.primary.r == Catch::Approx(expected_dark.color.accent.primary.r));
    CHECK(app.tokens().color.music.curve_band_palette[0].r ==
          Catch::Approx(expected_dark.color.accent.primary.r));
}

TEST_CASE("SpacingToken resolves from ThemeTokens::spacing and drives Yoga layout with override safety", "[core][layout][spacing]") {
    guik::ApplicationContext app({.headless = true});
    const auto& t = app.tokens();

    CHECK(guik::Widget::spacingPx(guik::SpacingToken::None, t) == Catch::Approx(0.0f));
    CHECK(guik::Widget::spacingPx(guik::SpacingToken::Xxs, t) == Catch::Approx(t.spacing.xxs));
    CHECK(guik::Widget::spacingPx(guik::SpacingToken::Xs, t) == Catch::Approx(t.spacing.xs));
    CHECK(guik::Widget::spacingPx(guik::SpacingToken::Sm, t) == Catch::Approx(t.spacing.sm));
    CHECK(guik::Widget::spacingPx(guik::SpacingToken::Md, t) == Catch::Approx(t.spacing.md));
    CHECK(guik::Widget::spacingPx(guik::SpacingToken::Lg, t) == Catch::Approx(t.spacing.lg));
    CHECK(guik::Widget::spacingPx(guik::SpacingToken::Xl, t) == Catch::Approx(t.spacing.xl));

    const auto sym = guik::Widget::spacingInsets(guik::SpacingToken::Sm, guik::SpacingToken::Lg, t);
    CHECK(sym.top == Catch::Approx(t.spacing.sm));
    CHECK(sym.bottom == Catch::Approx(t.spacing.sm));
    CHECK(sym.left == Catch::Approx(t.spacing.lg));
    CHECK(sym.right == Catch::Approx(t.spacing.lg));

    auto root = std::make_unique<guik::Widget>(&app);
    root->style().direction = guik::FlexDirection::Column;
    root->setPadding(guik::SpacingToken::Lg);
    root->setGap(guik::SpacingToken::Md);

    auto* c1 = root->emplaceChild<guik::Widget>(&app);
    c1->style().height = 20.0f;
    c1->setMargin(guik::SpacingToken::None, guik::SpacingToken::Xs);

    // Deferred context attachment on c2
    auto c2_owned = std::make_unique<guik::Widget>(nullptr);
    c2_owned->setPadding(guik::SpacingToken::Sm, guik::SpacingToken::Md,
                         guik::SpacingToken::Xs, guik::SpacingToken::Xxs);
    c2_owned->style().height = 24.0f;
    auto* c2 = root->addChild(std::move(c2_owned));

    root->computeLayout(300.0f, 200.0f);
    CHECK(c1->bounds().x == Catch::Approx(t.spacing.lg + t.spacing.xs));
    CHECK(c1->bounds().y == Catch::Approx(t.spacing.lg));
    CHECK(c2->bounds().x == Catch::Approx(t.spacing.lg));
    CHECK(c2->bounds().y == Catch::Approx(t.spacing.lg + 20.0f + t.spacing.md));

    // Manual override via style().gap must NOT be clobbered by resolveSpacing / computeLayout
    root->style().gap = 42.0f;
    root->computeLayout(300.0f, 200.0f);
    CHECK(root->style().gap == Catch::Approx(42.0f));
    CHECK(c2->bounds().y == Catch::Approx(t.spacing.lg + 20.0f + 42.0f));
}

TEST_CASE("FileDialogs::saveFile handles headless mode and filter sanitization safely", "[platform][dialogs]") {
    guik::ApplicationContext app({.headless = true});
    bool invoked = false;
    guik::FileDialogs::saveFile(
        app,
        nullptr,
        {
            {"EmptyPatternShouldSkip", ""},
            {"", "dspreset"},
            {"Decent Sampler Preset", "dspreset;xml"},
        },
        "",
        [&invoked](std::string) { invoked = true; });
    app.pumpOnce(16.0f);
    CHECK_FALSE(invoked);
}

TEST_CASE("SplashWindow localizes labels without hardcoded Portuguese and supports prefix overrides", "[splash][i18n][render]") {
    {
        guik::ApplicationContext app({.locale = "en-US", .headless = true});
        auto off = std::make_unique<guik::OffscreenSdfRenderer>();
        auto* off_ptr = off.get();
        app.setRenderer(std::move(off));

        auto* splash = app.windows().createSplash({
            .app_name = "Test App",
            .headless_offscreen = true,
        });
        CHECK(splash->statusText() == "Loading modules...");
        CHECK(splash->formattedModuleLabel() == "module: guik_core");

        splash->renderFrame(*off_ptr, app.tokens());
        CHECK(drawListContainsText(splash->lastDrawList(), "Loading modules..."));
        CHECK(drawListContainsText(splash->lastDrawList(), "module: guik_core"));
        CHECK_FALSE(drawListContainsText(splash->lastDrawList(), "módulo:"));
        CHECK_FALSE(drawListContainsText(splash->lastDrawList(), "Inicializando"));
    }

    {
        guik::ApplicationContext app({.locale = "pt-BR", .headless = true});
        auto* splash = app.windows().createSplash({
            .app_name = "Test App",
            .headless_offscreen = true,
            .initial_status = "Custom Status",
            .module_prefix = "",
        });
        CHECK(splash->statusText() == "Custom Status");
        CHECK(splash->formattedModuleLabel() == "guik_core");
    }

    {
        guik::ApplicationContext app({.locale = "en-US", .headless = true});
        auto off = std::make_unique<guik::OffscreenSdfRenderer>();
        auto* off_ptr = off.get();
        app.setRenderer(std::move(off));

        auto* splash = app.windows().createSplash({
            .app_name = "NoMod",
            .headless_offscreen = true,
            .module_tag = std::string(""),
        });
        CHECK(splash->formattedModuleLabel().empty());
        splash->renderFrame(*off_ptr, app.tokens());
        CHECK_FALSE(drawListContainsText(splash->lastDrawList(), "module:"));
        CHECK_FALSE(drawListContainsText(splash->lastDrawList(), "módulo:"));

        // postProgress without module_tag preserves empty tag; setModuleTag updates & clears cleanly
        splash->postProgress(0.4f, "Working");
        app.pumpOnce(16.0f);
        CHECK(splash->formattedModuleLabel().empty());

        splash->setModuleTag("dsp_core");
        CHECK(splash->formattedModuleLabel() == "module: dsp_core");
        splash->setModuleTag("");
        CHECK(splash->formattedModuleLabel().empty());
        splash->renderFrame(*off_ptr, app.tokens());
        CHECK_FALSE(drawListContainsText(splash->lastDrawList(), "module:"));
        CHECK_FALSE(drawListContainsText(splash->lastDrawList(), "módulo:"));
    }
}

TEST_CASE("SplashWindow::finishAndClose animates opacity fade-out, honors reduced_motion, and guards lifetime", "[splash][animation]") {
    // 1. Immediate close (fade_out = false)
    {
        guik::ApplicationContext app({.locale = "en-US", .headless = true});
        auto* splash = app.windows().createSplash({.headless_offscreen = true});
        int finished_count = 0;
        splash->onFinished.connect([&]() { ++finished_count; });
        splash->finishAndClose(false);
        CHECK(finished_count == 1);
        CHECK(splash->opacity() == Catch::Approx(0.0f));
        CHECK_FALSE(splash->isOpen());
        app.pumpOnce(16.0f);
        CHECK(app.windows().windows().empty());
    }

    // 2. Smooth tween fade-out + offscreen pixel alpha reduction
    {
        guik::ApplicationContext app({.locale = "en-US", .headless = true});
        auto off = std::make_unique<guik::OffscreenSdfRenderer>();
        auto* off_ptr = off.get();
        app.setRenderer(std::move(off));

        auto* splash = app.windows().createSplash({
            .backdrop_pattern = guik::SplashBackdropPattern::None,
            .size = {320, 200},
            .headless_offscreen = true,
            .fade_out_duration_ms = 180.0f,
        });
        splash->renderFrame(*off_ptr, app.tokens());
        int32_t w = 0, h = 0;
        const auto* full_buf = off_ptr->surfacePixels(splash->renderSurface(), w, h);
        REQUIRE(full_buf != nullptr);
        const size_t center_idx = (static_cast<size_t>(h / 2) * static_cast<size_t>(w) + static_cast<size_t>(w / 4)) * 4u + 3u;
        const uint8_t alpha_full = (*full_buf)[center_idx];
        REQUIRE(alpha_full > 180);

        int finished_count = 0;
        splash->onFinished.connect([&]() { ++finished_count; });
        const auto alive = splash->aliveToken();
        REQUIRE(alive->load());

        splash->finishAndClose(true);
        CHECK(splash->isFadingOut());
        CHECK(splash->isOpen());
        CHECK(finished_count == 0);
        CHECK(app.computePowerState() == guik::LoopPowerState::ActiveVSync);

        // Step 60ms -> partial fade
        app.pumpOnce(60.0f);
        REQUIRE(alive->load());
        CHECK(splash->opacity() > 0.05f);
        CHECK(splash->opacity() < 0.95f);
        CHECK(splash->isOpen());
        const auto* mid_buf = off_ptr->surfacePixels(splash->renderSurface(), w, h);
        REQUIRE(mid_buf != nullptr);
        const uint8_t alpha_mid = (*mid_buf)[center_idx];
        CHECK(alpha_mid > 0);
        CHECK(alpha_mid < alpha_full);

        // Complete fade
        app.pumpOnce(70.0f);
        app.pumpOnce(70.0f);
        CHECK(finished_count == 1);
        CHECK_FALSE(alive->load());
        CHECK(app.windows().windows().empty());
        CHECK(app.computePowerState() == guik::LoopPowerState::Sleeping);
    }

    // 3. Reduced motion closes immediately even with fade_out = true
    {
        guik::ApplicationContext app({.locale = "en-US", .headless = true});
        app.theme().setReducedMotion(true);
        auto* splash = app.windows().createSplash({.headless_offscreen = true, .fade_out_duration_ms = 250.0f});
        int finished_count = 0;
        splash->onFinished.connect([&]() { ++finished_count; });
        splash->finishAndClose(true);
        CHECK(finished_count == 1);
        CHECK_FALSE(splash->isFadingOut());
        CHECK_FALSE(splash->isOpen());
    }

    // 4. Default SplashBackdropPattern::AutoByAccentHue fades monotonically in OffscreenSdfRenderer
    {
        guik::ApplicationContext app({.locale = "en-US", .headless = true});
        auto off = std::make_unique<guik::OffscreenSdfRenderer>();
        auto* off_ptr = off.get();
        app.setRenderer(std::move(off));

        auto* splash = app.windows().createSplash({
            .size = {320, 200},
            .headless_offscreen = true,
            .fade_out_duration_ms = 180.0f,
        });
        auto measureSurface = [&]() {
            int32_t w = 0, h = 0;
            const auto* buf = off_ptr->surfacePixels(splash->renderSurface(), w, h);
            REQUIRE(buf != nullptr);
            double total_lum = 0.0;
            uint64_t total_alpha = 0;
            for (size_t i = 0; i + 3 < buf->size(); i += 4) {
                const double a = (*buf)[i + 3] / 255.0;
                total_lum += (0.2126 * (*buf)[i] + 0.7152 * (*buf)[i + 1] + 0.0722 * (*buf)[i + 2]) * a;
                total_alpha += (*buf)[i + 3];
            }
            return std::pair<double, uint64_t>{total_lum, total_alpha};
        };

        splash->renderFrame(*off_ptr, app.tokens());
        const auto [lum0, alpha0] = measureSurface();
        REQUIRE(lum0 > 1000.0);
        REQUIRE(alpha0 > 100000);

        splash->finishAndClose(true);
        double prev_lum = lum0;
        uint64_t prev_alpha = alpha0;
        bool saw_low_opacity = false;
        for (int step = 0; step < 5; ++step) {
            app.pumpOnce(30.0f);
            REQUIRE(splash->isOpen());
            const auto [lum, alpha] = measureSurface();
            CHECK(lum < prev_lum);
            CHECK(alpha < prev_alpha);
            prev_lum = lum;
            prev_alpha = alpha;
            if (splash->opacity() < 0.01f) {
                saw_low_opacity = true;
                CHECK(lum < lum0 * 0.02);
                CHECK(static_cast<double>(alpha) < static_cast<double>(alpha0) * 0.02);
            }
        }
        CHECK(saw_low_opacity);
        app.pumpOnce(40.0f);
        CHECK(app.windows().windows().empty());
    }

    // 5. Pruning inside onFinished during finishAndClose(false) must not UAF
    {
        guik::ApplicationContext app({.locale = "en-US", .headless = true});
        auto* splash = app.windows().createSplash({.headless_offscreen = true});
        auto alive = splash->aliveToken();
        bool saw_closed_in_slot = false;
        splash->onFinished.connect([&]() {
            saw_closed_in_slot = !splash->isOpen();
            splash->forceClose();
            app.windows().pruneClosedWindows();
        });
        splash->finishAndClose(false);
        CHECK(saw_closed_in_slot);
        CHECK_FALSE(alive->load());
        CHECK(app.windows().windows().empty());
    }
}

TEST_CASE("AppWindowShell::bootAsync handles success, errors, exceptions, and cancellation safely", "[shell][boot][threading]") {
    // 1. Happy path
    {
        guik::ApplicationContext app({.locale = "en-US", .headless = true});
        app.theme().setReducedMotion(true);
        guik::Window* main_win = nullptr;
        std::promise<void> worker_gate;
        auto gate_fut = worker_gate.get_future();
        bool ready_called = false;

        guik::AsyncBootDesc desc;
        desc.splash = {.app_name = "BootTest", .headless_offscreen = true};
        desc.fade_out_on_success = true;
        desc.background_init = [&](const guik::CancellationToken&, auto report) -> std::optional<std::string> {
            report(0.4f, "Loading database...", "core_db");
            report(0.9f, "Loading audio...", "audio_rt");
            gate_fut.wait();
            return std::nullopt;
        };
        desc.on_ready = [&]() {
            ready_called = true;
            main_win = app.windows().createWindow({
                .title = "Main",
                .headless_offscreen = true,
            });
        };
        auto handle = guik::AppWindowShell::bootAsync(app, std::move(desc));

        REQUIRE(handle.splash() != nullptr);
        worker_gate.set_value();
        REQUIRE(pumpUntil(app, [&]() { return handle.isFinished(); }));
        CHECK(ready_called);
        CHECK(main_win != nullptr);
        CHECK_FALSE(handle.isCancelled());
        CHECK(handle.splash() == nullptr); // pruned after reduced-motion fade_out
        CHECK(app.windows().windows().size() == 1);
    }

    // 2. Returned error path
    {
        guik::ApplicationContext app({.locale = "en-US", .headless = true});
        bool ready_called = false;
        std::string captured_err;
        guik::AsyncBootDesc desc;
        desc.splash = {.headless_offscreen = true};
        desc.close_splash_on_error = false;
        desc.background_init = [](const guik::CancellationToken&, auto) -> std::optional<std::string> {
            return std::string("Missing asset pack");
        };
        desc.on_ready = [&]() { ready_called = true; };
        desc.on_error = [&](const std::string& msg, guik::SplashWindow*) { captured_err = msg; };
        auto handle = guik::AppWindowShell::bootAsync(app, std::move(desc));
        REQUIRE(pumpUntil(app, [&]() { return handle.isFinished(); }));
        CHECK_FALSE(ready_called);
        CHECK(captured_err == "Missing asset pack");
        REQUIRE(handle.splash() != nullptr);
        CHECK(handle.splash()->hasError());
        CHECK(handle.splash()->statusText() == "Missing asset pack");
    }

    // 3. Thrown exception path
    {
        guik::ApplicationContext app({.locale = "en-US", .headless = true});
        bool ready_called = false;
        std::string captured_err;
        guik::AsyncBootDesc desc;
        desc.splash = {.headless_offscreen = true};
        desc.close_splash_on_error = true;
        desc.background_init = [](const guik::CancellationToken&, auto) -> std::optional<std::string> {
            throw std::runtime_error("Corrupt SQLite file");
        };
        desc.on_ready = [&]() { ready_called = true; };
        desc.on_error = [&](const std::string& msg, guik::SplashWindow*) { captured_err = msg; };
        auto handle = guik::AppWindowShell::bootAsync(app, std::move(desc));
        REQUIRE(pumpUntil(app, [&]() { return handle.isFinished(); }));
        CHECK_FALSE(ready_called);
        CHECK(captured_err == "Corrupt SQLite file");
    }

    // 4. Cancellation / early close path before worker finishes
    {
        guik::ApplicationContext app({.locale = "en-US", .headless = true});
        std::promise<void> worker_started;
        auto started_fut = worker_started.get_future();
        std::atomic<bool> saw_cancel{false};
        bool ready_called = false;
        bool cancelled_called = false;

        guik::AsyncBootDesc desc;
        desc.splash = {.headless_offscreen = true};
        desc.background_init = [&](const guik::CancellationToken& tok, auto report) -> std::optional<std::string> {
            worker_started.set_value();
            for (int i = 0; i < 200; ++i) {
                if (tok.isCancelled()) {
                    saw_cancel.store(true);
                    report(0.5f, "Late update after close", "late_mod");
                    return std::nullopt;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            return std::nullopt;
        };
        desc.on_ready = [&]() { ready_called = true; };
        desc.on_cancelled = [&]() { cancelled_called = true; };
        auto handle = guik::AppWindowShell::bootAsync(app, std::move(desc));

        started_fut.wait();
        REQUIRE(handle.splash() != nullptr);
        handle.splash()->requestClose();
        app.pumpOnce(16.0f); // prunes splash while worker may still post
        REQUIRE(pumpUntil(app, [&]() { return handle.isFinished(); }));
        CHECK(handle.isCancelled());
        CHECK(saw_cancel.load());
        CHECK(cancelled_called);
        CHECK_FALSE(ready_called);
        CHECK(app.windows().windows().empty());
    }

    // 5. Empty background_init path
    {
        guik::ApplicationContext app({.locale = "en-US", .headless = true});
        app.theme().setReducedMotion(true);
        bool ready_called = false;
        guik::AsyncBootDesc desc;
        desc.splash = {.headless_offscreen = true};
        desc.on_ready = [&]() {
            ready_called = true;
            app.windows().createWindow({.title = "ImmediateMain", .headless_offscreen = true});
        };
        auto handle = guik::AppWindowShell::bootAsync(app, std::move(desc));
        REQUIRE(pumpUntil(app, [&]() { return handle.isFinished(); }));
        CHECK(ready_called);
        CHECK(app.windows().windows().size() == 1);
    }

    // 6. Error path with close_splash_on_error=true, fade_out=false, and onFinished pruning splash passes nullptr
    {
        guik::ApplicationContext app({.locale = "en-US", .headless = true});
        bool error_called = false;
        guik::SplashWindow* received_splash = reinterpret_cast<guik::SplashWindow*>(0x1);
        std::string received_msg;

        guik::AsyncBootDesc desc;
        desc.splash = {.headless_offscreen = true};
        desc.fade_out_on_success = false;
        desc.close_splash_on_error = true;
        desc.background_init = [](const guik::CancellationToken&, auto) -> std::optional<std::string> {
            return std::string("Boot failure pruned splash");
        };
        desc.on_error = [&](const std::string& msg, guik::SplashWindow* sp) {
            error_called = true;
            received_msg = msg;
            received_splash = sp;
        };
        auto handle = guik::AppWindowShell::bootAsync(app, std::move(desc));
        REQUIRE(handle.splash() != nullptr);
        handle.splash()->onFinished.connect([&]() {
            app.windows().pruneClosedWindows();
        });
        REQUIRE(pumpUntil(app, [&]() { return handle.isFinished(); }));
        CHECK(error_called);
        CHECK(received_msg == "Boot failure pruned splash");
        CHECK(received_splash == nullptr);
        CHECK(app.windows().windows().empty());
    }
}

TEST_CASE("SplashWindow::onFinished safely supports multi-slot synchronous pruning without UAF", "[splash][signal][animation]") {
    // 1. Immediate finishAndClose(false) with 4 slots where slot 0 prunes SplashWindow + churns heap
    for (int iter = 0; iter < 16; ++iter) {
        guik::ApplicationContext app({.locale = "en-US", .headless = true});
        auto* splash = app.windows().createSplash({.headless_offscreen = true});
        auto alive = splash->aliveToken();

        int slot0_count = 0;
        int later_slots_count = 0;
        bool saw_closed = false;
        std::vector<std::vector<uint8_t>> heap_churn;

        splash->onFinished.connect([&]() {
            ++slot0_count;
            saw_closed = !splash->isOpen();
            splash->forceClose();
            app.windows().pruneClosedWindows();
            for (size_t sz : {64u, 128u, 240u, 320u, 512u}) {
                heap_churn.emplace_back(sz, static_cast<uint8_t>(0xBB));
            }
        });
        splash->onFinished.connect([&]() { ++later_slots_count; });
        splash->onFinished.connect([&]() { ++later_slots_count; });
        splash->onFinished.connect([&]() { ++later_slots_count; });

        splash->finishAndClose(false);
        CHECK(slot0_count == 1);
        CHECK(later_slots_count == 0);
        CHECK(saw_closed);
        CHECK_FALSE(alive->load());
        CHECK(app.windows().windows().empty());
    }

    // 2. Tween-driven finishAndClose(true) with 4 slots where slot 0 prunes SplashWindow + churns heap
    for (int iter = 0; iter < 8; ++iter) {
        guik::ApplicationContext app({.locale = "en-US", .headless = true});
        auto* splash = app.windows().createSplash({
            .headless_offscreen = true,
            .fade_out_duration_ms = 60.0f,
        });
        auto alive = splash->aliveToken();

        int slot0_count = 0;
        int later_slots_count = 0;
        bool saw_closed_and_not_fading = false;
        std::vector<std::vector<uint8_t>> heap_churn;

        splash->onFinished.connect([&]() {
            ++slot0_count;
            saw_closed_and_not_fading = !splash->isOpen() && !splash->isFadingOut();
            splash->forceClose();
            app.windows().pruneClosedWindows();
            for (size_t sz : {64u, 128u, 240u, 320u, 512u}) {
                heap_churn.emplace_back(sz, static_cast<uint8_t>(0xCC));
            }
        });
        splash->onFinished.connect([&]() { ++later_slots_count; });
        splash->onFinished.connect([&]() { ++later_slots_count; });
        splash->onFinished.connect([&]() { ++later_slots_count; });

        splash->finishAndClose(true);
        REQUIRE(splash->isFadingOut());
        CHECK(slot0_count == 0);

        for (int step = 0; step < 5 && alive->load(); ++step) {
            app.pumpOnce(25.0f);
        }
        // Pump extra frames after destruction to verify no dangling tween/post callbacks
        app.pumpOnce(20.0f);
        app.pumpOnce(20.0f);

        CHECK(slot0_count == 1);
        CHECK(later_slots_count == 0);
        CHECK(saw_closed_and_not_fading);
        CHECK_FALSE(alive->load());
        CHECK(app.windows().windows().empty());
    }
}

TEST_CASE("Signal::emit guards against self-destruction, re-entrancy, disconnect, and move during emit", "[core][signal]") {
    // 1. Standalone unique_ptr<Signal<>> with 3 slots where slot 0 destroys the Signal
    for (int iter = 0; iter < 16; ++iter) {
        auto sig = std::make_unique<guik::Signal<>>();
        int slot0_count = 0;
        int later_slots_count = 0;
        std::vector<std::vector<uint8_t>> heap_churn;

        sig->connect([&]() {
            ++slot0_count;
            sig.reset();
            for (size_t sz : {64u, 128u, 256u, 512u}) {
                heap_churn.emplace_back(sz, static_cast<uint8_t>(0xEE));
            }
        });
        sig->connect([&]() { ++later_slots_count; });
        sig->connect([&]() { ++later_slots_count; });

        sig->emit();
        CHECK(sig == nullptr);
        CHECK(slot0_count == 1);
        CHECK(later_slots_count == 0);
    }

    // 2. Nested re-entrant emit() where inner slot destroys the Signal
    {
        auto sig = std::make_unique<guik::Signal<int>>();
        int inner_calls = 0;
        int later_slots_count = 0;
        std::vector<std::vector<uint8_t>> heap_churn;

        sig->connect([&](int depth) {
            if (depth == 0) {
                sig->emit(1);
            } else {
                ++inner_calls;
                sig.reset();
                heap_churn.emplace_back(256u, static_cast<uint8_t>(0xAA));
            }
        });
        sig->connect([&](int) { ++later_slots_count; });

        sig->emit(0);
        CHECK(sig == nullptr);
        CHECK(inner_calls == 1);
        CHECK(later_slots_count == 0);
    }

    // 3. Disconnecting a subsequent slot during emit preserves remaining live slots
    {
        guik::Signal<> sig;
        int s0 = 0, s1 = 0, s2 = 0;
        guik::ConnectionId id1 = 0;
        sig.connect([&]() {
            ++s0;
            sig.disconnect(id1);
        });
        id1 = sig.connect([&]() { ++s1; });
        sig.connect([&]() { ++s2; });

        sig.emit();
        CHECK(s0 == 1);
        CHECK(s1 == 0);
        CHECK(s2 == 1);
        CHECK(sig.slotCount() == 2);
    }

    // 4. Move construction/assignment keep distinct lifetime sentinels and guard active emit
    {
        guik::Signal<int> src;
        int moved_to_val = 0;
        int later_src_calls = 0;
        guik::Signal<int> dst;

        src.connect([&](int v) {
            moved_to_val += v;
            dst = std::move(src);
        });
        src.connect([&](int) { ++later_src_calls; });
        src.connect([&](int) { ++later_src_calls; });

        src.emit(7);
        CHECK(moved_to_val == 7);
        CHECK(later_src_calls == 0);

        // dst holds the moved slots and has its own valid sentinel; src is reusable too
        guik::Signal<int> dst2(std::move(dst));
        int src_reused = 0;
        src.connect([&](int v) { src_reused += v; });
        src.emit(3);
        CHECK(src_reused == 3);
        CHECK(dst2.slotCount() == 3);
    }
}
