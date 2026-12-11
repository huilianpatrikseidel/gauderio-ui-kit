#pragma once

#include <string>

#include "guik/core/signal.hpp"
#include "guik/widgets/inputs/input_widgets.hpp"
#include "guik/widgets/layout/layout_widgets.hpp"

namespace gauderio::ui {

/// Reusable framework Appearance settings panel (Theme Dark/Light/System/HighContrast,
/// UI Scale, Corner Radius, Blur Quality, Reduced Motion). Drives ApplicationContext::theme()
/// directly so consuming apps never duplicate theme settings UI boilerplate.
class AppearanceSettingsSection : public Container {
public:
    explicit AppearanceSettingsSection(ApplicationContext* ctx = nullptr);

    void setThemeMode(std::string_view mode, bool apply = true); // "dark" | "light" | "system"
    [[nodiscard]] const std::string& themeMode() const noexcept { return theme_mode_; }

    void syncFromTheme();
    void refreshLabels(std::string theme_lbl, std::string scale_lbl,
                       std::string radius_lbl, std::string blur_lbl,
                       std::string reduced_motion_lbl);

    Signal<std::string_view> onThemeModeChanged; // "dark" | "light" | "system"
    Signal<> onAppearanceChanged;

private:
    std::string theme_mode_{"dark"};
    bool syncing_{false};

    FormField* theme_field_{nullptr};
    SegmentedButton* theme_seg_{nullptr};
    FormField* scale_field_{nullptr};
    Slider* scale_slider_{nullptr};
    FormField* radius_field_{nullptr};
    Slider* radius_slider_{nullptr};
    FormField* blur_field_{nullptr};
    SegmentedButton* blur_seg_{nullptr};
    Toggle* reduced_motion_toggle_{nullptr};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
