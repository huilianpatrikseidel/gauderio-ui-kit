#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "guik/core/signal.hpp"

namespace gauderio::ui {

class UndoableCommand {
public:
    virtual ~UndoableCommand() = default;
    [[nodiscard]] virtual std::string description() const = 0;
    virtual void execute() = 0;
    virtual void undo() = 0;

    /// Optional merge hook for coalescing rapid slider drags / character typing into one Undo step.
    virtual bool tryMergeWith(const UndoableCommand& /*newer*/) { return false; }
    [[nodiscard]] virtual uint64_t mergeId() const noexcept { return 0; }
};

class LambdaCommand final : public UndoableCommand {
public:
    LambdaCommand(std::string desc, std::function<void()> redo_fn, std::function<void()> undo_fn,
                  uint64_t merge_id = 0)
        : desc_(std::move(desc)), redo_(std::move(redo_fn)), undo_(std::move(undo_fn)),
          merge_id_(merge_id) {}

    [[nodiscard]] std::string description() const override { return desc_; }
    void execute() override { if (redo_) redo_(); }
    void undo() override { if (undo_) undo_(); }
    [[nodiscard]] uint64_t mergeId() const noexcept override { return merge_id_; }

    bool tryMergeWith(const UndoableCommand& newer) override {
        if (merge_id_ == 0 || newer.mergeId() != merge_id_) return false;
        if (auto* other = dynamic_cast<const LambdaCommand*>(&newer)) {
            redo_ = other->redo_;
            desc_ = other->desc_;
            return true;
        }
        return false;
    }

private:
    std::string desc_;
    std::function<void()> redo_;
    std::function<void()> undo_;
    uint64_t merge_id_{0};
};

class UndoStack {
public:
    explicit UndoStack(size_t max_depth = 200, uint32_t coalesce_window_ms = 350)
        : max_depth_(max_depth), coalesce_window_ms_(coalesce_window_ms) {}

    void push(std::unique_ptr<UndoableCommand> cmd, bool execute_now = true) {
        if (!cmd) return;
        if (execute_now) cmd->execute();

        // Discard redo branch
        if (cursor_ < history_.size()) {
            history_.erase(history_.begin() + static_cast<ptrdiff_t>(cursor_), history_.end());
        }

        const auto now = std::chrono::steady_clock::now();
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_push_).count();
        if (cursor_ > 0 && elapsed_ms <= coalesce_window_ms_ &&
            history_[cursor_ - 1]->tryMergeWith(*cmd)) {
            last_push_ = now;
            onStackChanged.emit();
            return;
        }

        history_.push_back(std::move(cmd));
        if (history_.size() > max_depth_) {
            history_.erase(history_.begin());
        }
        cursor_ = history_.size();
        last_push_ = now;
        onStackChanged.emit();
    }

    bool undo() {
        if (!canUndo()) return false;
        --cursor_;
        history_[cursor_]->undo();
        onStackChanged.emit();
        return true;
    }

    bool redo() {
        if (!canRedo()) return false;
        history_[cursor_]->execute();
        ++cursor_;
        onStackChanged.emit();
        return true;
    }

    void clear() {
        history_.clear();
        cursor_ = 0;
        onStackChanged.emit();
    }

    [[nodiscard]] bool canUndo() const noexcept { return cursor_ > 0; }
    [[nodiscard]] bool canRedo() const noexcept { return cursor_ < history_.size(); }
    [[nodiscard]] size_t size() const noexcept { return history_.size(); }
    [[nodiscard]] size_t cursor() const noexcept { return cursor_; }
    [[nodiscard]] std::vector<std::string> descriptions() const {
        std::vector<std::string> out;
        out.reserve(history_.size());
        for (const auto& cmd : history_) {
            out.push_back(cmd ? cmd->description() : std::string{});
        }
        return out;
    }
    bool jumpTo(size_t target_cursor) {
        const size_t clamped = std::min(target_cursor, history_.size());
        if (clamped == cursor_) return false;
        while (cursor_ > clamped) {
            --cursor_;
            history_[cursor_]->undo();
        }
        while (cursor_ < clamped) {
            history_[cursor_]->execute();
            ++cursor_;
        }
        onStackChanged.emit();
        return true;
    }
    [[nodiscard]] std::string undoDescription() const {
        return canUndo() ? history_[cursor_ - 1]->description() : "";
    }
    [[nodiscard]] std::string redoDescription() const {
        return canRedo() ? history_[cursor_]->description() : "";
    }

    Signal<> onStackChanged;

private:
    std::vector<std::unique_ptr<UndoableCommand>> history_;
    size_t cursor_{0};
    size_t max_depth_{200};
    uint32_t coalesce_window_ms_{350};
    std::chrono::steady_clock::time_point last_push_{};
};

/// Keyboard modifiers bitmask (platform-neutral, Cmd on macOS maps to Primary).
enum class KeyMod : uint16_t {
    None    = 0,
    Shift   = 1u << 0,
    Ctrl    = 1u << 1,
    Alt     = 1u << 2,
    Super   = 1u << 3,
#if defined(__APPLE__)
    Primary = Super
#else
    Primary = Ctrl
#endif
};

constexpr KeyMod operator|(KeyMod a, KeyMod b) noexcept {
    return static_cast<KeyMod>(static_cast<uint16_t>(a) | static_cast<uint16_t>(b));
}
constexpr bool hasMod(KeyMod mask, KeyMod flag) noexcept {
    return (static_cast<uint16_t>(mask) & static_cast<uint16_t>(flag)) != 0u;
}

enum class ShortcutScope : uint8_t {
    FocusedWidget = 0,   // Highest priority (e.g. Textbox / CodeEditor intercepts Space & letters!)
    ActiveWorkspace = 1, // Workspace-specific (e.g. VirtualKeyboard QWERTY, Transport Space)
    ActiveWindow = 2,    // Window shortcuts (Ctrl+1..9 workspaces, Ctrl+S, Ctrl+Z)
    Global = 3           // Application-wide (F12 layout debug, Preferences)
};

struct ShortcutChord {
    uint32_t scancode{0}; // Physical SDL_Scancode — works identically across ABNT2/US/AZERTY/QWERTZ!
    KeyMod mods{KeyMod::None};

    constexpr bool operator==(const ShortcutChord& o) const noexcept {
        return scancode == o.scancode && mods == o.mods;
    }
};

struct ShortcutEntry {
    std::string command_id;
    std::string label;
    ShortcutChord chord;
    ShortcutScope scope{ShortcutScope::ActiveWindow};
    std::function<bool()> handler;
    bool skip_when_text_input{false};
};

/// Scope-aware shortcut dispatcher ensuring text editors always suppress single-key transport/piano binds.
class ShortcutManager {
public:
    void bind(ShortcutEntry entry) {
        entries_.push_back(std::move(entry));
    }

    void unbind(std::string_view command_id) {
        entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                      [&](const ShortcutEntry& e) { return e.command_id == command_id; }),
                       entries_.end());
    }

    /// Dispatches a physical key press. If `text_input_focused` is true, bare unmodified keys
    /// in `ActiveWorkspace` scope (and any entry marked `skip_when_text_input`) are skipped so typing
    /// never accidentally triggers Play/Piano or hijacks text-box shortcuts like Ctrl+A!
    bool dispatch(uint32_t scancode, KeyMod mods, bool text_input_focused) {
        const ShortcutChord chord{scancode, mods};
        const bool is_unmodified_or_shift_only =
            !hasMod(mods, KeyMod::Ctrl) && !hasMod(mods, KeyMod::Alt) && !hasMod(mods, KeyMod::Super);

        for (uint8_t sc = 0; sc <= static_cast<uint8_t>(ShortcutScope::Global); ++sc) {
            const auto scope = static_cast<ShortcutScope>(sc);
            if (text_input_focused && is_unmodified_or_shift_only &&
                scope == ShortcutScope::ActiveWorkspace) {
                continue;
            }
            for (auto& e : entries_) {
                if (e.scope == scope && e.chord == chord && e.handler) {
                    if (text_input_focused && e.skip_when_text_input) continue;
                    if (e.handler()) return true;
                }
            }
        }
        return false;
    }

    [[nodiscard]] const std::vector<ShortcutEntry>& entries() const noexcept { return entries_; }

private:
    std::vector<ShortcutEntry> entries_;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
