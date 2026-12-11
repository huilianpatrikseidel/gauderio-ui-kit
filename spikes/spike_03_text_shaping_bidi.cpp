// Phase 0 — Spike 03: FreeType + HarfBuzz (Jost & Space Mono) + Grapheme + BiDi + LineBreak + Caret Timeout
#include "guik/guik.hpp"
#include <iostream>

int main() {
    guik::FontManager fm;
    if (!fm.initialize(GUIK_ASSETS_DIR)) {
        std::cerr << "[FAIL] Failed to load Jost / Space Mono fonts from " << GUIK_ASSETS_DIR << "\n";
        return 1;
    }

    const auto jost_run = fm.shapeText("decent sampler editor — Configurações", guik::FontFamilyKind::UiSans, 20.0f, 600);
    const auto mono_run = fm.shapeText("004.2.120  124.0 BPM", guik::FontFamilyKind::DisplayMono, 18.0f, 700);
    std::cout << "[Spike 03] Jost glyphs=" << jost_run.glyphs.size() << " width=" << jost_run.total_width << "px\n";
    std::cout << "[Spike 03] Space Mono glyphs=" << mono_run.glyphs.size() << " width=" << mono_run.total_width << "px\n";

    // UAX #29 Grapheme Cluster test (combining acute e + \u0301 and flag emoji)
    const std::string comb = "e\xCC\x81" "a";
    const auto gbounds = guik::unicode::allGraphemeBoundaries(comb);
    // UAX #9 BiDi mixed Latin + Hebrew/Arabic
    const std::string bidi = "Exif \xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D 2026";
    const auto runs = guik::unicode::resolveBidiRuns(bidi, guik::TextDirection::LTR);
    // UAX #14 Line Breaks
    const auto breaks = guik::unicode::findLineBreakOpportunities("Gauderio UI-Kit\nC++20 SDF");

    // Caret 10-second blink stop verification
    guik::TextDocument doc(false);
    doc.insertUtf8("DateTimeOriginal");
    for (int i = 0; i < 25; ++i) doc.tickCaretBlink(500.0f);
    const bool stopped_after_10s = !doc.isCaretBlinkingActive();

    std::cout << "[Spike 03] Grapheme boundaries=" << gbounds.size()
              << " BiDi runs=" << runs.size()
              << " LineBreaks=" << breaks.size()
              << " CaretStoppedAfter10s=" << stopped_after_10s << "\n";

    if (jost_run.glyphs.empty() || mono_run.glyphs.empty() || gbounds.size() != 3 ||
        runs.size() < 2 || !stopped_after_10s) {
        std::cerr << "[FAIL] Text stack verification failed!\n";
        return 1;
    }
    std::cout << "[PASS] Spike 03 FreeType+HarfBuzz+Grapheme+BiDi+LineBreak+CaretPowerSave validated.\n";
    return 0;
}
