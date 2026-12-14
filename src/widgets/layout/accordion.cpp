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

// 6. Accordion
void Accordion::toggleSection(size_t idx) {
    if (idx >= sections_.size()) return;
    sections_[idx].expanded = !sections_[idx].expanded;
    markVisualDirty();
    onSectionToggled.emit(idx, sections_[idx].expanded);
}

void Accordion::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    auto findIdx = [&](float py) -> int32_t {
        float y = bounds_.y;
        for (size_t i = 0; i < sections_.size(); ++i) {
            const float h = 30.0f;
            if (py >= y && py < y + h) return static_cast<int32_t>(i);
            y += h + (sections_[i].expanded ? 34.0f : 0.0f) + 4.0f;
        }
        return -1;
    };
    if (ev.kind == PointerEventKind::Move) {
        const int32_t nxt = findIdx(ev.pos.y);
        if (hovered_idx_ != nxt) { hovered_idx_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        const int32_t idx = findIdx(ev.pos.y);
        if (idx >= 0) {
            toggleSection(static_cast<size_t>(idx));
            ev.consume();
        }
    }
}

void Accordion::onRender(DrawList& dl, const ThemeTokens& theme) {
    float y = bounds_.y;
    for (size_t i = 0; i < sections_.size(); ++i) {
        const auto& s = sections_[i];
        const RectF hdr{bounds_.x, y, bounds_.w, 30.0f};
        const bool hov = (static_cast<int32_t>(i) == hovered_idx_);
        dl.drawRoundedRect(hdr, theme.radius.sm,
                           hov ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated,
                           hov ? theme.color.border.strong : theme.color.border.subtle, 1.0f);
        dl.drawText({hdr.x + 12.0f, hdr.y, hdr.w - 36.0f, hdr.h}, s.title,
                    theme.color.text.primary, theme.typography.size_sm, FontFamilyKind::UiSans,
                    theme.typography.weight_medium);
        dl.drawSvgIcon({hdr.right() - 24.0f, hdr.y + 7.0f, 16.0f, 16.0f},
                       s.expanded ? "chevron_up" : "chevron_down", theme.color.text.muted);
        y += 30.0f;
        if (s.expanded) {
            dl.drawRoundedRect({bounds_.x, y, bounds_.w, 34.0f}, theme.radius.xs, theme.color.bg.surface_subtle);
            dl.drawText({bounds_.x + 12.0f, y, bounds_.w - 24.0f, 34.0f}, s.summary_text,
                        theme.color.text.secondary, theme.typography.size_xs);
            y += 34.0f;
        }
        y += 4.0f;
    }
}

} // namespace gauderio::ui
