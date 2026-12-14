#include "guik/widgets/overlays/appearance_settings.hpp"
#include "guik/core/application.hpp"
#include "guik/platform/platform_info.hpp"

#include <cmath>

namespace gauderio::ui {

AppearanceSettingsSection::AppearanceSettingsSection(ApplicationContext* ctx) : Container(ctx) {
    style().direction = FlexDirection::Column;
    setGap(SpacingToken::Sm);

    theme_field_ = emplaceChild<FormField>("Theme", FormFieldLayout::Row, ctx);
    theme_seg_ = theme_field_->setControl<SegmentedButton>(ctx);
    theme_seg_->setSegments({"Dark", "Light", "System"});
    theme_seg_->style().height = 30.0f;
    theme_seg_->onSelectionChanged.connect([this](size_t idx) {
        if (syncing_) return;
        static constexpr const char* kModes[3] = {"dark", "light", "system"};
        setThemeMode(kModes[idx % 3], true);
    });

    scale_field_ = emplaceChild<FormField>("UI Scale", FormFieldLayout::Row, ctx);
    scale_slider_ = scale_field_->setControl<Slider>(ctx);
    scale_slider_->setRange(0.75, 1.75, 0.05);
    scale_slider_->setDecimals(2);
    scale_slider_->setValueSuffix("x");
    scale_slider_->setDefaultValue(1.0);
    scale_slider_->style().height = 28.0f;
    scale_slider_->onValueCommitted.connect([this](double v) {
        if (syncing_ || !ctx_) return;
        ctx_->theme().setUiScale(static_cast<float>(v));
        onAppearanceChanged.emit();
    });

    syncFromTheme();
}

void AppearanceSettingsSection::setThemeMode(std::string_view mode, bool apply) {
    if (mode != "dark" && mode != "light" && mode != "system") mode = "dark";
    theme_mode_ = std::string(mode);
    syncing_ = true;
    if (theme_seg_) {
        const size_t idx = (theme_mode_ == "dark") ? 0 : (theme_mode_ == "light" ? 1 : 2);
        theme_seg_->setSelectedIndex(idx, false);
    }
    syncing_ = false;

    if (apply && ctx_) {
        bool use_dark = true;
        if (theme_mode_ == "light") use_dark = false;
        else if (theme_mode_ == "system") use_dark = Platform::systemPrefersDark();
        ctx_->theme().setPreset(use_dark ? ThemePreset::DarkStudio : ThemePreset::LightDaylight, true);
    }
    onThemeModeChanged.emit(theme_mode_);
    onAppearanceChanged.emit();
}

void AppearanceSettingsSection::syncFromTheme() {
    if (!ctx_) return;
    syncing_ = true;
    const auto& t = ctx_->tokens();
    if (theme_seg_) {
        size_t idx = 0;
        if (theme_mode_ == "system") idx = 2;
        else idx = t.is_dark ? 0 : 1;
        theme_seg_->setSelectedIndex(idx, false);
    }
    if (scale_slider_) scale_slider_->setValue(t.effect.user_ui_scale, false);
    syncing_ = false;
}

void AppearanceSettingsSection::refreshLabels(std::string theme_lbl, std::string scale_lbl,
                                              std::vector<std::string> theme_options) {
    if (theme_field_) theme_field_->setLabel(std::move(theme_lbl));
    if (scale_field_) scale_field_->setLabel(std::move(scale_lbl));
    if (theme_seg_ && !theme_options.empty()) theme_seg_->setSegments(std::move(theme_options));
}

} // namespace gauderio::ui
