#pragma once

#include "guik/widgets/layout/layout_widgets.hpp"

#include <algorithm>

namespace gauderio::ui::detail {

[[nodiscard]] inline float resolveShapeRadiusPx(ShapeRadius r,
                                                const ThemeTokens& theme,
                                                float default_px,
                                                float max_half_extent = 9999.0f) noexcept {
    float raw = default_px;
    switch (r) {
        case ShapeRadius::Default: raw = default_px; break;
        case ShapeRadius::None:    raw = theme.radius.none; break;
        case ShapeRadius::Xs:      raw = theme.radius.xs; break;
        case ShapeRadius::Sm:      raw = theme.radius.sm; break;
        case ShapeRadius::Md:      raw = theme.radius.md; break;
        case ShapeRadius::Lg:      raw = theme.radius.lg; break;
        case ShapeRadius::Card:    raw = theme.radius.card; break;
        case ShapeRadius::Pill:    raw = theme.radius.pill; break;
    }
    return std::min(raw, std::max(0.0f, max_half_extent));
}

} // namespace gauderio::ui::detail
