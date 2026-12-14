#include "guik/widgets/inputs/input_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/text_layout.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

// 74. TagInput (Chips)
TagInput::TagInput(ApplicationContext* ctx) : InputControl(ctx) { style().height = 36.0f; }

void TagInput::addTag(std::string tag) {
    if (tag.empty()) return;
    tags_.push_back(std::move(tag));
    markVisualDirty();
    onTagsChanged.emit(tags_);
}

void TagInput::removeTag(size_t idx) {
    if (idx >= tags_.size()) return;
    tags_.erase(tags_.begin() + static_cast<ptrdiff_t>(idx));
    markVisualDirty();
    onTagsChanged.emit(tags_);
}

void TagInput::onPointerEvent(PointerEvent& ev) {
    InputControl::onPointerEvent(ev);
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        float x = bounds_.x + 6.0f;
        for (size_t i = 0; i < tags_.size(); ++i) {
            const float cw = static_cast<float>(tags_[i].size()) * 7.2f + 28.0f;
            if (ev.pos.x >= x + cw - 18.0f && ev.pos.x <= x + cw) {
                removeTag(i);
                ev.consume();
                return;
            }
            x += cw + 6.0f;
        }
    }
}

void TagInput::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.input,
                       hovered_ ? theme.color.border.strong : theme.color.border.def, 1.0f);
    float x = bounds_.x + 6.0f;
    for (const auto& tag : tags_) {
        const float cw = static_cast<float>(tag.size()) * 7.2f + 28.0f;
        if (x + cw > bounds_.right() - 8.0f) break;
        const RectF chip{x, bounds_.y + 6.0f, cw, bounds_.h - 12.0f};
        dl.drawRoundedRect(chip, chip.h * 0.5f, theme.color.bg.surface_selected, theme.color.accent.primary, 1.0f);
        dl.drawText({chip.x + 10.0f, chip.y, cw - 22.0f, chip.h}, tag, theme.color.text.primary, 11.5f);
        dl.drawSvgIcon({chip.right() - 15.0f, chip.center().y - 4.0f, 8.0f, 8.0f}, "close", theme.color.text.secondary);
        x += cw + 6.0f;
    }
    if (x + 80.0f < bounds_.right()) {
        dl.drawText({x + 6.0f, bounds_.y, bounds_.right() - x - 12.0f, bounds_.h}, placeholder_,
                    theme.color.text.muted, 11.5f);
    }
}

} // namespace gauderio::ui
