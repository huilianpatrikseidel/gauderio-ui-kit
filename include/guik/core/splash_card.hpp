#pragma once

#include <string_view>

#include "guik/core/irenderer.hpp"
#include "guik/core/theme_tokens.hpp"
#include "guik/core/types.hpp"

namespace gauderio::ui {

class DrawList;

struct SplashCardFrameDesc {
    std::string_view app_name;
    std::string_view subtitle;
    std::string_view version_text;
    std::string_view engine_tag;
    SplashBackdropPattern backdrop_pattern{SplashBackdropPattern::AutoByAccentHue};
    float shader_time_sec{1.8f};
    float band_height{92.0f};
    float alpha{1.0f};
    bool opaque_card{true};
    bool draw_shadow{false};
};

/// Shared Splash / About card renderer (backdrop shader, 2dp accent hairline,
/// lowered typographic brand block, bottom frosted band, and subtle outline).
void drawSplashCardFrame(DrawList& dl,
                         const ThemeTokens& theme,
                         RectF card,
                         CornerRadii radii,
                         const SplashCardFrameDesc& desc);

} // namespace gauderio::ui
