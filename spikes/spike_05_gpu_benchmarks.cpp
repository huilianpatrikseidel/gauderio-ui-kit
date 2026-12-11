// Phase 0 — Spike 05: Empirical Hardware/WARP GPU + Waveform + 100k DataTable Benchmarks
#include "guik/guik.hpp"
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <vector>

int main() {
    auto renderer = std::make_unique<guik::GpuSdfRenderer>();
    if (!renderer->initialize()) {
        std::cerr << "[FAIL] Renderer init failed\n";
        return 1;
    }

    auto theme = guik::ThemeManager::buildPreset(guik::ThemePreset::DarkStudio);
    auto surf = renderer->createSurface(nullptr, 1280, 720, false);

    // Benchmark 1: 100 Knobs + 16 LevelMeters + 1 SpectrumAnalyzer (D3D11 GPU)
    guik::ApplicationContext app({.headless = true});
    guik::Widget bench_root(&app);
    bench_root.setBoundsDirect({0, 0, 1280, 720});

    std::vector<std::unique_ptr<guik::Knob>> knobs;
    for (int i = 0; i < 100; ++i) {
        auto k = std::make_unique<guik::Knob>("P" + std::to_string(i), guik::KnobStyle::FlatArc, &app);
        k->setBoundsDirect({static_cast<float>((i % 20) * 62), static_cast<float>((i / 20) * 90), 60, 88});
        k->setValue(static_cast<double>((i * 7) % 100), false);
        knobs.push_back(std::move(k));
    }
    auto meter_src = std::make_shared<guik::AtomicMeterData>();
    meter_src->publish(-4.2f, -10.5f);
    std::vector<std::unique_ptr<guik::LevelMeter>> meters;
    for (int i = 0; i < 16; ++i) {
        auto m = std::make_unique<guik::LevelMeter>(&app);
        m->setSources(meter_src, meter_src);
        m->tickDisplay(0.016f);
        m->setBoundsDirect({static_cast<float>(i * 48), 460.0f, 44.0f, 170.0f});
        meters.push_back(std::move(m));
    }
    auto spec_mb = std::make_shared<guik::LatestFrameMailbox<guik::SpectrumFrame<>>>();
    {
        auto& f = spec_mb->writeBuffer();
        f.bin_count = 64;
        for (uint32_t i = 0; i < 64; ++i) f.magnitudes_db[i] = -60.0f + 45.0f * std::sin(i * 0.15f);
        spec_mb->publish();
    }
    guik::SpectrumAnalyzer spec(&app);
    spec.setMailbox(spec_mb);
    spec.setBoundsDirect({780, 460, 480, 170});

    double avg_cpu_ms = 0.0, avg_gpu_ms = 0.0;
    uint32_t last_draws = 0, last_prims = 0;
    constexpr int kIters = 20;
    for (int it = 0; it < kIters; ++it) {
        guik::DrawList dl;
        for (auto& k : knobs) k->onRender(dl, theme);
        for (auto& m : meters) m->onRender(dl, theme);
        spec.onRender(dl, theme);
        auto st = renderer->renderFrame(surf, dl, theme.color.bg.canvas, 1.0f);
        if (it >= 2) {
            avg_cpu_ms += st.cpu_encode_ms;
            avg_gpu_ms += st.gpu_time_ms;
            last_draws = st.draw_calls;
            last_prims = st.sdf_primitives;
        }
    }
    avg_cpu_ms /= (kIters - 2);
    avg_gpu_ms /= (kIters - 2);

    // Benchmark 2: WaveformPeakData Pyramid Zoom Query (10M samples -> 320 visual columns)
    std::vector<float> synth_samples(2'000'000);
    for (size_t i = 0; i < synth_samples.size(); ++i) {
        synth_samples[i] = 0.7f * std::sin(static_cast<float>(i) * 0.013f) *
                           std::cos(static_cast<float>(i) * 0.00031f);
    }
    auto peaks = guik::WaveformPeakData::buildFromSamples(synth_samples, 48000.0, 64);
    std::vector<guik::WaveformPeakData::PeakBucket> cols(320);
    const auto w0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 1000; ++i) {
        peaks->queryRange(static_cast<size_t>(i * 500), static_cast<size_t>(i * 500 + 800'000), cols);
    }
    const double wave_query_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - w0).count() / 1000.0;

    // Benchmark 3: 100,000-row Virtualized DataTable Scroll + DrawList Encode
    guik::DataTable table(&app);
    table.setBoundsDirect({0, 0, 800, 500});
    table.setColumns({{"tag", "EXIF Tag", 240, true}, {"val", "Value", 360, true}});
    table.setVirtualRowProvider(100'000, [](size_t idx) {
        return guik::TableRow{idx + 1, {"EXIF.Tag_" + std::to_string(idx), "Val_" + std::to_string(idx * 3)}};
    });
    const auto dt0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 200; ++i) {
        table.setScrollOffset({0.0f, static_cast<float>(i * 12000)});
        guik::DrawList dl;
        table.onRender(dl, theme);
    }
    const double table_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - dt0).count() / 200.0;

    std::cout << std::fixed << std::setprecision(3);
    std::cout << "=== PHASE 0 EMPIRICAL BENCHMARK REPORT ===\n";
    std::cout << "Adapter: " << renderer->backendName() << "\n";
    std::cout << "1. 100 Knobs + 16 LevelMeters + Spectrum: CPU=" << avg_cpu_ms
              << " ms | GPU=" << avg_gpu_ms << " ms | Draws=" << last_draws
              << " | SDF Prims=" << last_prims << "\n";
    std::cout << "2. WaveformPeakData zoom query (2M samples -> 320 cols): " << wave_query_ms << " ms/frame\n";
    std::cout << "3. 100,000-row Virtualized DataTable scroll+encode: " << table_ms << " ms/frame\n";

    renderer->destroySurface(surf);
    renderer->shutdown();
    return 0;
}
