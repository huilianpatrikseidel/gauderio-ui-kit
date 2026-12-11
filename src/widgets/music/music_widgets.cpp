#include "guik/widgets/music/music_widgets.hpp"
#include "guik/core/application.hpp"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

namespace {

float measureMusicTextWidth(ApplicationContext* ctx, std::string_view text, FontFamilyKind fam,
                            float size_px, int weight) {
    if (text.empty()) return 0.0f;
    if (ctx && ctx->renderer()) {
        const auto m = ctx->renderer()->measureText(text, fam, size_px, weight);
        if (m.x > 0.5f) return m.x;
    }
    return static_cast<float>(text.size()) * (size_px * (fam == FontFamilyKind::DisplayMono ? 0.60f : 0.54f));
}

std::string elideMusicTextTail(ApplicationContext* ctx, std::string_view text, float max_w,
                               FontFamilyKind fam, float size_px, int weight = 400) {
    if (text.empty() || max_w <= 6.0f) return {};
    if (measureMusicTextWidth(ctx, text, fam, size_px, weight) <= max_w) {
        return std::string(text);
    }
    const float dots_w = measureMusicTextWidth(ctx, "...", fam, size_px, weight);
    if (max_w <= dots_w + 2.0f) return {};
    const float target_w = max_w - dots_w;
    size_t cut = text.size();
    while (cut > 0) {
        --cut;
        while (cut > 0 && (static_cast<uint8_t>(text[cut]) & 0xC0u) == 0x80u) --cut;
        if (measureMusicTextWidth(ctx, text.substr(0, cut), fam, size_px, weight) <= target_w) break;
    }
    return std::string(text.substr(0, cut)) + "...";
}

std::string midiNoteToName(uint8_t note) {
    static constexpr const char* kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int oct = static_cast<int>(note / 12) - 1;
    return std::string(kNames[note % 12]) + std::to_string(oct);
}

} // namespace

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
    } else if (ev.kind == PointerEventKind::Up && dragging_note_ >= 0) {
        setNoteActive(static_cast<uint8_t>(dragging_note_), 0.0f, true);
        dragging_note_ = -1;
        ev.consume();
    }
}

void VirtualKeyboard::onKeyEvent(KeyEvent& ev) {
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

// ============================================================================
// 78. ChannelFader (Flat Architectural Rail + Active Level Fill + 28x16 Flat Cap!)
// ============================================================================
ChannelFader::ChannelFader(ApplicationContext* ctx) : RangeControl(ctx) {
    setRange(-72.0, 12.0);
    setDefaultValue(0.0);
    setValue(0.0, false);
    style().width = 64.0f;
    style().height = 172.0f;
}

void ChannelFader::onPointerEvent(PointerEvent& ev) {
    RangeControl::onPointerEvent(ev);
    if (!enabled_ || read_only_) return;
    auto setFromY = [&](float y) {
        const float norm = 1.0f - std::clamp((y - bounds_.y - 10.0f) / std::max(1.0f, bounds_.h - 20.0f), 0.0f, 1.0f);
        double db = min_value_ + norm * (max_value_ - min_value_);
        // Subtle magnetic detent at 0.0 dB unity gain!
        if (std::abs(db) < 1.2) db = 0.0;
        setValue(db, true);
    };
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (ev.click_count >= 2) { resetToDefault(true); ev.consume(); return; }
        dragging_ = true;
        setFromY(ev.pos.y);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Move && dragging_) {
        setFromY(ev.pos.y);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Up && dragging_) {
        dragging_ = false;
        onValueCommitted.emit(value_);
        ev.consume();
    }
}

void ChannelFader::onRender(DrawList& dl, const ThemeTokens& theme) {
    const Color acc = accent_override_.value_or(theme.color.accent.primary);
    const float rail_x = bounds_.x + bounds_.w * 0.64f;
    const float top_y = bounds_.y + 8.0f;
    const float readout_h = 18.0f;
    const float rail_h = std::max(24.0f, bounds_.h - 16.0f - readout_h);
    const float norm = static_cast<float>(normalized());
    const float thumb_y = top_y + (1.0f - norm) * rail_h;

    // 0 dB unity reference tick framing the rail (kept cleanly left of 28dp cap!)
    const float unity_norm = static_cast<float>((0.0 - min_value_) / (max_value_ - min_value_));
    const float unity_y = top_y + (1.0f - unity_norm) * rail_h;
    dl.drawLine({rail_x - 20.0f, unity_y}, {rail_x - 15.0f, unity_y}, 1.0f, acc);
    dl.drawLine({rail_x + 15.0f, unity_y}, {rail_x + 20.0f, unity_y}, 1.0f, acc);
    const float tick_w = std::max(8.0f, (rail_x - 22.0f) - bounds_.x);
    dl.drawText({bounds_.x, unity_y - 6.0f, tick_w, 12.0f}, "0", acc, 8.5f,
                FontFamilyKind::DisplayMono, 700, TextAlignH::Right);

    // Clean flat rail + active fill from bottom up to thumb
    dl.drawRoundedRect({rail_x - 2.0f, top_y, 4.0f, rail_h}, 2.0f, theme.color.music.fader_track);
    dl.drawRoundedRect({rail_x - 2.0f, thumb_y, 4.0f, std::max(0.0f, top_y + rail_h - thumb_y)}, 2.0f, acc);

    // Sleek flat architectural 28x16dp cap (ZERO 3D metallic gradients!)
    const RectF cap{rail_x - 14.0f, thumb_y - 8.0f, 28.0f, 16.0f};
    const bool active = dragging_ || hovered_ || std::abs(value_) < 0.05;
    dl.drawRoundedRect(cap, theme.radius.sm, theme.color.music.fader_cap,
                       active ? acc : theme.color.border.def, active ? 1.2f : 1.0f);
    dl.drawRoundedRect({cap.x + 5.0f, cap.center().y - 1.0f, cap.w - 10.0f, 2.0f}, 1.0f,
                       active ? acc : theme.color.text.primary);

    // Live fader gain dB readout at bottom of fader column
    char buf[32]{};
    if (value_ <= min_value_ + 0.05 && min_value_ <= -59.0) {
        std::snprintf(buf, sizeof(buf), "-inf dB");
    } else {
        std::snprintf(buf, sizeof(buf), "%.1f dB", value_);
    }
    dl.drawText({bounds_.x, bounds_.bottom() - readout_h + 2.0f, bounds_.w, readout_h - 2.0f},
                buf, active ? theme.color.text.primary : theme.color.text.secondary,
                8.5f, FontFamilyKind::DisplayMono, 600, TextAlignH::Center, TextAlignV::Middle);
}

// ============================================================================
// 79. PanControl
// ============================================================================
PanControl::PanControl(ApplicationContext* ctx) : RangeControl(ctx) {
    setRange(-100.0, 100.0);
    setDefaultValue(0.0);
    setValue(0.0, false);
    style().height = 18.0f;
}

void PanControl::onPointerEvent(PointerEvent& ev) {
    RangeControl::onPointerEvent(ev);
    if (!enabled_ || read_only_) return;
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (ev.click_count >= 2) { resetToDefault(true); ev.consume(); return; }
        dragging_ = true;
        const float u = std::clamp((ev.pos.x - bounds_.x) / std::max(1.0f, bounds_.w), 0.0f, 1.0f);
        setNormalized(u, true);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Move && dragging_) {
        const float u = std::clamp((ev.pos.x - bounds_.x) / std::max(1.0f, bounds_.w), 0.0f, 1.0f);
        setNormalized(u, true);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Up && dragging_) {
        dragging_ = false;
        onValueCommitted.emit(value_);
        ev.consume();
    }
}

void PanControl::onRender(DrawList& dl, const ThemeTokens& theme) {
    const Color acc = accent_override_.value_or(theme.color.accent.primary);
    dl.drawRoundedRect(bounds_, theme.radius.xs,
                       hovered_ ? theme.color.bg.surface_hover : theme.color.bg.input,
                       (hovered_ || dragging_) ? acc : theme.color.border.subtle, 1.0f);
    const float mid_x = bounds_.center().x;
    const float val_x = bounds_.x + static_cast<float>(normalized()) * bounds_.w;
    const float bx = std::min(mid_x, val_x);
    const float bw = std::max(4.0f, std::abs(val_x - mid_x));
    dl.drawRoundedRect({bx, bounds_.y + 2.0f, bw, bounds_.h - 4.0f}, 2.0f, acc);
    dl.drawLine({mid_x, bounds_.y + 1.0f}, {mid_x, bounds_.bottom() - 1.0f}, 1.0f, theme.color.text.muted);
    const int iv = static_cast<int>(std::round(value_));
    const std::string lbl = (iv == 0) ? "C" : (iv < 0 ? (std::to_string(-iv) + "L") : (std::to_string(iv) + "R"));
    dl.drawText({bounds_.x + 4.0f, bounds_.y, 32.0f, bounds_.h}, lbl,
                theme.color.text.secondary, 8.5f, FontFamilyKind::DisplayMono);
}

// ============================================================================
// 80. DrumPadGrid (Sober Flat Hardware Pads)
// ============================================================================
DrumPadGrid::DrumPadGrid(size_t rows, size_t cols, ApplicationContext* ctx)
    : Control(ctx), rows_(rows), cols_(cols) {
    pads_.resize(rows * cols);
    style().height = 136.0f;
}

void DrumPadGrid::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (pads_.empty()) return;
    const float cw = bounds_.w / static_cast<float>(cols_);
    const float ch = bounds_.h / static_cast<float>(rows_);
    const size_t c = std::min(cols_ - 1, static_cast<size_t>(std::max(0.0f, ev.pos.x - bounds_.x) / cw));
    const size_t r = std::min(rows_ - 1, static_cast<size_t>(std::max(0.0f, ev.pos.y - bounds_.y) / ch));
    const int32_t idx = static_cast<int32_t>(r * cols_ + c);
    if (ev.kind == PointerEventKind::Move) {
        if (hovered_idx_ != idx) { hovered_idx_ = idx; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (idx >= 0 && static_cast<size_t>(idx) < pads_.size()) {
            for (auto& p : pads_) p.selected = false;
            pads_[static_cast<size_t>(idx)].selected = true;
            pads_[static_cast<size_t>(idx)].playing = true;
            pads_[static_cast<size_t>(idx)].velocity = 0.88f;
            onSelectionChanged.emit(static_cast<size_t>(idx));
            onPadTrigger.emit(static_cast<size_t>(idx), pads_[static_cast<size_t>(idx)].velocity);
            markVisualDirty();
            ev.consume();
        }
    }
}

void DrumPadGrid::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float gap = 8.0f;
    const float pw = (bounds_.w - gap * (cols_ - 1)) / static_cast<float>(cols_);
    const float ph = (bounds_.h - gap * (rows_ - 1)) / static_cast<float>(rows_);
    for (size_t i = 0; i < pads_.size(); ++i) {
        const auto& p = pads_[i];
        const size_t r = i / cols_, c = i % cols_;
        const RectF pr{bounds_.x + c * (pw + gap), bounds_.y + r * (ph + gap), pw, ph};
        const bool hov = (static_cast<int32_t>(i) == hovered_idx_);
        Color bg = p.empty ? theme.color.bg.surface_subtle
                           : (hov ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated);
        Color bdr = hov ? theme.color.border.strong : theme.color.border.def;
        if (p.playing) { bg = theme.color.bg.surface_selected; bdr = theme.color.accent.primary; }
        else if (p.recording) { bdr = theme.color.status.danger; }
        else if (p.queued) { bdr = theme.color.status.warning; }
        else if (p.selected) { bdr = theme.color.text.primary; }

        dl.drawRoundedRect(pr, theme.radius.sm, bg, bdr, (p.playing || p.selected) ? 1.5f : 1.0f);
        if (p.playing) {
            dl.drawRoundedRect({pr.x, pr.y, pr.w, 3.0f}, 1.0f, theme.color.accent.primary);
            dl.drawRoundedRect({pr.x + 8.0f, pr.bottom() - 9.0f, (pr.w - 16.0f) * p.velocity, 3.5f}, 1.5f,
                               theme.color.accent.primary);
        }
        dl.drawText({pr.x + 8.0f, pr.y + 8.0f, pr.w - 36.0f, 18.0f}, p.name,
                    p.empty ? theme.color.text.muted : theme.color.text.primary, 11.5f, FontFamilyKind::UiSans, 500);
        if (!p.note_label.empty()) {
            dl.drawText({pr.right() - 32.0f, pr.y + 8.0f, 24.0f, 18.0f}, p.note_label,
                        p.playing ? theme.color.accent.primary : theme.color.text.muted,
                        9.5f, FontFamilyKind::DisplayMono, 600, TextAlignH::Right);
        }
    }
}

// ============================================================================
// 81. XYPad
// ============================================================================
XYPad::XYPad(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 200.0f;
    trail_ = {{0.24, 0.25}, {0.36, 0.42}, {0.50, 0.48}, {0.68, 0.67}};
}

void XYPad::setXY(double x_norm, double y_norm, bool emit_signal) {
    xy_ = {std::clamp(x_norm, 0.0, 1.0), std::clamp(y_norm, 0.0, 1.0)};
    trail_.push_back(xy_);
    if (trail_.size() > 16) trail_.erase(trail_.begin());
    markVisualDirty();
    if (emit_signal) onValueChanged.emit(xy_.x, xy_.y);
}

void XYPad::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        dragging_ = true;
        auto d = screenToData(ev.pos);
        setXY(d.x, d.y, true);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Move && dragging_) {
        auto d = screenToData(ev.pos);
        setXY(d.x, d.y, true);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Up) {
        dragging_ = false;
    }
}

void XYPad::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    for (size_t i = 0; i + 1 < trail_.size(); ++i) {
        const float frac = static_cast<float>(i + 1) / static_cast<float>(trail_.size());
        dl.drawLine(dataToScreen(trail_[i]), dataToScreen(trail_[i + 1]), 2.2f,
                    theme.color.accent.primary.withAlpha(frac * 0.9f));
    }
    const Vec2F cur = dataToScreen(xy_);
    dl.drawLine({cur.x, bounds_.y}, {cur.x, bounds_.bottom()}, 1.0f, theme.color.accent.primary.withAlpha(0.38f));
    dl.drawLine({bounds_.x, cur.y}, {bounds_.right(), cur.y}, 1.0f, theme.color.accent.primary.withAlpha(0.38f));
    dl.drawCircle(cur, 12.0f, theme.color.accent.primary.withAlpha(0.18f));
    dl.drawCircle(cur, 5.5f, theme.color.accent.primary, Color::white(), 1.5f);
}

// ============================================================================
// 82. ChannelStateControls (M / S / R with WCAG on_* + Diagonal Hatch MuteImplicit!)
// ============================================================================
ChannelStateControls::ChannelStateControls(ApplicationContext* ctx) : Control(ctx) { style().height = 22.0f; }

void ChannelStateControls::setStates(bool m, bool im, bool s, bool r) {
    muted_ = m; implicit_muted_ = im; soloed_ = s; rec_armed_ = r; markVisualDirty();
}

void ChannelStateControls::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    const float bw = bounds_.w / 3.0f;
    const int idx = static_cast<int>((ev.pos.x - bounds_.x) / std::max(1.0f, bw));
    if (ev.kind == PointerEventKind::Move) {
        const int nxt = (idx >= 0 && idx <= 2) ? idx : -1;
        if (hovered_idx_ != nxt) { hovered_idx_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (idx == 0) { muted_ = !muted_; onMuteChanged.emit(muted_); }
        else if (idx == 1) { soloed_ = !soloed_; onSoloChanged.emit(soloed_); }
        else if (idx == 2) { rec_armed_ = !rec_armed_; onRecArmChanged.emit(rec_armed_); }
        markVisualDirty();
        ev.consume();
    }
}

void ChannelStateControls::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float gap = 4.0f;
    const float bw = (bounds_.w - gap * 2.0f) / 3.0f;
    const RectF rm{bounds_.x, bounds_.y, bw, bounds_.h};
    const RectF rs{bounds_.x + bw + gap, bounds_.y, bw, bounds_.h};
    const RectF rr{bounds_.x + (bw + gap) * 2.0f, bounds_.y, bw, bounds_.h};

    if (implicit_muted_ && !muted_) {
        dl.drawDiagonalHatch(rm, theme.radius.xs, theme.color.bg.surface_subtle,
                             theme.color.music.mute_implicit, theme.color.music.mute_implicit);
        dl.drawRoundedRect({rm.center().x - 8.0f, rm.center().y - 7.0f, 16.0f, 14.0f}, 2.0f,
                           hovered_idx_ == 0 ? theme.color.bg.surface_hover : theme.color.bg.surface_subtle);
        dl.drawText(rm, "M", theme.color.music.mute_implicit, 10.0f, FontFamilyKind::DisplayMono, 700, TextAlignH::Center);
    } else {
        const bool hm = (hovered_idx_ == 0);
        dl.drawRoundedRect(rm, theme.radius.xs,
                           muted_ ? theme.color.music.mute_active
                                  : (hm ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated),
                           muted_ ? Color::transparent()
                                  : (hm ? theme.color.border.strong : theme.color.border.subtle), 1.0f);
        dl.drawText(rm, "M", muted_ ? theme.color.music.on_mute : (hm ? theme.color.text.primary : theme.color.text.muted),
                    10.0f, FontFamilyKind::DisplayMono, 700, TextAlignH::Center);
    }

    const bool hs = (hovered_idx_ == 1);
    dl.drawRoundedRect(rs, theme.radius.xs,
                       soloed_ ? theme.color.music.solo_active
                               : (hs ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated),
                       soloed_ ? Color::transparent()
                               : (hs ? theme.color.border.strong : theme.color.border.subtle), 1.0f);
    dl.drawText(rs, "S", soloed_ ? theme.color.music.on_solo : (hs ? theme.color.text.primary : theme.color.text.muted),
                10.0f, FontFamilyKind::DisplayMono, 700, TextAlignH::Center);

    const bool hr = (hovered_idx_ == 2);
    dl.drawRoundedRect(rr, theme.radius.xs,
                       rec_armed_ ? theme.color.music.rec_arm_active
                                  : (hr ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated),
                       rec_armed_ ? Color::transparent()
                                  : (hr ? theme.color.border.strong : theme.color.border.subtle), 1.0f);
    dl.drawText(rr, "R", rec_armed_ ? theme.color.music.on_rec_arm : (hr ? theme.color.text.primary : theme.color.text.muted),
                10.0f, FontFamilyKind::DisplayMono, 700, TextAlignH::Center);
}

// ============================================================================
// 83. MixerStrip (Theme-Derived Accent + Interactive FX Insert Rack!)
// ============================================================================
MixerStrip::MixerStrip(std::string channel_name, std::optional<Color> strip_color, ApplicationContext* ctx)
    : Container(ctx), name_(std::move(channel_name)), strip_color_(strip_color) {
    style().direction = FlexDirection::Column;
    style().width = 160.0f;
    style().padding = Insets{28.0f, 10.0f, 10.0f, 10.0f};
    style().gap = 6.0f;

    pan_ = emplaceChild<PanControl>(ctx);
    if (strip_color_.has_value()) pan_->setAccentOverride(*strip_color_);
    msr_ = emplaceChild<ChannelStateControls>(ctx);

    auto* row = emplaceChild<Widget>(ctx);
    row->style().direction = FlexDirection::Row;
    row->style().flex_grow = 1.0f;
    row->style().gap = 8.0f;
    fader_ = row->emplaceChild<ChannelFader>(ctx);
    if (strip_color_.has_value()) fader_->setAccentOverride(*strip_color_);
    fader_->style().flex_grow = 1.0f;
    meter_ = row->emplaceChild<LevelMeter>(ctx);
    meter_->style().width = 44.0f;
    meter_->style().height = 172.0f;
}

void MixerStrip::setStripColor(std::optional<Color> col) {
    strip_color_ = col;
    if (pan_) pan_->setAccentOverride(col);
    if (fader_) fader_->setAccentOverride(col);
    markVisualDirty();
}

void MixerStrip::setFxSlots(std::vector<FxSlotInfo> slots) {
    fx_slots_ = std::move(slots);
    constexpr int32_t kMaxVisibleFx = 3;
    const int32_t max_off = std::max<int32_t>(0, static_cast<int32_t>(fx_slots_.size()) - kMaxVisibleFx);
    fx_scroll_offset_ = std::clamp(fx_scroll_offset_, 0, max_off);
    // Cap visible rack height to 3 slots + "+ FX" button so Pan/M/S/R/Fader never collide!
    const size_t shown = std::min<size_t>(fx_slots_.size(), kMaxVisibleFx);
    const float fx_h = fx_slots_.empty() ? 24.0f : (static_cast<float>(shown) * 21.0f + 24.0f);
    style().padding = Insets{28.0f + fx_h, 10.0f, 10.0f, 10.0f};
    markLayoutDirty();
    markVisualDirty();
}

RectF MixerStrip::fxRackRect() const noexcept {
    const size_t shown = std::min<size_t>(fx_slots_.size(), 3);
    const float fx_h = fx_slots_.empty() ? 20.0f : (static_cast<float>(shown) * 21.0f + 20.0f);
    return {bounds_.x + 8.0f, bounds_.y + 26.0f, std::max(20.0f, bounds_.w - 16.0f), fx_h};
}

RectF MixerStrip::fxSlotRect(size_t vis_idx) const noexcept {
    const RectF rr = fxRackRect();
    return {rr.x, rr.y + static_cast<float>(vis_idx) * 21.0f, rr.w, 18.0f};
}

RectF MixerStrip::addFxButtonRect() const noexcept {
    const RectF rr = fxRackRect();
    const size_t shown = std::min<size_t>(fx_slots_.size(), 3);
    return {rr.x, rr.y + static_cast<float>(shown) * 21.0f, rr.w, 18.0f};
}

void MixerStrip::onWheelEvent(WheelEvent& ev) {
    if (fx_slots_.size() > 3 && fxRackRect().contains(ev.pos)) {
        const int32_t max_off = static_cast<int32_t>(fx_slots_.size()) - 3;
        const int32_t delta = (ev.scroll_delta.y > 0.0f) ? -1 : ((ev.scroll_delta.y < 0.0f) ? 1 : 0);
        if (delta != 0) {
            fx_scroll_offset_ = std::clamp(fx_scroll_offset_ + delta, 0, max_off);
            markVisualDirty();
            ev.consume();
            return;
        }
    }
    Container::onWheelEvent(ev);
}

void MixerStrip::onPointerEvent(PointerEvent& ev) {
    Container::onPointerEvent(ev);
    const size_t shown = std::min<size_t>(fx_slots_.size(), 3);
    const size_t off = static_cast<size_t>(std::clamp<int32_t>(
        fx_scroll_offset_, 0, std::max<int32_t>(0, static_cast<int32_t>(fx_slots_.size()) - 3)));
    const RectF add_r = addFxButtonRect();

    if (ev.kind == PointerEventKind::Move) {
        int32_t next_fx = -1;
        for (size_t v = 0; v < shown; ++v) {
            if (fxSlotRect(v).contains(ev.pos)) { next_fx = static_cast<int32_t>(off + v); break; }
        }
        const bool next_add = add_r.contains(ev.pos);
        if (hovered_fx_idx_ != next_fx || add_fx_hovered_ != next_add) {
            hovered_fx_idx_ = next_fx;
            add_fx_hovered_ = next_add;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Leave) {
        if (hovered_fx_idx_ != -1 || add_fx_hovered_) {
            hovered_fx_idx_ = -1;
            add_fx_hovered_ = false;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (ev.pos.y <= bounds_.y + 26.0f) {
            onSelected.emit();
            ev.consume();
            return;
        }
        if (add_r.contains(ev.pos)) {
            onAddFxRequested.emit();
            ev.consume();
            return;
        }
        for (size_t v = 0; v < shown; ++v) {
            const size_t idx = off + v;
            const RectF sr = fxSlotRect(v);
            if (idx < fx_slots_.size() && sr.contains(ev.pos)) {
                if (ev.pos.x <= sr.x + 18.0f) {
                    fx_slots_[idx].bypassed = !fx_slots_[idx].bypassed;
                    onFxSlotBypassToggled.emit(fx_slots_[idx].id, fx_slots_[idx].bypassed);
                    markVisualDirty();
                } else {
                    dragging_fx_idx_ = static_cast<int32_t>(idx);
                }
                ev.consume();
                return;
            }
        }
    } else if (ev.kind == PointerEventKind::Up && dragging_fx_idx_ >= 0) {
        const size_t from_idx = static_cast<size_t>(dragging_fx_idx_);
        dragging_fx_idx_ = -1;
        int32_t target_idx = -1;
        for (size_t v = 0; v < shown; ++v) {
            if (fxSlotRect(v).contains(ev.pos)) { target_idx = static_cast<int32_t>(off + v); break; }
        }
        if (target_idx >= 0 && static_cast<size_t>(target_idx) < fx_slots_.size() &&
            static_cast<size_t>(target_idx) != from_idx) {
            const size_t to_idx = static_cast<size_t>(target_idx);
            auto moved = fx_slots_[from_idx];
            fx_slots_.erase(fx_slots_.begin() + static_cast<ptrdiff_t>(from_idx));
            fx_slots_.insert(fx_slots_.begin() + static_cast<ptrdiff_t>(to_idx), std::move(moved));
            onFxSlotReordered.emit(from_idx, to_idx);
            markVisualDirty();
        } else if (from_idx < fx_slots_.size()) {
            onFxSlotClicked.emit(fx_slots_[from_idx].id);
        }
        ev.consume();
    }
}

void MixerStrip::onRender(DrawList& dl, const ThemeTokens& theme) {
    const Color accent = strip_color_.value_or(theme.color.accent.primary);
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface_subtle,
                       selected_ ? accent : theme.color.border.subtle, selected_ ? 1.5f : 1.0f);
    dl.drawRoundedRect({bounds_.x, bounds_.y, bounds_.w, 3.0f}, 1.0f, accent);
    const std::string title_el = elideMusicTextTail(ctx_, name_, std::max(10.0f, bounds_.w - 20.0f),
                                                    FontFamilyKind::UiSans, 11.0f, 600);
    dl.drawText({bounds_.x + 10.0f, bounds_.y + 6.0f, bounds_.w - 20.0f, 18.0f}, title_el,
                theme.color.text.primary, 11.0f, FontFamilyKind::UiSans, 600);

    // FX insert rack slots (3 visible slots max + scroll indicator when >3)
    const size_t shown = std::min<size_t>(fx_slots_.size(), 3);
    const size_t off = static_cast<size_t>(std::clamp<int32_t>(
        fx_scroll_offset_, 0, std::max<int32_t>(0, static_cast<int32_t>(fx_slots_.size()) - 3)));
    if (style_.padding.top >= 46.0f) {
        for (size_t v = 0; v < shown; ++v) {
            const size_t idx = off + v;
            if (idx >= fx_slots_.size()) break;
            const auto& fx = fx_slots_[idx];
            const RectF sr = fxSlotRect(v);
            const bool hov = (static_cast<int32_t>(idx) == hovered_fx_idx_);
            const Color bg = fx.bypassed ? theme.color.bg.canvas
                                         : (hov ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated);
            dl.drawRoundedRect(sr, theme.radius.xs, bg,
                               hov ? theme.color.border.strong : theme.color.border.subtle, 1.0f);
            dl.drawCircle({sr.x + 9.0f, sr.center().y}, 3.2f,
                          fx.bypassed ? theme.color.text.disabled : accent);
            const std::string fx_lbl = elideMusicTextTail(ctx_, fx.name, std::max(10.0f, sr.w - 24.0f),
                                                          FontFamilyKind::UiSans, 9.5f, 500);
            dl.drawText({sr.x + 18.0f, sr.y, sr.w - 22.0f, sr.h}, fx_lbl,
                        fx.bypassed ? theme.color.text.muted : theme.color.text.primary,
                        9.5f, FontFamilyKind::UiSans, 500, TextAlignH::Left, TextAlignV::Middle);
        }
        const RectF add_r = addFxButtonRect();
        dl.drawRoundedRect(add_r, theme.radius.xs,
                           add_fx_hovered_ ? theme.color.bg.surface_hover : Color::transparent(),
                           theme.color.border.subtle, 1.0f);
        const std::string add_lbl = (fx_slots_.size() > 3)
            ? ("+ FX (" + std::to_string(off + 1) + "-" + std::to_string(off + shown) + "/" + std::to_string(fx_slots_.size()) + ")")
            : std::string("+ FX");
        dl.drawText(add_r, add_lbl, add_fx_hovered_ ? accent : theme.color.text.muted,
                    9.0f, FontFamilyKind::DisplayMono, 600, TextAlignH::Center, TextAlignV::Middle);
    }
}

// ============================================================================
// 84. KeyZoneEditor (Interactive MIDI Note x Velocity Matrix + Drag/Resize + FileDrop!)
// ============================================================================
KeyZoneEditor::KeyZoneEditor(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 180.0f;
    grid_divisions_ = 8;
}

void KeyZoneEditor::setNoteViewRange(uint8_t lo, uint8_t hi) {
    lo_view_note_ = std::min<uint8_t>(lo, 115);
    hi_view_note_ = std::clamp<uint8_t>(hi, static_cast<uint8_t>(lo_view_note_ + 12), 127);
    markVisualDirty();
}

std::string KeyZoneEditor::tooltipForPoint(Vec2F pos) const {
    if (!bounds_.contains(pos)) return tooltipText();
    for (int32_t i = static_cast<int32_t>(zones_.size()) - 1; i >= 0; --i) {
        const auto& z = zones_[static_cast<size_t>(i)];
        if (zoneRect(z).contains(pos)) {
            if (tooltip_formatter_) return tooltip_formatter_(z);
            std::ostringstream oss;
            oss << z.sample_name
                << "\nRoot: " << midiNoteToName(z.root_note) << " (" << static_cast<int>(z.root_note) << ")"
                << " | Keys: " << midiNoteToName(z.lo_note) << "-" << midiNoteToName(z.hi_note)
                << " | Vel: " << static_cast<int>(z.lo_vel) << "-" << static_cast<int>(z.hi_vel);
            if (z.rr_group > 1) oss << " | RR: " << static_cast<int>(z.rr_group);
            return oss.str();
        }
    }
    return tooltipText();
}

RectF KeyZoneEditor::zoneRect(const SampleZone& z) const noexcept {
    const float span = static_cast<float>(std::max(1, hi_view_note_ - lo_view_note_ + 1));
    const float x0 = bounds_.x + ((z.lo_note - lo_view_note_) / span) * bounds_.w;
    const float x1 = bounds_.x + ((z.hi_note - lo_view_note_ + 1) / span) * bounds_.w;
    const float y0 = bounds_.bottom() - (z.hi_vel / 127.0f) * bounds_.h;
    const float y1 = bounds_.bottom() - (z.lo_vel / 127.0f) * bounds_.h;
    return {x0, y0, std::max(6.0f, x1 - x0), std::max(8.0f, y1 - y0)};
}

uint8_t KeyZoneEditor::screenXToNote(float x) const noexcept {
    const float span = static_cast<float>(std::max(1, hi_view_note_ - lo_view_note_ + 1));
    const float u = std::clamp((x - bounds_.x) / std::max(1.0f, bounds_.w), 0.0f, 0.9999f);
    return static_cast<uint8_t>(std::clamp(static_cast<int>(lo_view_note_) + static_cast<int>(std::floor(u * span)), 0, 127));
}

uint8_t KeyZoneEditor::screenYToVel(float y) const noexcept {
    const float u = std::clamp((bounds_.bottom() - y) / std::max(1.0f, bounds_.h), 0.0f, 1.0f);
    return static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(u * 127.0f)), 1, 127));
}

void KeyZoneEditor::onWheelEvent(WheelEvent& ev) {
    if (!bounds_.contains(ev.pos)) return;
    if (hasMod(ev.mods, KeyMod::Ctrl)) {
        const int cur_span = hi_view_note_ - lo_view_note_;
        const int next_span = std::clamp(cur_span + (ev.scroll_delta.y > 0.0f ? -12 : 12), 12, 127);
        const int center = (lo_view_note_ + hi_view_note_) / 2;
        const int lo = std::clamp(center - next_span / 2, 0, 127 - next_span);
        const int hi = std::clamp(lo + next_span, lo + 12, 127);
        setNoteViewRange(static_cast<uint8_t>(lo), static_cast<uint8_t>(hi));
        onViewRangeChanged.emit(lo_view_note_, hi_view_note_);
        ev.consume();
    } else {
        const float delta = (std::abs(ev.scroll_delta.x) > 0.05f) ? ev.scroll_delta.x : -ev.scroll_delta.y;
        const int shift = (delta > 0.0f) ? 6 : -6;
        const int span = hi_view_note_ - lo_view_note_;
        const int lo = std::clamp(static_cast<int>(lo_view_note_) + shift, 0, std::max(0, 127 - span));
        const int hi = std::clamp(lo + span, lo + 12, 127);
        if (lo != lo_view_note_ || hi != hi_view_note_) {
            setNoteViewRange(static_cast<uint8_t>(lo), static_cast<uint8_t>(hi));
            onViewRangeChanged.emit(lo_view_note_, hi_view_note_);
        }
        ev.consume();
    }
}

void KeyZoneEditor::onFileDrop(FileDropEvent& ev) {
    if (ev.paths.empty()) return;
    onFilesDroppedAt.emit(ev.paths, screenXToNote(ev.pos.x), screenYToVel(ev.pos.y));
    ev.consume();
}

void KeyZoneEditor::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    auto findZone = [&](Vec2F pos) -> int32_t {
        for (int32_t i = static_cast<int32_t>(zones_.size()) - 1; i >= 0; --i) {
            if (zoneRect(zones_[static_cast<size_t>(i)]).contains(pos)) return i;
        }
        return -1;
    };

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Right) {
        const int32_t idx = findZone(ev.pos);
        const uint64_t zid = (idx >= 0) ? zones_[static_cast<size_t>(idx)].id : 0;
        onContextMenuRequested.emit(zid, ev.pos);
        ev.consume();
        return;
    }

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        dragging_zone_idx_ = -1;
        drag_mode_ = ZoneDragMode::None;
        const int32_t idx = findZone(ev.pos);
        if (idx >= 0) {
            for (auto& o : zones_) o.selected = false;
            auto& z = zones_[static_cast<size_t>(idx)];
            z.selected = true;
            const RectF zr = zoneRect(z);
            dragging_zone_idx_ = idx;
            drag_orig_zone_ = z;
            drag_start_note_ = screenXToNote(ev.pos.x);
            drag_start_vel_ = screenYToVel(ev.pos.y);

            constexpr float kEdge = 6.0f;
            if (std::abs(ev.pos.x - zr.x) <= kEdge) drag_mode_ = ZoneDragMode::ResizeLeft;
            else if (std::abs(ev.pos.x - zr.right()) <= kEdge) drag_mode_ = ZoneDragMode::ResizeRight;
            else if (std::abs(ev.pos.y - zr.y) <= kEdge) drag_mode_ = ZoneDragMode::ResizeTop;
            else if (std::abs(ev.pos.y - zr.bottom()) <= kEdge) drag_mode_ = ZoneDragMode::ResizeBottom;
            else drag_mode_ = ZoneDragMode::Move;

            onSelectionChanged.emit(z.id);
            markVisualDirty();
            ev.consume();
        }
    } else if (ev.kind == PointerEventKind::Move) {
        if (dragging_zone_idx_ >= 0 && static_cast<size_t>(dragging_zone_idx_) < zones_.size()) {
            auto& z = zones_[static_cast<size_t>(dragging_zone_idx_)];
            const int cur_note = screenXToNote(ev.pos.x);
            const int cur_vel = screenYToVel(ev.pos.y);
            const int dn = cur_note - drag_start_note_;
            const int dv = cur_vel - drag_start_vel_;

            switch (drag_mode_) {
                case ZoneDragMode::Move: {
                    const int n_span = drag_orig_zone_.hi_note - drag_orig_zone_.lo_note;
                    const int new_lo_n = std::clamp(static_cast<int>(drag_orig_zone_.lo_note) + dn, 0, 127 - n_span);
                    const int actual_dn = new_lo_n - static_cast<int>(drag_orig_zone_.lo_note);
                    z.lo_note = static_cast<uint8_t>(new_lo_n);
                    z.hi_note = static_cast<uint8_t>(new_lo_n + n_span);
                    z.root_note = static_cast<uint8_t>(std::clamp(static_cast<int>(drag_orig_zone_.root_note) + actual_dn, 0, 127));

                    const int v_span = drag_orig_zone_.hi_vel - drag_orig_zone_.lo_vel;
                    const int new_lo_v = std::clamp(static_cast<int>(drag_orig_zone_.lo_vel) + dv, 1, 127 - v_span);
                    z.lo_vel = static_cast<uint8_t>(new_lo_v);
                    z.hi_vel = static_cast<uint8_t>(new_lo_v + v_span);
                    break;
                }
                case ZoneDragMode::ResizeLeft:
                    z.lo_note = static_cast<uint8_t>(std::clamp(cur_note, 0, static_cast<int>(z.hi_note)));
                    break;
                case ZoneDragMode::ResizeRight:
                    z.hi_note = static_cast<uint8_t>(std::clamp(cur_note, static_cast<int>(z.lo_note), 127));
                    break;
                case ZoneDragMode::ResizeTop:
                    z.hi_vel = static_cast<uint8_t>(std::clamp(cur_vel, static_cast<int>(z.lo_vel), 127));
                    break;
                case ZoneDragMode::ResizeBottom:
                    z.lo_vel = static_cast<uint8_t>(std::clamp(cur_vel, 1, static_cast<int>(z.hi_vel)));
                    break;
                default:
                    break;
            }
            onZoneChanged.emit(z);
            markVisualDirty();
            ev.consume();
            return;
        }
        const int32_t nxt = findZone(ev.pos);
        if (hovered_zone_idx_ != nxt) { hovered_zone_idx_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_zone_idx_ != -1) { hovered_zone_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Up && dragging_zone_idx_ >= 0) {
        if (static_cast<size_t>(dragging_zone_idx_) < zones_.size()) {
            const auto& z = zones_[static_cast<size_t>(dragging_zone_idx_)];
            if (z.lo_note != drag_orig_zone_.lo_note || z.hi_note != drag_orig_zone_.hi_note ||
                z.root_note != drag_orig_zone_.root_note || z.lo_vel != drag_orig_zone_.lo_vel ||
                z.hi_vel != drag_orig_zone_.hi_vel) {
                onZoneCommitted.emit(drag_orig_zone_, z);
            }
        }
        dragging_zone_idx_ = -1;
        drag_mode_ = ZoneDragMode::None;
        ev.consume();
    }
}

void KeyZoneEditor::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    dl.pushClip(bounds_);
    const float span = static_cast<float>(std::max(1, hi_view_note_ - lo_view_note_ + 1));

    // Subtle octave columns
    for (int n = lo_view_note_; n <= hi_view_note_; ++n) {
        if (n % 12 == 0) {
            const float x = bounds_.x + ((n - lo_view_note_) / span) * bounds_.w;
            dl.drawLine({x, bounds_.y}, {x, bounds_.bottom()}, 1.0f, theme.color.music.grid_bar);
        }
    }

    for (size_t i = 0; i < zones_.size(); ++i) {
        const auto& z = zones_[i];
        const RectF zr = zoneRect(z);
        if (zr.right() < bounds_.x || zr.x > bounds_.right() ||
            zr.bottom() < bounds_.y || zr.y > bounds_.bottom()) {
            continue;
        }
        const Color base = z.is_keyswitch
            ? theme.color.status.danger
            : theme.color.music.curve_band_palette[i % theme.color.music.curve_band_palette.size()];
        const bool hov = (static_cast<int32_t>(i) == hovered_zone_idx_);
        dl.drawRoundedRect(zr, theme.radius.xs, base.withAlpha(z.selected ? 0.42f : (hov ? 0.34f : 0.22f)),
                           z.selected ? theme.color.text.primary : (hov ? Color::white(0.75f) : base),
                           (z.selected || hov) ? 1.5f : 1.0f);

        // Root note marker on bottom edge of zone
        if (z.root_note >= lo_view_note_ && z.root_note <= hi_view_note_) {
            const float rx = bounds_.x + ((z.root_note - lo_view_note_ + 0.5f) / span) * bounds_.w;
            dl.drawCircle({rx, zr.bottom() - 5.0f}, 3.2f, theme.color.accent.primary, theme.color.bg.canvas, 1.0f);
        }

        const float vis_x0 = std::max(bounds_.x + 2.0f, zr.x + 4.0f);
        const float vis_x1 = std::min(bounds_.right() - 2.0f, zr.right() - 4.0f);
        const float vis_w = vis_x1 - vis_x0;
        if (vis_w >= 14.0f && zr.h >= 14.0f) {
            std::string label = z.sample_name;
            if (z.rr_group > 1) label += " [RR" + std::to_string(z.rr_group) + "]";
            const std::string elided = elideMusicTextTail(ctx_, label, vis_w, FontFamilyKind::DisplayMono, 10.0f, 400);
            if (!elided.empty()) {
                const RectF clip_r{vis_x0, std::max(bounds_.y, zr.y + 1.0f), vis_w, std::min(16.0f, zr.h - 2.0f)};
                dl.pushClip(clip_r);
                dl.drawText(clip_r, elided, theme.color.text.primary, 10.0f, FontFamilyKind::DisplayMono);
                dl.popClip();
            }
        }
    }
    dl.popClip();
}

// ============================================================================
// 85. TransportDisplay & 86. TransportControls (Flat Shadowless!)
// ============================================================================
TransportDisplay::TransportDisplay(ApplicationContext* ctx) : Control(ctx) {
    style().height = 54.0f;
    style().min_width = 320.0f;
}

void TransportDisplay::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.music.lcd_bg, theme.color.music.lcd_border, 1.0f);
    TransportState st{};
    int64_t ppq = 0;
    if (source_) {
        st = source_->read();
        ppq = source_->interpolatedPpq();
    }
    const MeterMap def_mm{};
    const auto bbt = (meter_map_ ? meter_map_->ticksToBarBeatTick(ppq) : def_mm.ticksToBarBeatTick(ppq));
    std::ostringstream pos;
    pos << std::setfill('0') << std::setw(3) << bbt.bar << "." << bbt.beat << "." << std::setw(3) << (bbt.tick / 4);
    dl.drawText({bounds_.x + 12.0f, bounds_.y + 4.0f, 140.0f, 14.0f}, "BAR . BEAT . TICK",
                theme.color.music.lcd_dim, 8.5f, FontFamilyKind::UiSans, 600);
    dl.drawText({bounds_.x + 12.0f, bounds_.y + 18.0f, 150.0f, 30.0f}, pos.str(),
                theme.color.music.lcd_fg, 20.0f, FontFamilyKind::DisplayMono, 700);
    dl.drawLine({bounds_.x + 166.0f, bounds_.y + 8.0f}, {bounds_.x + 166.0f, bounds_.bottom() - 8.0f},
                1.0f, theme.color.border.subtle);

    std::ostringstream bpm;
    bpm << std::fixed << std::setprecision(1) << st.bpm;
    dl.drawText({bounds_.x + 178.0f, bounds_.y + 4.0f, 60.0f, 14.0f}, "BPM",
                theme.color.music.lcd_dim, 8.5f, FontFamilyKind::UiSans, 600);
    dl.drawText({bounds_.x + 178.0f, bounds_.y + 18.0f, 68.0f, 28.0f}, bpm.str(),
                theme.color.accent.primary, 15.5f, FontFamilyKind::DisplayMono, 700);

    dl.drawText({bounds_.x + 252.0f, bounds_.y + 4.0f, 50.0f, 14.0f}, "SIG",
                theme.color.music.lcd_dim, 8.5f, FontFamilyKind::UiSans, 600);
    dl.drawText({bounds_.x + 252.0f, bounds_.y + 18.0f, 50.0f, 28.0f},
                std::to_string(st.time_sig_num) + "/" + std::to_string(st.time_sig_den),
                theme.color.text.secondary, 14.0f, FontFamilyKind::DisplayMono, 700);
}

TransportControls::TransportControls(ApplicationContext* ctx) : Control(ctx) {
    style().height = 40.0f;
    style().width = 270.0f;
}

void TransportControls::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    const float rel = ev.pos.x - bounds_.x;
    const int idx = (rel >= 0.0f && std::fmod(rel, 45.0f) <= 40.0f) ? static_cast<int>(rel / 45.0f) : -1;
    if (ev.kind == PointerEventKind::Move) {
        const int nxt = (idx >= 0 && idx < 6) ? idx : -1;
        if (hovered_idx_ != nxt) { hovered_idx_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (idx == 0) onRewind.emit();
        else if (idx == 1) { playing_ = false; onStop.emit(); }
        else if (idx == 2) { playing_ = !playing_; onPlay.emit(); }
        else if (idx == 3) { recording_ = !recording_; onRecordChanged.emit(recording_); }
        else if (idx == 4) { looping_ = !looping_; onLoopChanged.emit(looping_); }
        else if (idx == 5) { metro_ = !metro_; onMetronomeChanged.emit(metro_); }
        markVisualDirty();
        ev.consume();
    }
}

void TransportControls::onRender(DrawList& dl, const ThemeTokens& theme) {
    // STRICT: 100% FLAT SHADOWLESS transport buttons with crisp hover states!
    const char* icons[6] = {"rewind", "stop", "play", "record", "loop", "metro"};
    for (int i = 0; i < 6; ++i) {
        const RectF r{bounds_.x + static_cast<float>(i) * 45.0f, bounds_.y, 40.0f, 40.0f};
        const bool hov = (i == hovered_idx_);
        Color bg = hov ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated;
        Color bdr = hov ? theme.color.border.strong : theme.color.border.def;
        Color fg = hov ? theme.color.text.primary : theme.color.text.secondary;
        if (i == 2 && playing_)   { bg = theme.color.status.success.withAlpha(hov ? 0.24f : 0.16f); bdr = theme.color.music.transport_play; fg = theme.color.music.transport_play; }
        if (i == 3 && recording_) { bg = theme.color.status.danger.withAlpha(hov ? 0.28f : 0.18f);  bdr = theme.color.music.transport_record; fg = theme.color.music.transport_record; }
        if (i == 3 && !recording_){ fg = theme.color.music.transport_record; }
        if (i == 4 && looping_)   { bg = theme.color.bg.surface_selected; bdr = theme.color.accent.primary; fg = theme.color.accent.primary; }
        if (i == 5 && metro_)     { bg = theme.color.accent.secondary.withAlpha(hov ? 0.24f : 0.16f); bdr = theme.color.accent.secondary; fg = theme.color.accent.secondary; }

        dl.drawRoundedRect(r, theme.radius.sm, bg, bdr, (i == 2 && playing_) || (i == 4 && looping_) || hov ? 1.3f : 1.0f);
        dl.drawSvgIcon(r.inset(Insets::all(9.0f)), icons[i], fg);
    }
}

// ============================================================================
// 87-88. TimelinePlayhead & TimelineRuler
// ============================================================================
TimelinePlayhead::TimelinePlayhead(ApplicationContext* ctx) : Widget(ctx) {}

void TimelinePlayhead::onRender(DrawList& dl, const ThemeTokens& theme) {
    const int64_t ppq = source_ ? source_->interpolatedPpq() : 0;
    const float u = static_cast<float>(ppq - start_ppq_) / static_cast<float>(std::max<int64_t>(1, end_ppq_ - start_ppq_));
    if (u < 0.0f || u > 1.0f) return;
    const float x = bounds_.x + u * bounds_.w;
    dl.drawLine({x, bounds_.y}, {x, bounds_.bottom()}, 1.5f, theme.color.accent.primary);
}

TimelineRuler::TimelineRuler(ApplicationContext* ctx) : Control(ctx) { style().height = 24.0f; }

void TimelineRuler::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, 0.0f, theme.color.bg.surface_subtle);
    dl.drawLine({bounds_.x, bounds_.bottom() - 1.0f}, {bounds_.right(), bounds_.bottom() - 1.0f},
                1.0f, theme.color.border.subtle);
    const int64_t bar_ticks = kDefaultPpq * 4;
    const int64_t span = std::max<int64_t>(1, end_ppq_ - start_ppq_);
    for (int64_t t = (start_ppq_ / bar_ticks) * bar_ticks; t <= end_ppq_; t += bar_ticks) {
        const float x = bounds_.x + (static_cast<float>(t - start_ppq_) / static_cast<float>(span)) * bounds_.w;
        dl.drawLine({x, bounds_.y + 10.0f}, {x, bounds_.bottom()}, 1.0f, theme.color.border.def);
        dl.drawText({x + 3.0f, bounds_.y + 2.0f, 30.0f, 14.0f}, std::to_string((t / bar_ticks) + 1),
                    theme.color.text.muted, 9.5f, FontFamilyKind::DisplayMono);
    }
}

// ============================================================================
// 89. WaveformDisplay (Interactive Trim/Loop/Crossfade + Playhead + Pan/Zoom!)
// ============================================================================
WaveformDisplay::WaveformDisplay(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 148.0f;
    show_grid_ = true;
}

void WaveformDisplay::setPeakData(std::shared_ptr<const WaveformPeakData> data) {
    peaks_ = std::move(data);
    view_start_ = 0;
    view_end_ = peaks_ ? peaks_->totalSamples() : 0;
    sample_start_ = 0;
    sample_end_ = view_end_;
    markVisualDirty();
}

void WaveformDisplay::setSampleRange(size_t s, size_t e) {
    const size_t total = peaks_ ? peaks_->totalSamples() : std::max(s, e);
    sample_start_ = std::min(s, total);
    sample_end_ = std::clamp(e, sample_start_, total);
    markVisualDirty();
}

void WaveformDisplay::setLoopRegion(size_t s, size_t e, size_t xfade, bool enabled) {
    loop_start_ = s;
    loop_end_ = std::max(s, e);
    loop_xfade_ = xfade;
    loop_enabled_ = enabled && (loop_end_ > loop_start_);
    markVisualDirty();
}

void WaveformDisplay::setViewSamples(size_t s, size_t e) {
    view_start_ = s;
    view_end_ = std::max(s + 1, e);
    markVisualDirty();
}

float WaveformDisplay::sampleToScreenX(size_t s) const noexcept {
    if (view_end_ <= view_start_) return bounds_.x;
    const double u = (static_cast<double>(s) - static_cast<double>(view_start_)) /
                     static_cast<double>(view_end_ - view_start_);
    return bounds_.x + static_cast<float>(u) * bounds_.w;
}

size_t WaveformDisplay::screenXToSample(float x) const noexcept {
    if (view_end_ <= view_start_) return 0;
    const double u = std::clamp(static_cast<double>(x - bounds_.x) / std::max(1.0, static_cast<double>(bounds_.w)), 0.0, 1.0);
    const size_t total = peaks_ ? peaks_->totalSamples() : view_end_;
    return std::min(total, view_start_ + static_cast<size_t>(std::round(u * static_cast<double>(view_end_ - view_start_))));
}

void WaveformDisplay::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    if (!peaks_ || view_end_ <= view_start_) return;

    if (ev.kind == PointerEventKind::Down && (ev.button == PointerButton::Middle ||
        (ev.button == PointerButton::Left && hasMod(ev.mods, KeyMod::Shift)))) {
        drag_mode_ = MarkerDrag::Pan;
        pan_drag_start_x_ = ev.pos.x;
        pan_orig_start_ = view_start_;
        pan_orig_end_ = view_end_;
        ev.consume();
        return;
    }

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        drag_mode_ = MarkerDrag::None;
        constexpr float kTol = 7.0f;
        if (loop_enabled_ && loop_end_ > loop_start_) {
            if (std::abs(ev.pos.x - sampleToScreenX(loop_start_)) <= kTol) { drag_mode_ = MarkerDrag::LoopStart; ev.consume(); return; }
            if (std::abs(ev.pos.x - sampleToScreenX(loop_end_)) <= kTol)   { drag_mode_ = MarkerDrag::LoopEnd; ev.consume(); return; }
        }
        if (sample_end_ > sample_start_) {
            if (std::abs(ev.pos.x - sampleToScreenX(sample_start_)) <= kTol) { drag_mode_ = MarkerDrag::SampleStart; ev.consume(); return; }
            if (std::abs(ev.pos.x - sampleToScreenX(sample_end_)) <= kTol)   { drag_mode_ = MarkerDrag::SampleEnd; ev.consume(); return; }
        }
    } else if (ev.kind == PointerEventKind::Move && drag_mode_ != MarkerDrag::None) {
        const size_t total = peaks_->totalSamples();
        if (drag_mode_ == MarkerDrag::Pan) {
            const size_t span = pan_orig_end_ - pan_orig_start_;
            const double delta_samples = -static_cast<double>(ev.pos.x - pan_drag_start_x_) /
                                         std::max(1.0, static_cast<double>(bounds_.w)) * static_cast<double>(span);
            const int64_t ns = std::clamp<int64_t>(
                static_cast<int64_t>(pan_orig_start_) + static_cast<int64_t>(std::llround(delta_samples)),
                0, static_cast<int64_t>(total > span ? total - span : 0));
            view_start_ = static_cast<size_t>(ns);
            view_end_ = std::min(total, view_start_ + span);
            markVisualDirty();
            ev.consume();
            return;
        }
        const size_t s = screenXToSample(ev.pos.x);
        if (drag_mode_ == MarkerDrag::SampleStart) {
            sample_start_ = std::min(s, sample_end_ > 0 ? sample_end_ - 1 : 0);
            onSampleRangeChanged.emit(sample_start_, sample_end_);
        } else if (drag_mode_ == MarkerDrag::SampleEnd) {
            sample_end_ = std::clamp(s, sample_start_ + 1, total);
            onSampleRangeChanged.emit(sample_start_, sample_end_);
        } else if (drag_mode_ == MarkerDrag::LoopStart) {
            loop_start_ = std::min(s, loop_end_ > 0 ? loop_end_ - 1 : 0);
            onLoopRegionChanged.emit(loop_start_, loop_end_, loop_xfade_);
        } else if (drag_mode_ == MarkerDrag::LoopEnd) {
            loop_end_ = std::clamp(s, loop_start_ + 1, total);
            onLoopRegionChanged.emit(loop_start_, loop_end_, loop_xfade_);
        }
        markVisualDirty();
        ev.consume();
    } else if (ev.kind == PointerEventKind::Up && drag_mode_ != MarkerDrag::None) {
        drag_mode_ = MarkerDrag::None;
        ev.consume();
    }
}

void WaveformDisplay::onWheelEvent(WheelEvent& ev) {
    if (!peaks_ || view_end_ <= view_start_) return;
    const size_t total = peaks_->totalSamples();
    const size_t span = view_end_ - view_start_;
    const double cursor_u = std::clamp(static_cast<double>(ev.pos.x - bounds_.x) / std::max(1.0, static_cast<double>(bounds_.w)), 0.0, 1.0);
    const size_t anchor = view_start_ + static_cast<size_t>(cursor_u * static_cast<double>(span));
    const size_t next_span = std::clamp<size_t>(
        static_cast<size_t>(static_cast<double>(span) * (ev.scroll_delta.y > 0.0f ? 0.78 : 1.28)),
        std::min<size_t>(256, total), std::max<size_t>(1, total));
    const size_t left_part = static_cast<size_t>(cursor_u * static_cast<double>(next_span));
    view_start_ = (anchor > left_part) ? (anchor - left_part) : 0;
    view_end_ = std::min(total, view_start_ + next_span);
    if (view_end_ - view_start_ < next_span && view_end_ >= next_span) {
        view_start_ = view_end_ - next_span;
    }
    markVisualDirty();
    ev.consume();
}

void WaveformDisplay::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    const float mid_y = bounds_.center().y;
    dl.drawLine({bounds_.x, mid_y}, {bounds_.right(), mid_y}, 1.0f, theme.color.border.subtle);

    if (!peaks_ || view_end_ <= view_start_ || bounds_.w < 8.0f) return;

    const double span = static_cast<double>(view_end_ - view_start_);
    // Dim trimmed-out regions outside [sample_start_, sample_end_]
    if (sample_end_ > sample_start_) {
        const float sx0 = std::clamp(sampleToScreenX(sample_start_), bounds_.x, bounds_.right());
        const float sx1 = std::clamp(sampleToScreenX(sample_end_), bounds_.x, bounds_.right());
        if (sx0 > bounds_.x) {
            dl.drawRoundedRect({bounds_.x, bounds_.y, sx0 - bounds_.x, bounds_.h}, 0.0f,
                               theme.color.bg.canvas.withAlpha(0.55f));
        }
        if (sx1 < bounds_.right()) {
            dl.drawRoundedRect({sx1, bounds_.y, bounds_.right() - sx1, bounds_.h}, 0.0f,
                               theme.color.bg.canvas.withAlpha(0.55f));
        }
    }

    // Optional loop & crossfade region highlight
    if (loop_enabled_ && loop_end_ > loop_start_) {
        const float lx0 = sampleToScreenX(loop_start_);
        const float lx1 = sampleToScreenX(loop_end_);
        dl.drawRoundedRect({lx0, bounds_.y, std::max(2.0f, lx1 - lx0), bounds_.h}, 0.0f,
                           theme.color.accent.primary.withAlpha(0.11f));
        if (loop_xfade_ > 0) {
            const float xw = static_cast<float>(static_cast<double>(loop_xfade_) / span) * bounds_.w;
            dl.drawRoundedRect({std::max(bounds_.x, lx0 - xw), bounds_.y, xw, bounds_.h}, 0.0f,
                               theme.color.accent.secondary.withAlpha(0.14f));
        }
        dl.drawLine({lx0, bounds_.y}, {lx0, bounds_.bottom()}, 1.5f, theme.color.accent.primary);
        dl.drawLine({lx1, bounds_.y}, {lx1, bounds_.bottom()}, 1.5f, theme.color.accent.primary);
    }

    const size_t cols = std::clamp<size_t>(static_cast<size_t>(bounds_.w * 0.5f), 32, 320);
    std::vector<WaveformPeakData::PeakBucket> buckets(cols);
    peaks_->queryRange(view_start_, view_end_, buckets);

    const float col_w = bounds_.w / static_cast<float>(cols);
    const float half_h = bounds_.h * 0.44f;
    for (size_t i = 0; i < cols; ++i) {
        const float x = bounds_.x + static_cast<float>(i) * col_w;
        const float y_top = mid_y - buckets[i].max_val * half_h;
        const float y_bot = mid_y - buckets[i].min_val * half_h;
        dl.drawRoundedRect({x, y_top, std::max(1.2f, col_w - 0.5f), std::max(1.5f, y_bot - y_top)}, 0.5f,
                           theme.color.accent.primary.withAlpha(0.55f));
        const float rms_h = buckets[i].rms_val * half_h;
        dl.drawRoundedRect({x, mid_y - rms_h, std::max(1.2f, col_w - 0.5f), std::max(1.5f, rms_h * 2.0f)}, 0.5f,
                           theme.color.accent.primary);
    }

    // Sample start / end handles
    if (sample_end_ > sample_start_) {
        const float sx0 = sampleToScreenX(sample_start_);
        const float sx1 = sampleToScreenX(sample_end_);
        if (sx0 >= bounds_.x && sx0 <= bounds_.right()) {
            dl.drawLine({sx0, bounds_.y}, {sx0, bounds_.bottom()}, 1.4f, theme.color.status.success);
            dl.drawRoundedRect({sx0 - 4.0f, bounds_.y, 8.0f, 10.0f}, 2.0f, theme.color.status.success);
        }
        if (sx1 >= bounds_.x && sx1 <= bounds_.right()) {
            dl.drawLine({sx1, bounds_.y}, {sx1, bounds_.bottom()}, 1.4f, theme.color.status.warning);
            dl.drawRoundedRect({sx1 - 4.0f, bounds_.y, 8.0f, 10.0f}, 2.0f, theme.color.status.warning);
        }
    }

    for (size_t sl : slices_) {
        if (sl >= view_start_ && sl <= view_end_) {
            const float sx = sampleToScreenX(sl);
            dl.drawLine({sx, bounds_.y}, {sx, bounds_.bottom()}, 1.0f, theme.color.accent.secondary);
        }
    }

    if (playhead_sample_.has_value() && *playhead_sample_ >= view_start_ && *playhead_sample_ <= view_end_) {
        const float px = sampleToScreenX(*playhead_sample_);
        dl.drawLine({px, bounds_.y}, {px, bounds_.bottom()}, 1.6f, theme.color.text.primary);
    }
}

// ============================================================================
// 90-92: PianoRoll, StepSequencer, AutomationLane
// ============================================================================
PianoRoll::PianoRoll(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) { style().height = 140.0f; }

void PianoRoll::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    for (const auto& n : notes_) {
        const float x = bounds_.x + (static_cast<float>(n.start_ppq) / (kDefaultPpq * 4.0f)) * bounds_.w;
        const float w = std::max(8.0f, (static_cast<float>(n.length_ppq) / (kDefaultPpq * 4.0f)) * bounds_.w);
        const float y = bounds_.bottom() - ((n.note - 48) / 24.0f) * bounds_.h;
        dl.drawRoundedRect({x, y - 8.0f, w, 10.0f}, 2.0f,
                           n.selected ? theme.color.accent.primary : theme.color.accent.secondary);
    }
}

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

AutomationLane::AutomationLane(std::string param_name, ApplicationContext* ctx)
    : CurveEditor(ctx), param_name_(std::move(param_name)) {
    style().height = 96.0f;
}

void AutomationLane::onRender(DrawList& dl, const ThemeTokens& theme) {
    CurveEditor::onRender(dl, theme);
    dl.drawText({bounds_.x + 8.0f, bounds_.y + 4.0f, 120.0f, 16.0f}, param_name_,
                theme.color.text.muted, 10.0f, FontFamilyKind::DisplayMono);
}

// ============================================================================
// 93. EqualizerGraph (100% UI — consumes app-provided curve_evaluator + optional SpectrumFrame!)
// ============================================================================
EqualizerGraph::EqualizerGraph(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 160.0f;
    bands_ = {{85.0f, 2.5f, 0.8f, 12, true}, {640.0f, -3.2f, 1.4f, 12, true}, {3800.0f, 4.0f, 1.1f, 12, true}};
}

void EqualizerGraph::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    auto freqToX = [&](float f) {
        const float u = std::log10(std::clamp(f, 20.0f, 20000.0f) / 20.0f) / 3.0f;
        return bounds_.x + u * bounds_.w;
    };
    auto dbToY = [&](float db) {
        return bounds_.center().y - (std::clamp(db, -18.0f, 18.0f) / 18.0f) * (bounds_.h * 0.44f);
    };
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        dragging_band_ = -1;
        for (size_t i = 0; i < bands_.size(); ++i) {
            const float dx = ev.pos.x - freqToX(bands_[i].freq_hz);
            const float dy = ev.pos.y - dbToY(bands_[i].gain_db);
            if (dx * dx + dy * dy <= 169.0f) { dragging_band_ = static_cast<int32_t>(i); ev.consume(); return; }
        }
    } else if (ev.kind == PointerEventKind::Move) {
        if (dragging_band_ >= 0) {
            auto& b = bands_[static_cast<size_t>(dragging_band_)];
            const float u = std::clamp((ev.pos.x - bounds_.x) / std::max(1.0f, bounds_.w), 0.0f, 1.0f);
            b.freq_hz = 20.0f * std::pow(1000.0f, u);
            b.gain_db = std::clamp(((bounds_.center().y - ev.pos.y) / (bounds_.h * 0.44f)) * 18.0f, -18.0f, 18.0f);
            onBandChanged.emit(static_cast<size_t>(dragging_band_), b.freq_hz, b.gain_db);
            markVisualDirty();
            ev.consume();
        } else {
            int32_t nxt = -1;
            for (size_t i = 0; i < bands_.size(); ++i) {
                const float dx = ev.pos.x - freqToX(bands_[i].freq_hz);
                const float dy = ev.pos.y - dbToY(bands_[i].gain_db);
                if (dx * dx + dy * dy <= 169.0f) { nxt = static_cast<int32_t>(i); break; }
            }
            if (hovered_band_ != nxt) { hovered_band_ = nxt; markVisualDirty(); }
        }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_band_ != -1) { hovered_band_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Up) {
        dragging_band_ = -1;
        markVisualDirty();
    }
}

void EqualizerGraph::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    dl.drawLine({bounds_.x, bounds_.center().y}, {bounds_.right(), bounds_.center().y},
                1.0f, theme.color.border.def);

    // Optional pre-computed spectrum backdrop from app mailbox
    if (spectrum_) {
        (void)spectrum_->acquireLatest();
        const auto& fr = spectrum_->readBuffer();
        const uint32_t bins = std::min<uint32_t>(fr.bin_count, 96);
        if (bins > 2) {
            const float bw = bounds_.w / static_cast<float>(bins);
            for (uint32_t i = 0; i < bins; ++i) {
                const float norm = std::clamp((fr.magnitudes_db[i] + 90.0f) / 90.0f, 0.0f, 1.0f);
                const float h = norm * bounds_.h * 0.85f;
                dl.drawRoundedRect({bounds_.x + i * bw, bounds_.bottom() - h, std::max(1.0f, bw - 1.0f), h},
                                   0.0f, theme.color.accent.secondary.withAlpha(0.18f));
            }
        }
    }

    auto evalVisualDb = [&](float f) -> float {
        if (evaluator_) return evaluator_(f);
        // Pure visual bell summation from band handles for display preview when no custom evaluator set
        float sum = 0.0f;
        const float lf = std::log2(std::max(20.0f, f));
        for (const auto& b : bands_) {
            if (!b.enabled) continue;
            const float d = (lf - std::log2(std::max(20.0f, b.freq_hz))) * b.q;
            sum += b.gain_db * std::exp(-d * d * 1.4f);
        }
        return sum;
    };

    constexpr int kSteps = 96;
    Vec2F prev{};
    for (int i = 0; i <= kSteps; ++i) {
        const float u = static_cast<float>(i) / kSteps;
        const float freq = 20.0f * std::pow(1000.0f, u);
        const float db = std::clamp(evalVisualDb(freq), -18.0f, 18.0f);
        const Vec2F cur{bounds_.x + u * bounds_.w,
                        bounds_.center().y - (db / 18.0f) * (bounds_.h * 0.44f)};
        if (i > 0) dl.drawLine(prev, cur, 2.2f, theme.color.music.curve_primary);
        prev = cur;
    }

    for (size_t i = 0; i < bands_.size(); ++i) {
        const auto& b = bands_[i];
        const float u = std::log10(std::clamp(b.freq_hz, 20.0f, 20000.0f) / 20.0f) / 3.0f;
        const Vec2F pt{bounds_.x + u * bounds_.w,
                       bounds_.center().y - (std::clamp(b.gain_db, -18.0f, 18.0f) / 18.0f) * (bounds_.h * 0.44f)};
        const Color c = theme.color.music.curve_band_palette[i % theme.color.music.curve_band_palette.size()];
        const bool hi = (static_cast<int32_t>(i) == hovered_band_ || static_cast<int32_t>(i) == dragging_band_);
        if (hi) dl.drawCircle(pt, 12.0f, c.withAlpha(0.24f));
        dl.drawCircle(pt, hi ? 7.2f : 6.0f, c, Color::white(), 1.5f);
    }
}

// ============================================================================
// 94-96: ADSREnvelopeEditor, LfoEditor, RoutingMatrix
// ============================================================================
ADSREnvelopeEditor::ADSREnvelopeEditor(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 136.0f;
}

void ADSREnvelopeEditor::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    const float ax = 0.02f + attack_;
    const float dx = std::min(0.68f, ax + decay_);
    const float rx = std::min(0.98f, 0.70f + release_);
    const Vec2F handles[3] = {
        dataToScreen({ax, 0.94}),
        dataToScreen({dx, sustain_}),
        dataToScreen({rx, 0.04})
    };

    auto hitHandle = [&](Vec2F p) -> int32_t {
        for (int32_t i = 0; i < 3; ++i) {
            const float ddx = p.x - handles[i].x;
            const float ddy = p.y - handles[i].y;
            if (ddx * ddx + ddy * ddy <= 196.0f) return i;
        }
        return -1;
    };

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        dragging_handle_ = hitHandle(ev.pos);
        if (dragging_handle_ < 0) {
            // Clicking anywhere inside plot adjusts sustain quickly (preserves legacy test behavior!)
            const auto d = screenToData(ev.pos);
            sustain_ = static_cast<float>(std::clamp(d.y, 0.0, 1.0));
            onEnvelopeChanged.emit(attack_, decay_, sustain_, release_);
            onEnvelopeCommitted.emit(attack_, decay_, sustain_, release_);
            markVisualDirty();
        }
        ev.consume();
    } else if (ev.kind == PointerEventKind::Move) {
        if (dragging_handle_ >= 0) {
            const auto d = screenToData(ev.pos);
            if (dragging_handle_ == 0) {
                attack_ = static_cast<float>(std::clamp(d.x - 0.02, 0.005, 0.34));
            } else if (dragging_handle_ == 1) {
                decay_ = static_cast<float>(std::clamp(d.x - (0.02 + attack_), 0.005, 0.66 - attack_));
                sustain_ = static_cast<float>(std::clamp(d.y, 0.0, 1.0));
            } else if (dragging_handle_ == 2) {
                release_ = static_cast<float>(std::clamp(d.x - 0.70, 0.005, 0.28));
            }
            onEnvelopeChanged.emit(attack_, decay_, sustain_, release_);
            markVisualDirty();
            ev.consume();
            return;
        }
        const int32_t nxt = hitHandle(ev.pos);
        if (hovered_handle_ != nxt) { hovered_handle_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_handle_ != -1) { hovered_handle_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Up && dragging_handle_ >= 0) {
        dragging_handle_ = -1;
        onEnvelopeCommitted.emit(attack_, decay_, sustain_, release_);
        markVisualDirty();
        ev.consume();
    }
}

void ADSREnvelopeEditor::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    dl.pushClip(bounds_);
    const Vec2F p0 = dataToScreen({0.02, 0.04});
    const Vec2F p1 = dataToScreen({0.02 + attack_, 0.90});
    const Vec2F p2 = dataToScreen({std::min(0.68, 0.02 + attack_ + decay_), sustain_ * 0.90});
    const Vec2F p3 = dataToScreen({0.70, sustain_ * 0.90});
    const Vec2F p4 = dataToScreen({std::min(0.98, 0.70 + release_), 0.04});

    auto drawCurvedSeg = [&](Vec2F a, Vec2F b, float curve) {
        if (std::abs(curve) < 1.0f) {
            dl.drawLine(a, b, 2.2f, theme.color.music.curve_primary);
        } else {
            const float bend = std::clamp(curve / 100.0f, -1.0f, 1.0f) * 0.45f;
            const Vec2F c1{a.x + (b.x - a.x) * (0.35f - bend * 0.25f), a.y + (b.y - a.y) * (0.35f + bend * 0.45f)};
            const Vec2F c2{a.x + (b.x - a.x) * (0.65f - bend * 0.25f), a.y + (b.y - a.y) * (0.65f + bend * 0.45f)};
            dl.drawBezier(a, c1, c2, b, 2.2f, theme.color.music.curve_primary);
        }
    };

    drawCurvedSeg(p0, p1, attack_curve_);
    drawCurvedSeg(p1, p2, decay_curve_);
    dl.drawLine(p2, p3, 2.2f, theme.color.music.curve_primary);
    drawCurvedSeg(p3, p4, release_curve_);

    // Subtle translucent area fill under envelope segments
    const float baseY = dataToScreen({0.0, 0.04}).y;
    const Color fillCol = theme.color.music.curve_primary.withAlpha(0.14f);
    for (int i = 0; i < 16; ++i) {
        const float t = (static_cast<float>(i) + 0.5f) / 16.0f;
        const float x = p0.x + (p4.x - p0.x) * t;
        float topY = baseY;
        if (x <= p1.x) {
            const float u = (p1.x > p0.x) ? (x - p0.x) / (p1.x - p0.x) : 1.0f;
            topY = p0.y + (p1.y - p0.y) * u;
        } else if (x <= p2.x) {
            const float u = (p2.x > p1.x) ? (x - p1.x) / (p2.x - p1.x) : 1.0f;
            topY = p1.y + (p2.y - p1.y) * u;
        } else if (x <= p3.x) {
            topY = p2.y;
        } else {
            const float u = (p4.x > p3.x) ? (x - p3.x) / (p4.x - p3.x) : 1.0f;
            topY = p3.y + (p4.y - p3.y) * u;
        }
        const float segW = std::max(2.0f, (p4.x - p0.x) / 16.0f);
        if (baseY > topY + 1.0f) {
            dl.drawRoundedRect({x - segW * 0.5f, topY, segW, baseY - topY}, 0.0f, fillCol);
        }
    }

    const Vec2F pts[3] = {p1, p2, p4};
    for (int32_t i = 0; i < 3; ++i) {
        const bool hi = (i == hovered_handle_ || i == dragging_handle_);
        if (hi) dl.drawCircle(pts[i], 10.0f, theme.color.accent.primary.withAlpha(0.24f));
        dl.drawCircle(pts[i], hi ? 6.0f : 4.5f, theme.color.accent.primary, Color::white(), 1.3f);
    }
    dl.drawCircle(p3, 3.5f, theme.color.accent.primary, Color::white(), 1.0f);

    if (hovered_ || dragging_handle_ >= 0 || bounds_.w >= 170.0f) {
        char buf[96]{};
        std::snprintf(buf, sizeof(buf), "A:%.2fs D:%.2fs S:%d%% R:%.2fs",
                      attack_, decay_, static_cast<int>(std::round(sustain_ * 100.0f)), release_);
        const RectF badge{bounds_.x + 6.0f, bounds_.y + 3.0f, std::max(40.0f, bounds_.w - 12.0f), 14.0f};
        dl.drawText(badge, buf,
                    (hovered_ || dragging_handle_ >= 0) ? theme.color.text.primary : theme.color.text.muted,
                    8.5f, FontFamilyKind::DisplayMono, 500, TextAlignH::Right, TextAlignV::Middle);
    }
    dl.popClip();
}

LfoEditor::LfoEditor(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) { style().height = 96.0f; }

void LfoEditor::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    constexpr int kN = 48;
    const float midY = dataToScreen({0.0, 0.5}).y;
    const float stepW = bounds_.w / static_cast<float>(kN);
    Vec2F prev{};
    for (int i = 0; i <= kN; ++i) {
        const float u = static_cast<float>(i) / kN;
        const float ph = std::fmod(u * 2.0f + phase_, 1.0f);
        float y = 0.0f;
        switch (shape_) {
            case LfoVisualShape::Sine:     y = std::sin(ph * 6.2831853f); break;
            case LfoVisualShape::Triangle: y = 1.0f - 4.0f * std::abs(ph - 0.5f); break;
            case LfoVisualShape::Saw:      y = 2.0f * ph - 1.0f; break;
            case LfoVisualShape::Square:   y = (ph < 0.5f) ? 1.0f : -1.0f; break;
        }
        const Vec2F cur = dataToScreen({u, 0.5 + y * 0.42});
        const float top = std::min(cur.y, midY);
        const float h = std::abs(cur.y - midY);
        if (h > 0.5f && i < kN) {
            dl.drawRoundedRect({cur.x, top, stepW + 0.5f, h}, 0.0f, theme.color.accent.secondary.withAlpha(0.16f));
        }
        if (i > 0) dl.drawLine(prev, cur, 2.0f, theme.color.accent.secondary);
        prev = cur;
    }
}

RoutingMatrix::RoutingMatrix(size_t s, size_t d, ApplicationContext* ctx)
    : Control(ctx), sources_(s), dests_(d), matrix_(s * d, 0.0f) {
    style().height = 112.0f;
}

void RoutingMatrix::setConnection(size_t s, size_t d, float amount) {
    if (s < sources_ && d < dests_) { matrix_[s * dests_ + d] = std::clamp(amount, -1.0f, 1.0f); markVisualDirty(); }
}

void RoutingMatrix::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        const size_t c = std::min(dests_ - 1, static_cast<size_t>(std::max(0.0f, ev.pos.x - bounds_.x) / (bounds_.w / dests_)));
        const size_t r = std::min(sources_ - 1, static_cast<size_t>(std::max(0.0f, ev.pos.y - bounds_.y) / (bounds_.h / sources_)));
        float& cell = matrix_[r * dests_ + c];
        cell = (std::abs(cell) > 0.1f) ? 0.0f : 1.0f;
        onConnectionChanged.emit(r, c, cell);
        markVisualDirty();
        ev.consume();
    }
}

void RoutingMatrix::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float cw = bounds_.w / static_cast<float>(dests_);
    const float ch = bounds_.h / static_cast<float>(sources_);
    for (size_t r = 0; r < sources_; ++r) {
        for (size_t c = 0; c < dests_; ++c) {
            const float amt = matrix_[r * dests_ + c];
            const RectF cell{bounds_.x + c * cw + 2.0f, bounds_.y + r * ch + 2.0f, cw - 4.0f, ch - 4.0f};
            dl.drawRoundedRect(cell, theme.radius.xs, theme.color.bg.surface_elevated, theme.color.border.subtle, 1.0f);
            if (std::abs(amt) > 0.05f) {
                dl.drawCircle(cell.center(), std::min(cell.w, cell.h) * 0.28f, theme.color.accent.primary);
            }
        }
    }
}

// ============================================================================
// 97. LevelMeter (Display-Only Ballistics over Pre-Computed AtomicMeterData!)
// ============================================================================
LevelMeter::LevelMeter(ApplicationContext* ctx) : Control(ctx) {
    style().width = 44.0f;
    style().height = 172.0f;
}

void LevelMeter::setSources(std::shared_ptr<const AtomicMeterData> left,
                            std::shared_ptr<const AtomicMeterData> right) {
    left_src_ = std::move(left);
    right_src_ = std::move(right);
    markVisualDirty();
}

void LevelMeter::tickDisplay(float dt_sec) {
    // Visual-only display falloff (IEC PPM ~11.8 dB/s; VU ~16 dB/s)
    const float fall_rate = (ballistics_ == MeterDisplayBallistics::IecPpm) ? 11.8f : 18.0f;
    auto updateCh = [&](const std::shared_ptr<const AtomicMeterData>& src,
                        float& disp, float& hold, float& timer) {
        const float target = src ? src->read().peak_db : -96.0f;
        if (src && src->read().clipped) clipped_ = true;
        if (target >= disp) disp = target;
        else disp = std::max(target, disp - fall_rate * dt_sec);
        if (disp >= hold) { hold = disp; timer = 1.5f; }
        else {
            timer -= dt_sec;
            if (timer <= 0.0f) hold = std::max(disp, hold - 12.0f * dt_sec);
        }
    };
    updateCh(left_src_, disp_l_db_, hold_l_db_, hold_timer_l_);
    updateCh(right_src_ ? right_src_ : left_src_, disp_r_db_, hold_r_db_, hold_timer_r_);
    markVisualDirty();
}

void LevelMeter::onRender(DrawList& dl, const ThemeTokens& theme) {
    // Clip indicator at top
    const RectF clip_r{bounds_.x, bounds_.y, bounds_.w, 15.0f};
    dl.drawRoundedRect(clip_r, theme.radius.xs,
                       clipped_ ? theme.color.music.meter_clip : theme.color.bg.surface_elevated,
                       clipped_ ? Color::transparent() : theme.color.border.subtle, 1.0f);
    dl.drawText(clip_r, "CLIP", clipped_ ? Color::white() : theme.color.text.muted,
                8.5f, FontFamilyKind::DisplayMono, 700, TextAlignH::Center, TextAlignV::Middle);

    const float top = bounds_.y + 19.0f;
    const float body_h = std::max(40.0f, bounds_.h - 38.0f);
    constexpr int kSegs = 20;
    const float seg_step = body_h / static_cast<float>(kSegs);
    const float seg_h = std::max(2.0f, seg_step - 2.0f);
    const float col_w = (bounds_.w - 6.0f) * 0.5f;

    auto dbToNorm = [](float db) { return std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f); };
    const float nl = dbToNorm(disp_l_db_);
    const float nr = dbToNorm(disp_r_db_);
    const float hl = dbToNorm(hold_l_db_);
    const float hr = dbToNorm(hold_r_db_);

    for (int i = 0; i < kSegs; ++i) {
        const float norm = static_cast<float>(i + 1) / kSegs;
        const float sy = top + body_h - static_cast<float>(i + 1) * seg_step;
        const Color active_c = (norm > 0.88f) ? theme.color.music.meter_clip
                               : ((norm > 0.70f) ? theme.color.music.meter_warning : theme.color.music.meter_low);
        const bool lit_l = (norm <= nl) || (std::abs(norm - hl) < (0.8f / kSegs) && hl > 0.02f);
        const bool lit_r = (norm <= nr) || (std::abs(norm - hr) < (0.8f / kSegs) && hr > 0.02f);
        dl.drawRoundedRect({bounds_.x + 1.0f, sy, col_w, seg_h}, 1.0f, lit_l ? active_c : theme.color.music.meter_off);
        dl.drawRoundedRect({bounds_.x + 5.0f + col_w, sy, col_w, seg_h}, 1.0f, lit_r ? active_c : theme.color.music.meter_off);
    }

    const float peakDb = std::max(disp_l_db_, disp_r_db_);
    std::string peakStr;
    if (peakDb <= -89.5f) {
        peakStr = "-inf dB";
    } else {
        std::ostringstream rd;
        rd << std::fixed << std::setprecision(1) << peakDb << " dB";
        peakStr = rd.str();
    }
    dl.drawText({bounds_.x, bounds_.bottom() - 16.0f, bounds_.w, 16.0f}, peakStr,
                theme.color.text.secondary, 8.5f, FontFamilyKind::DisplayMono, 400, TextAlignH::Center);
}

// ============================================================================
// 98-100: SpectrumAnalyzer, Spectrogram, OscilloscopePhaseMeter (100% UI — ZERO FFT!)
// ============================================================================
SpectrumAnalyzer::SpectrumAnalyzer(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) { style().height = 128.0f; }

void SpectrumAnalyzer::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    if (!mailbox_) return;
    (void)mailbox_->acquireLatest();
    const auto& fr = mailbox_->readBuffer();
    const uint32_t bins = std::min<uint32_t>(fr.bin_count, 64);
    if (bins == 0) return;
    const float bw = bounds_.w / static_cast<float>(bins);
    for (uint32_t i = 0; i < bins; ++i) {
        const float norm = std::clamp((fr.magnitudes_db[i] + 90.0f) / 90.0f, 0.0f, 1.0f);
        const float h = norm * (bounds_.h - 8.0f);
        dl.drawRoundedRect({bounds_.x + i * bw + 1.0f, bounds_.bottom() - h, std::max(1.5f, bw - 2.0f), h},
                           1.0f, theme.color.accent.primary.withAlpha(0.75f));
    }
}

Spectrogram::Spectrogram(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) { style().height = 120.0f; }

void Spectrogram::pushVisualSlice(std::vector<float> normalized_bins) {
    history_.push_back(std::move(normalized_bins));
    if (history_.size() > max_slices_) history_.erase(history_.begin());
    markVisualDirty();
}

void Spectrogram::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    if (history_.empty()) return;
    const float sw = bounds_.w / static_cast<float>(max_slices_);
    for (size_t s = 0; s < history_.size(); ++s) {
        const auto& col = history_[s];
        const size_t bins = std::min<size_t>(col.size(), 24);
        const float bh = bounds_.h / static_cast<float>(std::max<size_t>(1, bins));
        for (size_t b = 0; b < bins; ++b) {
            const float v = std::clamp(col[b], 0.0f, 1.0f);
            if (v < 0.05f) continue;
            dl.drawRoundedRect({bounds_.x + s * sw, bounds_.bottom() - (b + 1) * bh, sw + 0.5f, bh + 0.5f},
                               0.0f, theme.color.accent.primary.withAlpha(v * 0.85f));
        }
    }
}

OscilloscopePhaseMeter::OscilloscopePhaseMeter(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 120.0f;
}

void OscilloscopePhaseMeter::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    if (!mailbox_) return;
    (void)mailbox_->acquireLatest();
    const auto& fr = mailbox_->readBuffer();
    const uint32_t n = std::min<uint32_t>(fr.sample_count, 128);
    if (n < 2) return;
    Vec2F prev{};
    for (uint32_t i = 0; i < n; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(n - 1);
        const Vec2F cur{bounds_.x + u * bounds_.w,
                        bounds_.center().y - fr.left[i] * (bounds_.h * 0.42f)};
        if (i > 0) dl.drawLine(prev, cur, 1.8f, theme.color.accent.secondary);
        prev = cur;
    }
    // Phase correlation bar [-1 .. +1] at bottom
    const float corr_u = (std::clamp(fr.phase_correlation, -1.0f, 1.0f) + 1.0f) * 0.5f;
    dl.drawRoundedRect({bounds_.x + 8.0f, bounds_.bottom() - 10.0f, bounds_.w - 16.0f, 4.0f}, 2.0f,
                       theme.color.border.subtle);
    dl.drawCircle({bounds_.x + 8.0f + corr_u * (bounds_.w - 16.0f), bounds_.bottom() - 8.0f}, 3.5f,
                  theme.color.status.success);
}

WaveformPlot::WaveformPlot(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 84.0f;
}

void WaveformPlot::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    const Color col = accent_override_.value_or(theme.color.accent.primary);
    const float midY = bounds_.center().y;
    dl.drawLine({bounds_.x + 4.0f, midY}, {bounds_.right() - 4.0f, midY}, 1.0f, theme.color.border.subtle);

    constexpr int kN = 72;
    const float stepW = bounds_.w / static_cast<float>(kN);
    Vec2F prev{};
    for (int i = 0; i <= kN; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(kN);
        float y = 0.0f;
        if (!custom_samples_.empty()) {
            const size_t idx = std::min(custom_samples_.size() - 1,
                                        static_cast<size_t>(u * static_cast<float>(custom_samples_.size() - 1)));
            y = std::clamp(custom_samples_[idx], -1.0f, 1.0f);
        } else {
            const float ph = std::fmod(u * 2.0f, 1.0f);
            switch (wave_) {
                case OscVisualWave::Sine:      y = std::sin(ph * 6.2831853f); break;
                case OscVisualWave::Saw:       y = 1.0f - 2.0f * ph; break;
                case OscVisualWave::Square:    y = (ph < 0.5f) ? 0.92f : -0.92f; break;
                case OscVisualWave::Triangle:  y = 1.0f - 4.0f * std::abs(ph - 0.5f); break;
                case OscVisualWave::Noise: {
                    const uint32_t h = static_cast<uint32_t>(i * 2654435761u) ^ (static_cast<uint32_t>(i) * 2246822519u);
                    y = (static_cast<float>(h & 0xFFFFu) / 32767.5f) - 1.0f;
                    break;
                }
                case OscVisualWave::Pluck:     y = std::sin(u * 28.0f) * std::exp(-u * 3.2f); break;
                case OscVisualWave::Wavetable: y = std::sin(ph * 6.2831853f) * 0.65f + std::sin(ph * 18.8495f) * 0.35f; break;
                case OscVisualWave::Harmonic:  y = 0.55f * std::sin(ph * 6.2831853f) + 0.30f * std::sin(ph * 12.5663f) + 0.15f * std::sin(ph * 18.8495f); break;
                case OscVisualWave::Fm6Op:     y = std::sin(ph * 6.2831853f + 1.4f * std::sin(ph * 12.5663f)); break;
            }
        }
        const Vec2F cur = dataToScreen({u, 0.5 + y * 0.38});
        if (i < kN) {
            const float top = std::min(cur.y, midY);
            const float h = std::abs(cur.y - midY);
            if (h > 0.5f) dl.drawRoundedRect({cur.x, top, stepW + 0.5f, h}, 0.0f, col.withAlpha(0.14f));
        }
        if (i > 0) dl.drawLine(prev, cur, 2.0f, col);
        prev = cur;
    }
}

FilterResponsePlot::FilterResponsePlot(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 84.0f;
}

void FilterResponsePlot::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    const Color col = accent_override_.value_or(theme.color.accent.primary);
    const float cutU = std::log10(std::clamp(cutoff_hz_, 20.0f, 20000.0f) / 20.0f) / 3.0f;
    const float cutX = bounds_.x + cutU * bounds_.w;
    dl.drawLine({cutX, bounds_.y + 4.0f}, {cutX, bounds_.bottom() - 4.0f}, 1.2f, theme.color.border.strong);

    constexpr int kN = 56;
    Vec2F prev{};
    for (int i = 0; i <= kN; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(kN);
        const float hz = 20.0f * std::pow(1000.0f, u);
        float db = 0.0f;
        if (evaluator_) {
            db = evaluator_(hz);
        } else {
            const float ratio = hz / std::max(20.0f, cutoff_hz_);
            db = (ratio > 1.0f) ? (-18.0f * std::log2(ratio)) : 0.0f;
        }
        const float yNorm = std::clamp(0.5f + (db / 24.0f) * 0.42f, 0.06f, 0.94f);
        const Vec2F cur = dataToScreen({u, yNorm});
        if (i > 0) dl.drawLine(prev, cur, 2.0f, col);
        prev = cur;
    }
}

} // namespace gauderio::ui
