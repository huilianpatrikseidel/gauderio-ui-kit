#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "guik/core/command_undo.hpp"
#include "guik/core/i18n.hpp"
#include "guik/core/types.hpp"

namespace gauderio::ui {

/// UTF-8 codepoint decode/encode & Unicode UAX #29 / UAX #9 / UAX #14 text utilities
/// (Zero ICU dependency — keeps static binary well within the 2–5 MB budget!).
namespace unicode {

struct DecodedChar {
    char32_t cp{0};
    size_t byte_len{0};
};

[[nodiscard]] DecodedChar decodeUtf8(std::string_view s, size_t byte_offset) noexcept;
[[nodiscard]] std::string encodeUtf8(char32_t cp);

/// UAX #29 Extended Grapheme Cluster boundaries (CRLF, combining marks, ZWJ emoji, flags).
[[nodiscard]] size_t nextGraphemeBoundary(std::string_view utf8, size_t byte_offset) noexcept;
[[nodiscard]] size_t prevGraphemeBoundary(std::string_view utf8, size_t byte_offset) noexcept;
[[nodiscard]] std::vector<size_t> allGraphemeBoundaries(std::string_view utf8);

/// UAX #9 BiDi directional run analysis & visual L2 reordering.
struct BidiRun {
    size_t byte_start{0};
    size_t byte_end{0};
    uint8_t level{0}; // even = LTR, odd = RTL
    TextDirection direction{TextDirection::LTR};
};
[[nodiscard]] std::vector<BidiRun> resolveBidiRuns(std::string_view utf8,
                                                   TextDirection base_dir = TextDirection::LTR);

/// UAX #14 Line break opportunities (spaces, hyphens, mandatory newlines, CJK ideographs).
struct BreakOpportunity {
    size_t byte_offset{0};
    bool mandatory{false};
};
[[nodiscard]] std::vector<BreakOpportunity> findLineBreakOpportunities(std::string_view utf8);

} // namespace unicode

/// Rich editable UTF-8 text model backing Textbox, ComboBox, and CodeEditor.
/// Features grapheme-cluster navigation, selection, UndoStack coalescing, IME preedit,
/// and 10-second caret blink inactivity timeout (guaranteeing < 0.1% CPU idle!).
class TextDocument {
public:
    explicit TextDocument(bool multiline = false);

    void setText(std::string text, bool record_undo = false);
    [[nodiscard]] const std::string& text() const noexcept { return text_; }
    [[nodiscard]] bool empty() const noexcept { return text_.empty(); }

    void insertUtf8(std::string_view utf8);
    void deleteBackward();
    void deleteForward();
    void deleteSelection();

    void moveCaretLeft(bool extend_selection);
    void moveCaretRight(bool extend_selection);
    void moveCaretHome(bool extend_selection);
    void moveCaretEnd(bool extend_selection);
    void selectAll();

    [[nodiscard]] size_t caretByteOffset() const noexcept { return selection_.end; }
    [[nodiscard]] TextRange selection() const noexcept { return selection_; }
    [[nodiscard]] bool hasSelection() const noexcept { return selection_.start != selection_.end; }
    [[nodiscard]] std::string selectedText() const;
    void setCaret(size_t byte_offset, bool extend_selection = false);

    // IME pre-edit state
    void setImePreedit(std::string preedit, int32_t cursor_start = 0);
    void commitIme(std::string committed_utf8);
    [[nodiscard]] const std::string& imePreedit() const noexcept { return ime_preedit_; }
    [[nodiscard]] bool hasImePreedit() const noexcept { return !ime_preedit_.empty(); }

    // Caret blink power-saving manager (stops blinking after 10s of inactivity -> 0% CPU!)
    void notifyActivity() noexcept;
    /// Advances blink timer. Returns true only when caret visibility flipped (triggers repaint).
    bool tickCaretBlink(float dt_ms) noexcept;
    [[nodiscard]] bool isCaretVisible() const noexcept { return caret_visible_; }
    [[nodiscard]] bool isCaretBlinkingActive() const noexcept { return caret_inactivity_ms_ < kBlinkTimeoutMs; }

    bool undo();
    bool redo();
    [[nodiscard]] UndoStack& undoStack() noexcept { return undo_; }

    void setMaxLength(size_t max_chars) noexcept { max_length_ = max_chars; }
    void setMultiline(bool m) noexcept { multiline_ = m; }

private:
    static constexpr float kBlinkIntervalMs = 530.0f;
    static constexpr float kBlinkTimeoutMs = 10000.0f;

    std::string text_;
    TextRange selection_{0, 0};
    std::string ime_preedit_;
    int32_t ime_cursor_{0};
    bool multiline_{false};
    size_t max_length_{0};
    UndoStack undo_;

    float blink_accum_ms_{0.0f};
    float caret_inactivity_ms_{0.0f};
    bool caret_visible_{true};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
