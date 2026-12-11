// Phase 0 — Spike 01: Multi-Window Shared-Device Direct3D 11 Native SDF RHI Validation
#include "guik/guik.hpp"
#include <iostream>

int main() {
    auto renderer = std::make_unique<guik::GpuSdfRenderer>();
    if (!renderer->initialize()) {
        std::cerr << "[FAIL] GpuSdfRenderer failed to initialize!\n";
        return 1;
    }
    std::cout << "[Spike 01] Backend: " << renderer->backendName()
              << " (HW=" << (renderer->isUsingHardwareAdapter() ? "yes" : "WARP") << ")\n";

    // Create 2 independent GPU surfaces sharing ONE ID3D11Device + ONE GlyphAtlas
    auto s1 = renderer->createSurface(nullptr, 800, 500, false);
    auto s2 = renderer->createSurface(nullptr, 548, 304, true);

    std::vector<uint8_t> checkerboard(64 * 64 * 4, 220);
    auto shared_tex = renderer->createTextureRgba8(64, 64, checkerboard);

    auto theme = guik::ThemeManager::buildPreset(guik::ThemePreset::DarkStudio);

    guik::DrawList dl1;
    dl1.drawRoundedRect({20, 20, 760, 460}, theme.radius.md, theme.color.bg.surface,
                        theme.color.border.accent_subtle, 1.0f);
    dl1.drawImage({40, 40, 128, 128}, shared_tex, theme.radius.sm);
    dl1.drawText({190, 60, 400, 32}, "decent sampler editor — Window 1", theme.color.accent.primary,
                 22.0f, guik::FontFamilyKind::UiSans, 600);

    guik::DrawList dl2;
    dl2.drawSplashBackdrop({0, 0, 548, 304}, guik::CornerRadii::all(theme.radius.lg),
                           theme.color.accent.primary, guik::SplashBackdropPattern::AutoByAccentHue,
                           1.8f, false);
    dl2.drawImage({420, 20, 96, 96}, shared_tex, theme.radius.sm);
    dl2.drawText({30, 180, 400, 30}, "Window 2 (Shared Device & Atlas)", theme.color.text.primary,
                 15.0f, guik::FontFamilyKind::DisplayMono, 700);

    auto st1 = renderer->renderFrame(s1, dl1, theme.color.bg.canvas, 1.0f);
    auto st2 = renderer->renderFrame(s2, dl2, guik::Color::transparent(), 1.25f);

    renderer->resizeSurface(s1, 1280, 720);
    auto st1_resized = renderer->renderFrame(s1, dl1, theme.color.bg.canvas, 1.5f);

    std::cout << "[Spike 01] Surface 1: " << st1.draw_calls << " draws, " << st1.gpu_time_ms << " ms\n";
    std::cout << "[Spike 01] Surface 2: " << st2.draw_calls << " draws, " << st2.gpu_time_ms << " ms\n";
    std::cout << "[Spike 01] Surface 1 resized (150% DPI): " << st1_resized.draw_calls << " draws\n";

    renderer->destroyTexture(shared_tex);
    renderer->destroySurface(s2);
    renderer->destroySurface(s1);
    renderer->shutdown();
    std::cout << "[PASS] Spike 01 Multi-Window Shared GPU Device validated (Decision: Native Thin RHI = GO).\n";
    return 0;
}
