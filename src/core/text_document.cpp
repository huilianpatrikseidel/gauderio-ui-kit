#include "guik/core/text/text_document.hpp"

#include <algorithm>

namespace gauderio::ui {
namespace unicode {

DecodedChar decodeUtf8(std::string_view s, size_t off) noexcept {
    if (off >= s.size()) return {0, 0};
    const uint8_t c0 = static_cast<uint8_t>(s[off]);
    if (c0 < 0x80u) return {static_cast<char32_t>(c0), 1};
    if ((c0 & 0xE0u) == 0xC0u && off + 1 < s.size()) {
        const char32_t cp = ((c0 & 0x1Fu) << 6) | (static_cast<uint8_t>(s[off + 1]) & 0x3Fu);
        return {cp, 2};
    }
    if ((c0 & 0xF0u) == 0xE0u && off + 2 < s.size()) {
        const char32_t cp = ((c0 & 0x0Fu) << 12) |
                            ((static_cast<uint8_t>(s[off + 1]) & 0x3Fu) << 6) |
                            (static_cast<uint8_t>(s[off + 2]) & 0x3Fu);
        return {cp, 3};
    }
    if ((c0 & 0xF8u) == 0xF0u && off + 3 < s.size()) {
        const char32_t cp = ((c0 & 0x07u) << 18) |
                            ((static_cast<uint8_t>(s[off + 1]) & 0x3Fu) << 12) |
                            ((static_cast<uint8_t>(s[off + 2]) & 0x3Fu) << 6) |
                            (static_cast<uint8_t>(s[off + 3]) & 0x3Fu);
        return {cp, 4};
    }
    return {0xFFFDu, 1};
}

std::string encodeUtf8(char32_t cp) {
    std::string out;
    if (cp < 0x80u) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800u) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
    return out;
}

static bool isCombiningOrExtend(char32_t cp) noexcept {
    return (cp >= 0x0300 && cp <= 0x036F) || // Combining Diacritical Marks
           (cp >= 0x1AB0 && cp <= 0x1AFF) ||
           (cp >= 0x1DC0 && cp <= 0x1DFF) ||
           (cp >= 0x20D0 && cp <= 0x20FF) ||
           (cp >= 0xFE00 && cp <= 0xFE0F) || // Variation Selectors
           (cp >= 0xFE20 && cp <= 0xFE2F) ||
           (cp >= 0x1F3FB && cp <= 0x1F3FF); // Emoji skin-tone modifiers
}

static bool isRegionalIndicator(char32_t cp) noexcept {
    return cp >= 0x1F1E6 && cp <= 0x1F1FF;
}

size_t nextGraphemeBoundary(std::string_view utf8, size_t off) noexcept {
    if (off >= utf8.size()) return utf8.size();
    auto first = decodeUtf8(utf8, off);
    size_t pos = off + first.byte_len;

    // GB3: Do not break between CR and LF
    if (first.cp == '\r' && pos < utf8.size() && utf8[pos] == '\n') {
        return pos + 1;
    }

    // Regional Indicator pair (flags like 🇧🇷)
    if (isRegionalIndicator(first.cp) && pos < utf8.size()) {
        auto nxt = decodeUtf8(utf8, pos);
        if (isRegionalIndicator(nxt.cp)) {
            pos += nxt.byte_len;
        }
    }

    // Consume trailing Extend / Combining / ZWJ chains (GB9 / GB11)
    while (pos < utf8.size()) {
        auto nxt = decodeUtf8(utf8, pos);
        if (isCombiningOrExtend(nxt.cp)) {
            pos += nxt.byte_len;
            continue;
        }
        if (nxt.cp == 0x200Du) { // ZWJ: attach next emoji/codepoint too
            pos += nxt.byte_len;
            if (pos < utf8.size()) {
                auto joined = decodeUtf8(utf8, pos);
                pos += joined.byte_len;
            }
            continue;
        }
        break;
    }
    return pos;
}

size_t prevGraphemeBoundary(std::string_view utf8, size_t off) noexcept {
    if (off == 0) return 0;
    size_t prev = 0;
    size_t cur = 0;
    while (cur < off && cur < utf8.size()) {
        prev = cur;
        cur = nextGraphemeBoundary(utf8, cur);
    }
    return prev;
}

std::vector<size_t> allGraphemeBoundaries(std::string_view utf8) {
    std::vector<size_t> out;
    out.push_back(0);
    size_t pos = 0;
    while (pos < utf8.size()) {
        pos = nextGraphemeBoundary(utf8, pos);
        out.push_back(pos);
    }
    return out;
}

static int bidiClass(char32_t cp) noexcept {
    // 1 = RTL (Hebrew, Arabic, Syriac, Thaana), -1 = LTR, 0 = Neutral/Whitespace/Punctuation
    if ((cp >= 0x0590 && cp <= 0x08FF) || (cp >= 0xFB1D && cp <= 0xFEFC)) return 1;
    if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') || (cp >= 0x00C0 && cp <= 0x024F) ||
        (cp >= 0x0400 && cp <= 0x052F) || (cp >= 0x4E00 && cp <= 0x9FFF)) {
        return -1;
    }
    return 0;
}

std::vector<BidiRun> resolveBidiRuns(std::string_view utf8, TextDirection base_dir) {
    std::vector<BidiRun> runs;
    if (utf8.empty()) return runs;

    const uint8_t base_lvl = (base_dir == TextDirection::RTL) ? 1u : 0u;
    size_t pos = 0;
    uint8_t cur_lvl = base_lvl;
    size_t run_start = 0;

    while (pos < utf8.size()) {
        const auto d = decodeUtf8(utf8, pos);
        const int cls = bidiClass(d.cp);
        uint8_t lvl = cur_lvl;
        if (cls == 1) lvl = (base_lvl % 2 == 1) ? base_lvl : static_cast<uint8_t>(base_lvl + 1);
        else if (cls == -1) lvl = (base_lvl % 2 == 0) ? base_lvl : static_cast<uint8_t>(base_lvl + 1);

        if (pos > run_start && lvl != cur_lvl) {
            runs.push_back(BidiRun{run_start, pos, cur_lvl,
                                   (cur_lvl & 1u) ? TextDirection::RTL : TextDirection::LTR});
            run_start = pos;
        }
        cur_lvl = lvl;
        pos += d.byte_len;
    }
    if (run_start < utf8.size()) {
        runs.push_back(BidiRun{run_start, utf8.size(), cur_lvl,
                               (cur_lvl & 1u) ? TextDirection::RTL : TextDirection::LTR});
    }

    // UAX #9 L2 visual run reordering for RTL base paragraphs
    if (base_dir == TextDirection::RTL && runs.size() > 1) {
        std::reverse(runs.begin(), runs.end());
    }
    return runs;
}

static bool isCjkIdeograph(char32_t cp) noexcept {
    return (cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0x3040 && cp <= 0x30FF) ||
           (cp >= 0xAC00 && cp <= 0xD7AF);
}

std::vector<BreakOpportunity> findLineBreakOpportunities(std::string_view utf8) {
    std::vector<BreakOpportunity> out;
    size_t pos = 0;
    while (pos < utf8.size()) {
        const auto d = decodeUtf8(utf8, pos);
        const size_t next = pos + d.byte_len;
        if (d.cp == '\n') {
            out.push_back({next, true});
        } else if (d.cp == ' ' || d.cp == '\t' || d.cp == '-' || d.cp == '/' || isCjkIdeograph(d.cp)) {
            out.push_back({next, false});
        }
        pos = next;
    }
    if (out.empty() || out.back().byte_offset != utf8.size()) {
        out.push_back({utf8.size(), true});
    }
    return out;
}

} // namespace unicode

TextDocument::TextDocument(bool multiline) : multiline_(multiline) {}

void TextDocument::setText(std::string text, bool record_undo) {
    if (!multiline_) {
        text.erase(std::remove(text.begin(), text.end(), '\n'), text.end());
        text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
    }
    if (record_undo) {
        std::string old_text = text_;
        TextRange old_sel = selection_;
        std::string new_text = text;
        undo_.push(std::make_unique<LambdaCommand>(
            "Set text",
            [this, new_text]() {
                text_ = new_text;
                selection_ = {text_.size(), text_.size()};
            },
            [this, old_text, old_sel]() {
                text_ = old_text;
                selection_ = old_sel;
            }));
    } else {
        text_ = std::move(text);
        selection_ = {text_.size(), text_.size()};
    }
    notifyActivity();
}

void TextDocument::insertUtf8(std::string_view utf8) {
    std::string filtered(utf8);
    if (!multiline_) {
        filtered.erase(std::remove(filtered.begin(), filtered.end(), '\n'), filtered.end());
        filtered.erase(std::remove(filtered.begin(), filtered.end(), '\r'), filtered.end());
    }
    if (filtered.empty()) return;

    const std::string old_text = text_;
    const TextRange old_sel = selection_;
    std::string next = text_;
    const size_t lo = selection_.minPos();
    const size_t hi = selection_.maxPos();
    next.replace(lo, hi - lo, filtered);
    if (max_length_ > 0) {
        size_t graphemes = 0;
        size_t pos = 0;
        while (pos < next.size()) {
            pos = unicode::nextGraphemeBoundary(next, pos);
            ++graphemes;
            if (graphemes > max_length_) return;
        }
    }
    const size_t new_caret = lo + filtered.size();

    undo_.push(std::make_unique<LambdaCommand>(
        "Insert text",
        [this, next, new_caret]() {
            text_ = next;
            selection_ = {new_caret, new_caret};
        },
        [this, old_text, old_sel]() {
            text_ = old_text;
            selection_ = old_sel;
        },
        /*merge_id=*/1001));
    notifyActivity();
}

void TextDocument::deleteSelection() {
    if (selection_.empty()) return;
    const std::string old_text = text_;
    const TextRange old_sel = selection_;
    const size_t lo = selection_.minPos();
    const size_t hi = selection_.maxPos();
    std::string next = text_;
    next.erase(lo, hi - lo);
    undo_.push(std::make_unique<LambdaCommand>(
        "Delete selection",
        [this, next, lo]() {
            text_ = next;
            selection_ = {lo, lo};
        },
        [this, old_text, old_sel]() {
            text_ = old_text;
            selection_ = old_sel;
        }));
    notifyActivity();
}

void TextDocument::deleteBackward() {
    if (!selection_.empty()) {
        deleteSelection();
        return;
    }
    if (selection_.end == 0) return;
    const std::string old_text = text_;
    const TextRange old_sel = selection_;
    const size_t prev = unicode::prevGraphemeBoundary(text_, selection_.end);
    std::string next = text_;
    next.erase(prev, selection_.end - prev);
    undo_.push(std::make_unique<LambdaCommand>(
        "Delete backward",
        [this, next, prev]() {
            text_ = next;
            selection_ = {prev, prev};
        },
        [this, old_text, old_sel]() {
            text_ = old_text;
            selection_ = old_sel;
        }));
    notifyActivity();
}

void TextDocument::deleteForward() {
    if (!selection_.empty()) {
        deleteSelection();
        return;
    }
    if (selection_.end >= text_.size()) return;
    const std::string old_text = text_;
    const TextRange old_sel = selection_;
    const size_t nxt = unicode::nextGraphemeBoundary(text_, selection_.end);
    std::string next = text_;
    next.erase(selection_.end, nxt - selection_.end);
    undo_.push(std::make_unique<LambdaCommand>(
        "Delete forward",
        [this, next, caret = selection_.end]() {
            text_ = next;
            selection_ = {caret, caret};
        },
        [this, old_text, old_sel]() {
            text_ = old_text;
            selection_ = old_sel;
        }));
    notifyActivity();
}

void TextDocument::moveCaretLeft(bool extend) {
    if (!extend && !selection_.empty()) {
        const size_t lo = selection_.minPos();
        selection_ = {lo, lo};
    } else {
        const size_t p = unicode::prevGraphemeBoundary(text_, selection_.end);
        selection_.end = p;
        if (!extend) selection_.start = p;
    }
    notifyActivity();
}

void TextDocument::moveCaretRight(bool extend) {
    if (!extend && !selection_.empty()) {
        const size_t hi = selection_.maxPos();
        selection_ = {hi, hi};
    } else {
        const size_t n = unicode::nextGraphemeBoundary(text_, selection_.end);
        selection_.end = n;
        if (!extend) selection_.start = n;
    }
    notifyActivity();
}

void TextDocument::moveCaretHome(bool extend) {
    selection_.end = 0;
    if (!extend) selection_.start = 0;
    notifyActivity();
}

void TextDocument::moveCaretEnd(bool extend) {
    selection_.end = text_.size();
    if (!extend) selection_.start = text_.size();
    notifyActivity();
}

void TextDocument::selectAll() {
    selection_ = {0, text_.size()};
    notifyActivity();
}

std::string TextDocument::selectedText() const {
    if (selection_.empty()) return {};
    const size_t lo = std::min(selection_.minPos(), text_.size());
    const size_t hi = std::min(selection_.maxPos(), text_.size());
    return text_.substr(lo, hi - lo);
}

void TextDocument::setCaret(size_t byte_offset, bool extend) {
    byte_offset = std::min(byte_offset, text_.size());
    selection_.end = byte_offset;
    if (!extend) selection_.start = byte_offset;
    notifyActivity();
}

void TextDocument::setImePreedit(std::string preedit, int32_t cursor_start) {
    ime_preedit_ = std::move(preedit);
    ime_cursor_ = cursor_start;
    notifyActivity();
}

void TextDocument::commitIme(std::string committed_utf8) {
    ime_preedit_.clear();
    ime_cursor_ = 0;
    if (!committed_utf8.empty()) {
        insertUtf8(committed_utf8);
    }
}

void TextDocument::notifyActivity() noexcept {
    caret_inactivity_ms_ = 0.0f;
    blink_accum_ms_ = 0.0f;
    caret_visible_ = true;
}

bool TextDocument::tickCaretBlink(float dt_ms) noexcept {
    if (caret_inactivity_ms_ >= kBlinkTimeoutMs) {
        if (!caret_visible_) {
            caret_visible_ = true;
            return true;
        }
        return false; // Stopped blinking after 10s -> 0% CPU wakeups!
    }
    caret_inactivity_ms_ += dt_ms;
    if (caret_inactivity_ms_ >= kBlinkTimeoutMs) {
        const bool changed = !caret_visible_;
        caret_visible_ = true;
        return changed;
    }
    blink_accum_ms_ += dt_ms;
    if (blink_accum_ms_ >= kBlinkIntervalMs) {
        blink_accum_ms_ = std::fmod(blink_accum_ms_, kBlinkIntervalMs);
        caret_visible_ = !caret_visible_;
        return true;
    }
    return false;
}

bool TextDocument::undo() {
    const bool ok = undo_.undo();
    if (ok) notifyActivity();
    return ok;
}

bool TextDocument::redo() {
    const bool ok = undo_.redo();
    if (ok) notifyActivity();
    return ok;
}

} // namespace gauderio::ui
