#pragma once

#include <string>

#include "guik/core/signal.hpp"
#include "guik/widgets/inputs/input_widgets.hpp"
#include "guik/widgets/layout/layout_widgets.hpp"

namespace gauderio::ui {

/// Reusable framework Appearance settings panel (Theme Dark/Light/System and UI Scale).
/// Drives ApplicationContext::theme() directly so consuming apps never duplicate theme boilerplate.
/// Corner radius and motion parameters remain regulated exclusively inside GUIK tokens.
class AppearanceSettingsSection : public Container {
public:
    explicit AppearanceSettingsSection(ApplicationContext* ctx = nullptr);

    void setThemeMode(std::string_view mode, bool apply = true); // "dark" | "light" | "system"
    [[nodiscard]] const std::string& themeMode() const noexcept { return theme_mode_; }

    void syncFromTheme();
    void refreshLabels(std::string theme_lbl, std::string scale_lbl,
                       std::vector<std::string> theme_options = {});

    Signal<std::string_view> onThemeModeChanged; // "dark" | "light" | "system"
    Signal<> onAppearanceChanged;

private:
    std::string theme_mode_{"dark"};
    bool syncing_{false};

    FormField* theme_field_{nullptr};
    SegmentedButton* theme_seg_{nullptr};
    FormField* scale_field_{nullptr};
    Slider* scale_slider_{nullptr};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
