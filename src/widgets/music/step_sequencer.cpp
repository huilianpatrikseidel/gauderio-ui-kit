#include "guik/widgets/music/music_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/text_layout.hpp"
#include "music_internal.hpp"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

StepSequencer::StepSequencer(size_t lanes, size_t steps, ApplicationContext* ctx)
    : Control(ctx), lanes_(std::max<size_t>(1, lanes)), steps_(std::clamp<size_t>(steps, 4, 64)),
      grid_(lanes_ * steps_), lane_notes_(lanes_, 60) {
    style().height = 128.0f;
}

void StepSequencer::setDimensions(size_t lanes, size_t steps) {
    const size_t new_lanes = std::max<size_t>(1, lanes);
    const size_t new_steps = std::clamp<size_t>(steps, 4, 64);
    std::vector<StepCellState> next(new_lanes * new_steps);
    for (size_t l = 0; l < std::min(lanes_, new_lanes); ++l) {
        for (size_t s = 0; s < std::min(steps_, new_steps); ++s) {
            next[l * new_steps + s] = grid_[l * steps_ + s];
        }
    }
    lanes_ = new_lanes;
    steps_ = new_steps;
    grid_ = std::move(next);
    lane_notes_.resize(lanes_, 60);
    markVisualDirty();
}

void StepSequencer::setStep(size_t lane, size_t step, float vel) {
    if (lane < lanes_ && step < steps_) {
        grid_[lane * steps_ + step].velocity = std::clamp(vel, 0.0f, 1.0f);
        markVisualDirty();
    }
}

void StepSequencer::setStepData(size_t lane, size_t step, float velocity, float gate, float probability) {
    if (lane < lanes_ && step < steps_) {
        grid_[lane * steps_ + step] = {
            std::clamp(velocity, 0.0f, 1.0f),
            std::clamp(gate, 0.1f, 1.0f),
            std::clamp(probability, 0.0f, 1.0f)
        };
        markVisualDirty();
    }
}

StepCellState StepSequencer::stepData(size_t lane, size_t step) const noexcept {
    if (lane < lanes_ && step < steps_) return grid_[lane * steps_ + step];
    return {};
}

std::string StepSequencer::tooltipForPoint(Vec2F pos) const {
    constexpr float kRulerH = 18.0f;
    if (!bounds_.contains(pos) || pos.y < bounds_.y + kRulerH || steps_ == 0 || lanes_ == 0) {
        return tooltipText();
    }
    const float body_h = std::max(1.0f, bounds_.h - kRulerH);
    const size_t s = std::min(steps_ - 1, static_cast<size_t>(std::max(0.0f, pos.x - bounds_.x) / (bounds_.w / static_cast<float>(steps_))));
    const size_t l = std::min(lanes_ - 1, static_cast<size_t>(std::max(0.0f, pos.y - (bounds_.y + kRulerH)) / (body_h / static_cast<float>(lanes_))));
    const auto& st = grid_[l * steps_ + s];
    const uint8_t note = (l < lane_notes_.size()) ? lane_notes_[l] : 60;
    const int vel_midi = static_cast<int>(std::round(st.velocity * 127.0f));
    const int gate_pct = static_cast<int>(std::round(st.gate * 100.0f));
    const int prob_pct = static_cast<int>(std::round(st.probability * 100.0f));
    std::ostringstream oss;
    oss << "Step " << (s + 1)
        << " • Note: " << midiNoteToName(note) << " (" << static_cast<int>(note) << ")"
        << " • Vel: " << vel_midi
        << " • Gate: " << gate_pct << "%"
        << " • Prob: " << prob_pct << "%";
    return oss.str();
}

void StepSequencer::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    constexpr float kRulerH = 18.0f;
    if (steps_ == 0 || lanes_ == 0 || bounds_.w <= 0.0f || bounds_.h <= kRulerH) return;
    const float body_h = bounds_.h - kRulerH;

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (ev.pos.y < bounds_.y + kRulerH) return;
        const size_t s = std::min(steps_ - 1, static_cast<size_t>(std::max(0.0f, ev.pos.x - bounds_.x) / (bounds_.w / static_cast<float>(steps_))));
        const size_t l = std::min(lanes_ - 1, static_cast<size_t>(std::max(0.0f, ev.pos.y - (bounds_.y + kRulerH)) / (body_h / static_cast<float>(lanes_))));
        drag_lane_ = static_cast<int32_t>(l);
        drag_step_ = static_cast<int32_t>(s);
        drag_start_y_ = ev.pos.y;
        drag_start_state_ = grid_[l * steps_ + s];
        drag_moved_ = false;
        ev.consume();
    } else if (ev.kind == PointerEventKind::Move && drag_lane_ >= 0 && drag_step_ >= 0) {
        const float dy = drag_start_y_ - ev.pos.y;
        if (std::abs(dy) >= 4.0f) drag_moved_ = true;
        if (drag_moved_) {
            auto& cell = grid_[static_cast<size_t>(drag_lane_) * steps_ + static_cast<size_t>(drag_step_)];
            if (hasMod(ev.mods, KeyMod::Shift)) {
                const float base_gate = drag_start_state_.gate;
                cell.gate = std::clamp(base_gate + dy / 90.0f, 0.1f, 1.0f);
                if (cell.velocity <= 0.05f) cell.velocity = 0.85f;
            } else {
                const float base_vel = (drag_start_state_.velocity > 0.05f) ? drag_start_state_.velocity : 0.70f;
                cell.velocity = std::clamp(base_vel + dy / 90.0f, 0.08f, 1.0f);
            }
            onStepChanged.emit(static_cast<size_t>(drag_lane_), static_cast<size_t>(drag_step_), cell.velocity);
            onStepDataChanged.emit(static_cast<size_t>(drag_lane_), static_cast<size_t>(drag_step_),
                                   cell.velocity, cell.gate, cell.probability);
            markVisualDirty();
            ev.consume();
        }
    } else if (ev.kind == PointerEventKind::Up && drag_lane_ >= 0 && drag_step_ >= 0) {
        const size_t l = static_cast<size_t>(drag_lane_);
        const size_t s = static_cast<size_t>(drag_step_);
        drag_lane_ = -1;
        drag_step_ = -1;
        if (!drag_moved_) {
            auto& cell = grid_[l * steps_ + s];
            cell.velocity = (cell.velocity > 0.05f) ? 0.0f : 0.85f;
            onStepChanged.emit(l, s, cell.velocity);
            onStepDataChanged.emit(l, s, cell.velocity, cell.gate, cell.probability);
            markVisualDirty();
        }
        drag_moved_ = false;
        ev.consume();
    }
}

void StepSequencer::onRender(DrawList& dl, const ThemeTokens& theme) {
    constexpr float kRulerH = 18.0f;
    const float cw = bounds_.w / static_cast<float>(std::max<size_t>(1, steps_));
    const float body_h = std::max(12.0f, bounds_.h - kRulerH);
    const float ch = body_h / static_cast<float>(std::max<size_t>(1, lanes_));

    // Top numbered step ruler with 4-beat grouping
    dl.drawRoundedRect({bounds_.x, bounds_.y, bounds_.w, kRulerH - 2.0f}, theme.radius.xs, theme.color.bg.surface_subtle);
    for (size_t s = 0; s < steps_; ++s) {
        const bool play_col = (static_cast<int>(s) == active_step_);
        const bool beat_start = (s % 4 == 0);
        const RectF rr{bounds_.x + static_cast<float>(s) * cw + 1.0f, bounds_.y, std::max(4.0f, cw - 2.0f), kRulerH - 2.0f};
        if (play_col) {
            dl.drawRoundedRect(rr, theme.radius.xs, theme.color.accent.primary.withAlpha(0.28f));
        }
        if (cw >= 16.0f || beat_start || play_col) {
            dl.drawText(rr, std::to_string(s + 1),
                        play_col ? theme.color.accent.primary
                                 : (beat_start ? theme.color.text.primary : theme.color.text.muted),
                        8.5f, FontFamilyKind::DisplayMono, beat_start || play_col ? 700 : 400,
                        TextAlignH::Center, TextAlignV::Middle);
        }
    }

    for (size_t l = 0; l < lanes_; ++l) {
        for (size_t s = 0; s < steps_; ++s) {
            const auto& st = grid_[l * steps_ + s];
            const bool beat_alt = ((s / 4) % 2 == 1);
            const RectF r{bounds_.x + static_cast<float>(s) * cw + 1.5f,
                          bounds_.y + kRulerH + static_cast<float>(l) * ch + 1.5f,
                          std::max(4.0f, cw - 3.0f), std::max(6.0f, ch - 3.0f)};
            const bool play_col = (static_cast<int>(s) == active_step_);
            const Color cell_bg = beat_alt ? theme.color.bg.surface : theme.color.bg.surface_elevated;
            dl.drawRoundedRect(r, theme.radius.xs, cell_bg,
                               play_col ? theme.color.accent.primary : theme.color.border.subtle,
                               play_col ? 1.3f : 1.0f);

            if (st.velocity > 0.05f) {
                const float fill_w = std::max(3.0f, (r.w - 2.0f) * std::clamp(st.gate, 0.15f, 1.0f));
                const float fill_h = std::max(4.0f, (r.h - 2.0f) * std::clamp(st.velocity, 0.08f, 1.0f));
                const RectF fill_r{r.x + 1.0f, r.bottom() - 1.0f - fill_h, fill_w, fill_h};
                dl.drawRoundedRect(fill_r, 2.0f,
                                   theme.color.accent.primary.withAlpha(0.45f + st.velocity * 0.55f));
            }
        }
    }
}

} // namespace gauderio::ui
