#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/splash_card.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/core/window/window_components.hpp"
#include "guik_embedded_assets.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

// ============================================================================
// WorkspaceSwitcher (Transparent TitleBar Tabs — Marked ONLY by 2dp Accent Line!)
// ============================================================================
WorkspaceSwitcher::WorkspaceSwitcher(ApplicationContext* ctx) : Control(ctx) {
    style().height = 44.0f;
}

int32_t WorkspaceSwitcher::activeIndex() const noexcept {
    for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].id == active_id_) return static_cast<int32_t>(i);
    }
    return 0;
}

void WorkspaceSwitcher::setWorkspaces(std::vector<WorkspaceItem> items) {
    items_ = std::move(items);
    if (active_id_.empty() && !items_.empty()) active_id_ = items_.front().id;
    indicator_slot_ = static_cast<float>(activeIndex());
    markVisualDirty();
}

void WorkspaceSwitcher::setWorkspaceDirty(std::string_view id, bool dirty) {
    for (auto& it : items_) {
        if (it.id == id) {
            if (it.dirty != dirty) {
                it.dirty = dirty;
                markVisualDirty();
            }
            return;
        }
    }
}

void WorkspaceSwitcher::setWorkspaceEnabled(std::string_view id, bool enabled) {
    for (auto& it : items_) {
        if (it.id == id) {
            if (it.enabled != enabled) {
                it.enabled = enabled;
                markVisualDirty();
            }
            return;
        }
    }
}

void WorkspaceSwitcher::setActiveId(std::string id, bool emit_signal) {
    if (active_id_ == id) return;
    std::string old = active_id_;
    active_id_ = std::move(id);
    const float target_slot = static_cast<float>(activeIndex());
    slot_strip::animateIndicator(this, ctx_, indicator_anim_id_, indicator_slot_, target_slot, emit_signal);
    markVisualDirty();
    if (emit_signal) onSelectionChanged.emit(active_id_, old);
}

void WorkspaceSwitcher::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (items_.empty() || bounds_.w <= 0.0f) return;
    const int32_t idx = slot_strip::hitSlotIndex(bounds_, items_.size(), ev.pos.x);
    if (ev.kind == PointerEventKind::Move) {
        if (idx >= 0 && hovered_idx_ != idx) { hovered_idx_ = idx; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        hovered_idx_ = -1;
        markVisualDirty();
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (idx >= 0 && items_[static_cast<size_t>(idx)].enabled) {
            setActiveId(items_[static_cast<size_t>(idx)].id, true);
            ev.consume();
        }
    }
}

void WorkspaceSwitcher::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (items_.empty()) return;
    const float slot_w = bounds_.w / static_cast<float>(items_.size());
    for (size_t i = 0; i < items_.size(); ++i) {
        const RectF r{bounds_.x + static_cast<float>(i) * slot_w, bounds_.y, slot_w, bounds_.h};
        const bool en = items_[i].enabled;
        const bool active = (items_[i].id == active_id_);
        const bool hovered = en && (static_cast<int32_t>(i) == hovered_idx_);
        // STRICT DESIGN RULE: 100% transparent background — marked ONLY by 2dp bottom accent line!
        const Color txt_col = !en
            ? theme.color.text.disabled
            : (active ? theme.color.text.primary
                      : (hovered ? theme.color.text.secondary : theme.color.text.muted));
        dl.drawText(r, items_[i].label, txt_col, theme.typography.size_sm,
                    FontFamilyKind::UiSans, active ? theme.typography.weight_semibold : theme.typography.weight_regular,
                    TextAlignH::Center, TextAlignV::Middle);
        if (items_[i].dirty) {
            dl.drawCircle({r.right() - 10.0f, r.y + 12.0f}, 3.0f, theme.color.accent.primary);
        }
        if (!active && hovered) {
            slot_strip::drawHoverUnderline(dl, theme, r, false, std::min(16.0f, slot_w * 0.16f));
        }
    }
    slot_strip::drawGlidingAccentIndicator(dl, theme, bounds_, items_.size(),
                                           indicator_slot_, false, std::min(12.0f, slot_w * 0.12f));
}

} // namespace gauderio::ui
