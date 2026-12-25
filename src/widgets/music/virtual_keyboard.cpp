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

// ============================================================================
// 77. VirtualKeyboard (Sober Studio Architectural Matte + Physical Scancodes!)
// ============================================================================
VirtualKeyboard::VirtualKeyboard(uint8_t low_note, uint8_t high_note, ApplicationContext* ctx)
    : Control(ctx), lowest_note_(low_note), highest_note_(high_note) {
    style().height = 148.0f;
}

bool VirtualKeyboard::isBlackKey(uint8_t note) noexcept {
    const uint8_t m = note % 12;
    return m == 1 || m == 3 || m == 6 || m == 8 || m == 10;
}

void VirtualKeyboard::setNoteRange(uint8_t lo, uint8_t hi) {
    lowest_note_ = std::min<uint8_t>(lo, 120);
    highest_note_ = std::clamp<uint8_t>(hi, static_cast<uint8_t>(lowest_note_ + 1), 127);
    markVisualDirty();
}

void VirtualKeyboard::setNoteActive(uint8_t note, float velocity, bool emit_signal) {
    if (note >= 128) return;
    active_vel_[note] = std::clamp(velocity, 0.0f, 1.0f);
    markVisualDirty();
    if (emit_signal) {
        if (velocity > 0.0f) {
            onNoteOn.emit(note, velocity);
            if (sink_) {
                (void)sink_->tryPush(UiCommand{UiCommandType::NoteOn, 0, note, 0, 0, velocity, 0,
                                               TransportSnapshot::nowSteadyNs()});
            }
        } else {
            onNoteOff.emit(note);
            if (sink_) {
                (void)sink_->tryPush(UiCommand{UiCommandType::NoteOff, 0, note, 0, 0, 0.0f, 0,
                                               TransportSnapshot::nowSteadyNs()});
            }
        }
    }
}

void VirtualKeyboard::setScaleHighlights(const std::bitset<128>& scale_notes, const std::bitset<128>& roots) {
    scale_notes_ = scale_notes;
    root_notes_ = roots;
    markVisualDirty();
}

int VirtualKeyboard::hitNoteAt(Vec2F pos) const noexcept {
    if (!bounds_.contains(pos)) return -1;
    int white_count = 0;
    for (uint8_t n = lowest_note_; n <= highest_note_; ++n) {
        if (!isBlackKey(n)) ++white_count;
    }
    if (white_count == 0) return -1;
    const float kw = bounds_.w / static_cast<float>(white_count);
    const float bk_w = kw * 0.58f;
    const float bk_h = bounds_.h * 0.59f;

    // 1. Check black keys first (on top!)
    int widx = 0;
    for (uint8_t n = lowest_note_; n <= highest_note_; ++n) {
        if (!isBlackKey(n)) {
            ++widx;
        } else {
            const float bx = bounds_.x + static_cast<float>(widx) * kw - bk_w * 0.5f;
            if (RectF{bx, bounds_.y, bk_w, bk_h}.contains(pos)) return n;
        }
    }
    // 2. White keys
    widx = 0;
    for (uint8_t n = lowest_note_; n <= highest_note_; ++n) {
        if (!isBlackKey(n)) {
            const float wx = bounds_.x + static_cast<float>(widx) * kw;
            if (RectF{wx, bounds_.y, kw, bounds_.h}.contains(pos)) return n;
            ++widx;
        }
    }
    return -1;
}

void VirtualKeyboard::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (!enabled_) return;
    if (ev.kind == PointerEventKind::Move) {
        const int n = hitNoteAt(ev.pos);
        if (hovered_note_ != n) { hovered_note_ = n; markVisualDirty(); }
        if (dragging_note_ >= 0 && n >= 0 && n != dragging_note_) {
            setNoteActive(static_cast<uint8_t>(dragging_note_), 0.0f, true);
            dragging_note_ = n;
            const float vel = std::clamp((ev.pos.y - bounds_.y) / std::max(1.0f, bounds_.h), 0.15f, 1.0f);
            setNoteActive(static_cast<uint8_t>(n), vel, true);
            ev.consume();
        }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_note_ != -1) { hovered_note_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        const int n = hitNoteAt(ev.pos);
        if (n >= 0) {
            const float vel = std::clamp((ev.pos.y - bounds_.y) / std::max(1.0f, bounds_.h), 0.15f, 1.0f);
            dragging_note_ = n;
            setNoteActive(static_cast<uint8_t>(n), vel, true);
            ev.consume();
        }
    } else if (ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left && dragging_note_ >= 0) {
        setNoteActive(static_cast<uint8_t>(dragging_note_), 0.0f, true);
        dragging_note_ = -1;
        ev.consume();
    }
}

void VirtualKeyboard::onFocusChanged(bool focused, bool focus_visible) {
    Control::onFocusChanged(focused, focus_visible);
    if (!focused) {
        dragging_note_ = -1;
        for (uint8_t n = 0; n < 128; ++n) {
            if (active_vel_[n] > 0.0f) {
                setNoteActive(n, 0.0f, true);
            }
        }
    }
}

void VirtualKeyboard::onKeyEvent(KeyEvent& ev) {
    if (ev.repeat) {
        ev.consume();
        return;
    }
    // Physical SDL_Scancode QWERTY row -> chromatic octave (works on ABNT2/US/AZERTY!)
    static constexpr std::pair<uint32_t, uint8_t> kMap[] = {
        {SDL_SCANCODE_A, 0}, {SDL_SCANCODE_W, 1}, {SDL_SCANCODE_S, 2}, {SDL_SCANCODE_E, 3},
        {SDL_SCANCODE_D, 4}, {SDL_SCANCODE_F, 5}, {SDL_SCANCODE_T, 6}, {SDL_SCANCODE_G, 7},
        {SDL_SCANCODE_Y, 8}, {SDL_SCANCODE_H, 9}, {SDL_SCANCODE_U, 10}, {SDL_SCANCODE_J, 11},
        {SDL_SCANCODE_K, 12},
    };
    for (const auto& [sc, semi] : kMap) {
        if (ev.scancode == sc) {
            const uint8_t note = static_cast<uint8_t>(std::min<int>(127, lowest_note_ + semi));
            setNoteActive(note, ev.pressed ? 0.85f : 0.0f, true);
            ev.consume();
            return;
        }
    }
}

std::optional<Color> VirtualKeyboard::highlightColorForNote(uint8_t note, const ThemeTokens& theme) const noexcept {
    for (const auto& h : key_highlights_) {
        if (note >= h.lo_note && note <= h.hi_note) {
            if (h.color.has_value()) return *h.color;
            return h.is_keyswitch ? theme.color.status.danger : theme.color.accent.primary;
        }
    }
    return std::nullopt;
}

void VirtualKeyboard::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.canvas, theme.color.border.subtle, 1.0f);
    int white_count = 0;
    for (uint8_t n = lowest_note_; n <= highest_note_; ++n) if (!isBlackKey(n)) ++white_count;
    if (white_count == 0) return;

    const float kw = (bounds_.w - 4.0f) / static_cast<float>(white_count);
    const float bk_w = kw * 0.58f;
    const float bk_h = (bounds_.h - 4.0f) * 0.59f;
    const Color white_label_ink = Color::accessibleInkFor(theme.color.music.key_white);

    // 1. Sober Architectural White Keys (flush top rail, clean bottom corners)
    int widx = 0;
    for (uint8_t n = lowest_note_; n <= highest_note_; ++n) {
        if (isBlackKey(n)) continue;
        const bool ext = ext_activity_ && ext_activity_->isNoteActive(n);
        const float vel = std::max(active_vel_[n], ext ? 0.85f : 0.0f);
        const bool down = (vel > 0.01f);
        const bool hov = (!down && static_cast<int>(n) == hovered_note_);
        const RectF kr{bounds_.x + 1.5f + static_cast<float>(widx) * kw, bounds_.y + 1.0f,
                       kw - 1.5f, bounds_.h - 2.5f};
        const auto hl = highlightColorForNote(n, theme);
        Color base_white = hl.has_value() ? Color::lerpOklab(theme.color.music.key_white, *hl, 0.30f)
                                          : theme.color.music.key_white;
        const Color key_col = down ? theme.color.music.key_white_pressed
                                   : (hov ? Color::lerpOklab(base_white, theme.color.accent.primary, 0.14f)
                                          : base_white);
        dl.drawRoundedRect(kr, CornerRadii::bottom(2.5f), key_col);
        if (hl.has_value()) {
            dl.drawRoundedRect({kr.x + 2.0f, kr.bottom() - 4.0f, std::max(2.0f, kr.w - 4.0f), 3.0f}, 1.5f, *hl);
        }
        if (down) {
            const RectF vtrack{kr.x + 5.0f, kr.bottom() - 8.0f, std::max(4.0f, kr.w - 10.0f), 3.5f};
            dl.drawRoundedRect(vtrack, 1.75f, Color::fromRgba8(20, 22, 28, 70));
            dl.drawRoundedRect({vtrack.x, vtrack.y, vtrack.w * vel, vtrack.h}, 1.75f,
                               theme.color.accent.primary);
        } else if (root_notes_.test(n)) {
            dl.drawCircle({kr.center().x, kr.bottom() - 26.0f}, 3.2f, Color::transparent(),
                          theme.color.border.strong, 1.2f);
        } else if (scale_notes_.test(n)) {
            dl.drawCircle({kr.center().x, kr.bottom() - 26.0f}, 2.4f, theme.color.music.key_scale_highlight);
        }
        if (n % 12 == 0) {
            dl.drawText({kr.x, kr.bottom() - 18.0f, kr.w, 14.0f}, "C" + std::to_string((n / 12) - 1),
                        white_label_ink, 9.5f, FontFamilyKind::DisplayMono, 700, TextAlignH::Center);
        }
        ++widx;
    }

    // 2. Sober Matte Black Keys (clean top flush with rail — NO harsh orange top border!)
    widx = 0;
    for (uint8_t n = lowest_note_; n <= highest_note_; ++n) {
        if (!isBlackKey(n)) { ++widx; continue; }
        const bool ext = ext_activity_ && ext_activity_->isNoteActive(n);
        const float vel = std::max(active_vel_[n], ext ? 0.85f : 0.0f);
        const bool down = (vel > 0.01f);
        const bool hov = (!down && static_cast<int>(n) == hovered_note_);
        const RectF kr{bounds_.x + 1.5f + static_cast<float>(widx) * kw - bk_w * 0.5f, bounds_.y + 1.0f,
                       bk_w, bk_h};
        const auto hl = highlightColorForNote(n, theme);
        const Color base_black = hl.has_value() ? Color::lerpOklab(theme.color.music.key_black, *hl, 0.35f)
                                                : theme.color.music.key_black;
        const Color bcol = down ? Color::lerpOklab(theme.color.music.key_black_pressed, theme.color.accent.primary, 0.14f)
                                : (hov ? theme.color.bg.surface_hover : base_black);
        dl.drawRoundedRect(kr, CornerRadii::bottom(2.5f), bcol,
                           hov ? theme.color.border.strong : theme.color.bg.canvas, 1.0f);
        if (down) {
            const RectF vtrack{kr.x + 5.0f, kr.bottom() - 8.5f, std::max(4.0f, kr.w - 10.0f), 3.5f};
            dl.drawRoundedRect(vtrack, 1.75f, Color::fromRgba8(255, 255, 255, 36));
            dl.drawRoundedRect({vtrack.x, vtrack.y, vtrack.w * vel, vtrack.h}, 1.75f,
                               theme.color.accent.primary);
        }
    }
}

} // namespace gauderio::ui
