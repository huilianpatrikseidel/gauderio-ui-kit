#include "guik/widgets/layout/layout_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/render/offscreen_renderer.hpp"
#include "layout_internal.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

// 2b. FormField
FormField::FormField(std::string label, FormFieldLayout layout, ApplicationContext* ctx)
    : Widget(ctx), layout_(layout) {
    if (layout_ == FormFieldLayout::Row) {
        style().direction = FlexDirection::Row;
        style().align_items = AlignItems::Center;
        setGap(SpacingToken::Sm);
    } else {
        style().direction = FlexDirection::Column;
        style().align_items = AlignItems::Stretch;
        setGap(SpacingToken::Xs);
    }

    label_ = emplaceChild<Label>(std::move(label), ctx);
    label_->setRole(TextRole::FieldLabel);
    if (layout_ == FormFieldLayout::Row) {
        label_->style().width = 112.0f;
        label_->style().flex_shrink = 0.0f;
    }

    control_host_ = emplaceChild<Widget>(ctx);
    control_host_->style().direction = FlexDirection::Row;
    control_host_->style().align_items = AlignItems::Center;
    control_host_->setGap(SpacingToken::Xs);
    if (layout_ == FormFieldLayout::Row) {
        control_host_->style().flex_grow = 1.0f;
    }
}

void FormField::setLabel(std::string label) {
    if (label_) label_->setText(std::move(label));
}

void FormField::setLabelWidth(float w_dp) {
    if (label_ && layout_ == FormFieldLayout::Row) {
        label_->style().width = std::max(32.0f, w_dp);
    }
}

} // namespace gauderio::ui
