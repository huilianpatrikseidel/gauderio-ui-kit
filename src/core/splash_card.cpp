#include "guik/core/splash_card.hpp"
#include "guik/core/irenderer.hpp"
#include "guik/core/text_layout.hpp"

#include <algorithm>

namespace gauderio::ui {

void drawSplashCardFrame(DrawList& dl,
                         const ThemeTokens& theme,
                         RectF card,
                         CornerRadii radii,
                         const SplashCardFrameDesc& desc) {
    const float p = std::clamp(desc.alpha, 0.0f, 1.0f);
    auto fade = [p](Color c) { return c.withAlpha(c.a * p); };

    if (desc.draw_shadow) {
        dl.drawShadow(card, radii, theme.elevation.lg_blur, {0.0f, theme.elevation.lg_offset_y * p},
                      fade(theme.elevation.shadow_color));
    }

    const uint8_t card_a = desc.opaque_card ? 255 : (theme.is_dark ? 234 : 240);
    const Color base_bg = theme.is_dark ? Color::fromRgba8(18, 19, 23, card_a)
                                        : Color::fromRgba8(250, 252, 255, card_a);
    dl.drawRoundedRect(card, radii, fade(base_bg));

    if (desc.backdrop_pattern != SplashBackdropPattern::None) {
        dl.drawSplashBackdrop(card, radii, fade(theme.color.accent.primary),
                              desc.backdrop_pattern, desc.shader_time_sec, !theme.is_dark);
    }

    dl.drawRoundedRectWithAccentBar(card, radii, Color::transparent(),
                                    fade(theme.color.accent.primary.withAlpha(0.90f)), 0.0f, 2.0f);

    const float band_y = card.bottom() - desc.band_height;
    dl.drawText({card.x + 30.0f, band_y - 112.0f, card.w - 60.0f, 36.0f}, toLowerBrandUtf8(desc.app_name),
                fade(theme.color.accent.text_on_surface), 29.0f, FontFamilyKind::UiSans,
                theme.typography.weight_semibold, TextAlignH::Left, TextAlignV::Middle);
    if (!desc.subtitle.empty()) {
        dl.drawText({card.x + 30.0f, band_y - 74.0f, card.w - 60.0f, 22.0f}, std::string(desc.subtitle),
                    fade(theme.color.text.secondary), 13.5f, FontFamilyKind::UiSans,
                    theme.typography.weight_regular, TextAlignH::Left, TextAlignV::Middle);
    }

    const float ver_w = std::clamp(static_cast<float>(desc.version_text.size()) * 7.6f + 12.0f, 64.0f, 170.0f);
    if (!desc.version_text.empty()) {
        dl.drawText({card.x + 30.0f, band_y - 42.0f, ver_w, 18.0f}, std::string(desc.version_text),
                    fade(theme.color.text.primary), 11.5f, FontFamilyKind::DisplayMono,
                    theme.typography.weight_bold, TextAlignH::Left, TextAlignV::Middle);
    }
    if (!desc.engine_tag.empty()) {
        const float eng_x = card.x + 30.0f + (desc.version_text.empty() ? 0.0f : ver_w + 8.0f);
        dl.drawText({eng_x, band_y - 42.0f, std::max(40.0f, card.right() - 30.0f - eng_x), 18.0f},
                    std::string(desc.engine_tag), fade(theme.color.text.muted), 11.0f,
                    FontFamilyKind::DisplayMono, theme.typography.weight_regular,
                    TextAlignH::Left, TextAlignV::Middle);
    }

    const Color band_bg = theme.is_dark ? Color::fromRgba8(13, 14, 18, desc.opaque_card ? 220 : 210)
                                        : Color::fromRgba8(244, 246, 250, desc.opaque_card ? 234 : 225);
    dl.drawRoundedRect({card.x, band_y, card.w, desc.band_height}, CornerRadii::bottom(radii.bl), fade(band_bg));
    dl.drawLine({card.x, band_y}, {card.right(), band_y}, 1.0f, fade(theme.color.border.subtle));
    dl.drawRoundedRect(card.inset(Insets::all(0.5f)), radii, Color::transparent(),
                       fade(theme.color.border.accent_subtle), 1.0f);
}

} // namespace gauderio::ui
