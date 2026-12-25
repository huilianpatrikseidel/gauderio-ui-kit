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

// 29. CodeEditor (XML / JSON Syntax Coloring + Virtualized Scroll + Search + Clipboard)
CodeEditor::CodeEditor(ApplicationContext* ctx) : InputControl(ctx) { clip_children_ = true; }

void CodeEditor::setSourceCode(std::string code) {
    source_ = std::move(code);
    lines_.clear();
    std::istringstream iss(source_);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines_.push_back(std::move(line));
    }
    scroll_line_ = std::clamp(scroll_line_, 0.0f, static_cast<float>(lines_.empty() ? 0 : lines_.size() - 1));
    recomputeSearchMatches();
    markVisualDirty();
}

void CodeEditor::setSearchQuery(std::string query) {
    search_query_ = std::move(query);
    recomputeSearchMatches();
    markVisualDirty();
}

void CodeEditor::recomputeSearchMatches() {
    search_match_count_ = 0;
    if (search_query_.empty()) return;
    std::string needle = search_query_;
    std::transform(needle.begin(), needle.end(), needle.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const auto& ln : lines_) {
        std::string lower = ln;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        size_t pos = 0;
        while ((pos = lower.find(needle, pos)) != std::string::npos) {
            ++search_match_count_;
            pos += needle.size();
        }
    }
}

void CodeEditor::setScrollLine(float line_offset) noexcept {
    const float max_line = static_cast<float>(lines_.empty() ? 0 : lines_.size() - 1);
    scroll_line_ = std::clamp(line_offset, 0.0f, max_line);
    markVisualDirty();
}

void CodeEditor::onWheelEvent(WheelEvent& ev) {
    if (!bounds_.contains(ev.pos)) return;
    if (hasMod(ev.mods, KeyMod::Shift)) {
        scroll_x_ = std::max(0.0f, scroll_x_ - ev.scroll_delta.y * 36.0f);
    } else {
        setScrollLine(scroll_line_ - ev.scroll_delta.y * 3.0f);
    }
    ev.consume();
}

void CodeEditor::onKeyEvent(KeyEvent& ev) {
    if (!ev.pressed) return;
    if ((hasMod(ev.mods, KeyMod::Primary) || hasMod(ev.mods, KeyMod::Ctrl)) &&
        ev.scancode == SDL_SCANCODE_C) {
        if (!source_.empty()) {
            SDL_SetClipboardText(source_.c_str());
        }
        ev.consume();
        return;
    }
    if (ev.scancode == SDL_SCANCODE_PAGEDOWN) {
        setScrollLine(scroll_line_ + std::max(1.0f, bounds_.h / 18.0f - 2.0f));
        ev.consume();
    } else if (ev.scancode == SDL_SCANCODE_PAGEUP) {
        setScrollLine(scroll_line_ - std::max(1.0f, bounds_.h / 18.0f - 2.0f));
        ev.consume();
    }
}

void CodeEditor::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.input,
                       focused_ ? theme.color.border.focus : theme.color.border.subtle, 1.0f);
    dl.pushClip(bounds_);

    const size_t digits = std::max<size_t>(3, std::to_string(std::max<size_t>(1, lines_.size())).size());
    const float gutter_w = static_cast<float>(digits) * 7.5f + 16.0f;
    const float line_h = 18.0f;
    const float font_sz = theme.typography.size_xs + 0.5f;
    const float char_w = font_sz * 0.60f;

    dl.drawRoundedRect({bounds_.x, bounds_.y, gutter_w, bounds_.h}, 0.0f, theme.color.bg.surface_subtle);
    dl.drawLine({bounds_.x + gutter_w, bounds_.y}, {bounds_.x + gutter_w, bounds_.bottom()},
                1.0f, theme.color.border.subtle);

    const size_t first_line = static_cast<size_t>(std::max(0.0f, std::floor(scroll_line_)));
    const size_t vis_lines = static_cast<size_t>(std::ceil(bounds_.h / line_h)) + 2;
    const size_t last_line = std::min(lines_.size(), first_line + vis_lines);

    std::string lower_query = search_query_;
    std::transform(lower_query.begin(), lower_query.end(), lower_query.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    float y = bounds_.y + 6.0f - (scroll_line_ - static_cast<float>(first_line)) * line_h;
    const float code_x0 = bounds_.x + gutter_w + 8.0f - scroll_x_;

    for (size_t i = first_line; i < last_line; ++i) {
        if (y > bounds_.bottom()) break;

        // Diagnostic highlight if present on this line
        for (const auto& d : diagnostics_) {
            if (d.line == static_cast<int>(i + 1)) {
                const Color dc = d.is_error ? theme.color.status.danger : theme.color.status.warning;
                dl.drawRoundedRect({bounds_.x + gutter_w + 1.0f, y, bounds_.w - gutter_w - 2.0f, line_h},
                                   0.0f, dc.withAlpha(0.14f));
                break;
            }
        }

        // Line number
        dl.drawText({bounds_.x + 2.0f, y, gutter_w - 8.0f, line_h}, std::to_string(i + 1),
                    theme.color.text.muted, font_sz - 0.5f, FontFamilyKind::DisplayMono, 400, TextAlignH::Right);

        const std::string& ln = lines_[i];
        dl.pushClip({bounds_.x + gutter_w + 2.0f, bounds_.y, std::max(0.0f, bounds_.w - gutter_w - 10.0f), bounds_.h});

        // Search highlight spans
        if (!lower_query.empty()) {
            std::string lower_ln = ln;
            std::transform(lower_ln.begin(), lower_ln.end(), lower_ln.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            size_t spos = 0;
            while ((spos = lower_ln.find(lower_query, spos)) != std::string::npos) {
                const float hx = code_x0 + static_cast<float>(spos) * char_w;
                const float hw = static_cast<float>(lower_query.size()) * char_w;
                dl.drawRoundedRect({hx, y + 1.0f, hw, line_h - 2.0f}, 2.0f,
                                   theme.color.accent.primary.withAlpha(0.32f));
                spos += lower_query.size();
            }
        }

        // Lightweight XML lexical coloring using ThemeTokens only (zero hardcoded hex!)
        size_t pos = 0;
        float pen_x = code_x0;
        auto emitTok = [&](std::string_view sv, Color col) {
            if (sv.empty()) return;
            const float w = measureLayoutTextWidth(ctx_, sv, FontFamilyKind::DisplayMono, font_sz, 400);
            if (pen_x + w >= bounds_.x + gutter_w && pen_x <= bounds_.right()) {
                dl.drawText({pen_x, y, w + 4.0f, line_h}, std::string(sv), col,
                            font_sz, FontFamilyKind::DisplayMono);
            }
            pen_x += w;
        };

        while (pos < ln.size()) {
            if (ln.compare(pos, 4, "<!--") == 0) {
                const size_t end = ln.find("-->", pos + 4);
                const size_t len = (end == std::string::npos) ? (ln.size() - pos) : (end + 3 - pos);
                emitTok(std::string_view(ln).substr(pos, len), theme.color.text.muted);
                pos += len;
            } else if (ln[pos] == '<') {
                size_t p = pos + 1;
                if (p < ln.size() && (ln[p] == '/' || ln[p] == '?' || ln[p] == '!')) ++p;
                while (p < ln.size() && !std::isspace(static_cast<unsigned char>(ln[p])) &&
                       ln[p] != '>' && ln[p] != '/') {
                    ++p;
                }
                emitTok(std::string_view(ln).substr(pos, p - pos), theme.color.accent.secondary);
                pos = p;
                // Parse attributes until '>'
                while (pos < ln.size() && ln[pos] != '>') {
                    if (std::isspace(static_cast<unsigned char>(ln[pos]))) {
                        size_t sp_end = pos + 1;
                        while (sp_end < ln.size() && std::isspace(static_cast<unsigned char>(ln[sp_end]))) ++sp_end;
                        emitTok(std::string_view(ln).substr(pos, sp_end - pos), theme.color.text.primary);
                        pos = sp_end;
                    } else if (ln[pos] == '"' || ln[pos] == '\'') {
                        const char q = ln[pos];
                        size_t q_end = ln.find(q, pos + 1);
                        const size_t len = (q_end == std::string::npos) ? (ln.size() - pos) : (q_end + 1 - pos);
                        emitTok(std::string_view(ln).substr(pos, len), theme.color.accent.primary);
                        pos += len;
                    } else if (ln[pos] == '/' || ln[pos] == '?' || ln[pos] == '=') {
                        emitTok(std::string_view(ln).substr(pos, 1), theme.color.text.muted);
                        ++pos;
                    } else {
                        size_t a_end = pos + 1;
                        while (a_end < ln.size() && !std::isspace(static_cast<unsigned char>(ln[a_end])) &&
                               ln[a_end] != '=' && ln[a_end] != '>' && ln[a_end] != '/' &&
                               ln[a_end] != '"' && ln[a_end] != '\'') {
                            ++a_end;
                        }
                        emitTok(std::string_view(ln).substr(pos, a_end - pos), theme.color.status.info);
                        pos = a_end;
                    }
                }
                if (pos < ln.size() && ln[pos] == '>') {
                    emitTok(std::string_view(ln).substr(pos, 1), theme.color.accent.secondary);
                    ++pos;
                }
            } else {
                const size_t next_lt = ln.find('<', pos);
                const size_t len = (next_lt == std::string::npos) ? (ln.size() - pos) : (next_lt - pos);
                emitTok(std::string_view(ln).substr(pos, len), theme.color.text.primary);
                pos += len;
            }
        }
        dl.popClip();
        y += line_h;
    }

    // Scrollbar thumb
    if (lines_.size() > vis_lines && bounds_.h > 24.0f) {
        const float frac = std::clamp(static_cast<float>(vis_lines) / static_cast<float>(lines_.size()), 0.08f, 1.0f);
        const float thumb_h = std::max(20.0f, (bounds_.h - 8.0f) * frac);
        const float max_scroll = std::max(1.0f, static_cast<float>(lines_.size() - 1));
        const float thumb_y = bounds_.y + 4.0f + (scroll_line_ / max_scroll) * (bounds_.h - 8.0f - thumb_h);
        dl.drawRoundedRect({bounds_.right() - 7.0f, thumb_y, 4.0f, thumb_h}, 2.0f, theme.color.border.def);
    }

    dl.popClip();
}

} // namespace gauderio::ui
