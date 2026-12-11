#include "guik/widgets/overlays/appearance_settings.hpp"
#include "guik/core/application.hpp"
#include "guik/platform/win32_chrome.hpp"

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
    scale_slider_->setDefaultValue(1.0);
    scale_slider_->style().height = 28.0f;
    scale_slider_->onValueCommitted.connect([this](double v) {
        if (syncing_ || !ctx_) return;
        ctx_->theme().setUiScale(static_cast<float>(v));
        onAppearanceChanged.emit();
    });

    radius_field_ = emplaceChild<FormField>("Corner Radius", FormFieldLayout::Row, ctx);
    radius_slider_ = radius_field_->setControl<Slider>(ctx);
    radius_slider_->setRange(0.0, 12.0, 1.0);
    radius_slider_->setDefaultValue(4.0);
    radius_slider_->style().height = 28.0f;
    radius_slider_->onValueCommitted.connect([this](double v) {
        if (syncing_ || !ctx_) return;
        ctx_->theme().setComponentCornerRadius(static_cast<float>(v));
        ctx_->theme().setCardCornerRadius(std::clamp(static_cast<float>(v) * 1.5f + 2.0f, 0.0f, 20.0f));
        onAppearanceChanged.emit();
    });

    blur_field_ = emplaceChild<FormField>("Backdrop Blur", FormFieldLayout::Row, ctx);
    blur_seg_ = blur_field_->setControl<SegmentedButton>(ctx);
    blur_seg_->setSegments({"Off", "Fast", "High"});
    blur_seg_->style().height = 30.0f;
    blur_seg_->onSelectionChanged.connect([this](size_t idx) {
        if (syncing_ || !ctx_) return;
        ctx_->theme().setBlurQuality(static_cast<BlurQuality>(std::min<size_t>(idx, 2)));
        onAppearanceChanged.emit();
    });

    reduced_motion_toggle_ = emplaceChild<Toggle>("Reduced Motion", ctx);
    reduced_motion_toggle_->onValueChanged.connect([this](bool checked) {
        if (syncing_ || !ctx_) return;
        ctx_->theme().setReducedMotion(checked);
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
        else if (theme_mode_ == "system") use_dark = Win32WindowChrome::systemPrefersDark();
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
    if (radius_slider_) radius_slider_->setValue(t.radius.base, false);
    if (blur_seg_) blur_seg_->setSelectedIndex(static_cast<size_t>(t.effect.blur_quality) % 3, false);
    if (reduced_motion_toggle_) reduced_motion_toggle_->setChecked(t.motion.reduced_motion, false);
    syncing_ = false;
}

void AppearanceSettingsSection::refreshLabels(std::string theme_lbl, std::string scale_lbl,
                                              std::string radius_lbl, std::string blur_lbl,
                                              std::string reduced_motion_lbl) {
    if (theme_field_) theme_field_->setLabel(std::move(theme_lbl));
    if (scale_field_) scale_field_->setLabel(std::move(scale_lbl));
    if (radius_field_) radius_field_->setLabel(std::move(radius_lbl));
    if (blur_field_) blur_field_->setLabel(std::move(blur_lbl));
    if (reduced_motion_toggle_) reduced_motion_toggle_->setLabel(std::move(reduced_motion_lbl));
}

} // namespace gauderio::ui
