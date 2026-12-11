// Example 1: Exif GUI Editor Minimal Blueprint (Links ONLY guik::widgets_std — ZERO music widgets!)
#include "guik/core/application.hpp"
#include "guik/platform/win32_chrome.hpp"
#include "guik/render/sdf_renderer.hpp"
#include "guik/widgets/inputs/input_widgets.hpp"
#include "guik/widgets/layout/layout_widgets.hpp"
#include "guik/widgets/overlays/overlay_widgets.hpp"

int main() {
    guik::ApplicationContext app({
        .initial_theme = guik::ThemePreset::LightDaylight,
        .locale = "pt-BR",
    });
    app.setRenderer(guik::createDefaultRenderer(false));

    auto* win = app.windows().createWindow({
        .title = "exif gui editor",
        .size = {1280, 780},
        .chrome_mode = guik::WindowChromeMode::CustomStandard,
    });
    guik::Win32WindowChrome::attach(win);

    win->titleBar()->setMenuLabels({"Arquivo", "Editar", "Metadados", "Lote"});
    win->titleBar()->workspaceSwitcher()->setWorkspaces({
        {"gallery",  "1. Gallery"},
        {"metadata", "2. Metadata"},
        {"map",      "3. Map"},
        {"batch",    "4. Batch Queue"},
    });

    auto* host = win->contentHost();
    host->style().direction = guik::FlexDirection::Row;
    host->style().padding = guik::Insets::all(12.0f);
    host->style().gap = 12.0f;

    auto* vp = host->emplaceChild<guik::ImageViewport>(&app);
    vp->style().flex_grow = 1.2f;

    auto* inspector = host->emplaceChild<guik::Card>("PROPRIEDADES EXIF / IPTC / XMP", &app);
    inspector->style().flex_grow = 1.0f;
    auto* dt = inspector->emplaceChild<guik::DatePicker>(true, &app);
    dt->setDateString("2026:11:20 20:30:00");
    auto* tags = inspector->emplaceChild<guik::TagInput>(&app);
    tags->setTags({"paisagem", "canon-r5", "raw"});
    auto* table = inspector->emplaceChild<guik::DataTable>(&app);
    table->style().flex_grow = 1.0f;
    table->setColumns({{"tag", "Tag", 160, true}, {"val", "Valor", 220, true}});
    table->setVirtualRowProvider(100'000, [](size_t idx) {
        return guik::TableRow{idx + 1, {"EXIF.Field_" + std::to_string(idx), "Value " + std::to_string(idx)}};
    });

    return app.run();
}
