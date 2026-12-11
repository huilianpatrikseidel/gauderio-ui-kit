#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <vector>

namespace gauderio::ui {

using ParamId = uint32_t;

enum class ParamChangeOrigin : uint8_t {
    FromUI = 0,
    FromAppExternal = 1
};

/// Pre-allocated lock-free normalized parameter store ([0..1]) bridging UI controls (Knob,
/// ChannelFader, Slider, PanControl) and external application logic with feedback-loop prevention.
class ParamSyncStore {
public:
    struct alignas(64) Slot {
        std::atomic<float> value{0.0f};
        std::atomic<uint64_t> ui_revision{0};
        std::atomic<uint64_t> external_revision{0};
        std::atomic<bool> in_gesture{false};
    };

    explicit ParamSyncStore(size_t capacity = 256) : slots_(capacity) {}

    [[nodiscard]] size_t capacity() const noexcept { return slots_.size(); }

    /// Called by UI widgets when user starts dragging a control.
    void beginGesture(ParamId id) noexcept {
        if (id >= slots_.size()) return;
        slots_[id].in_gesture.store(true, std::memory_order_release);
    }

    /// Called by UI widgets when user releases a control.
    void endGesture(ParamId id) noexcept {
        if (id >= slots_.size()) return;
        slots_[id].in_gesture.store(false, std::memory_order_release);
    }

    /// Called by UI widgets on user edit. Never creates a feedback echo.
    void setFromUI(ParamId id, float normalized_value) noexcept {
        if (id >= slots_.size()) return;
        auto& s = slots_[id];
        s.value.store(std::clamp(normalized_value, 0.0f, 1.0f), std::memory_order_relaxed);
        s.ui_revision.fetch_add(1, std::memory_order_release);
    }

    /// Called by external application logic (automation, preset load, MIDI CC).
    /// Ignored while user holds a gesture so external echoes never fight user drag.
    bool setFromExternal(ParamId id, float normalized_value, uint64_t ack_ui_rev = 0) noexcept {
        if (id >= slots_.size()) return false;
        auto& s = slots_[id];
        if (s.in_gesture.load(std::memory_order_acquire)) {
            return false;
        }
        const uint64_t current_ui = s.ui_revision.load(std::memory_order_acquire);
        if (ack_ui_rev != 0 && ack_ui_rev < current_ui) {
            return false; // stale echo of an older UI drag
        }
        s.value.store(std::clamp(normalized_value, 0.0f, 1.0f), std::memory_order_relaxed);
        s.external_revision.fetch_add(1, std::memory_order_release);
        return true;
    }

    [[nodiscard]] float getValue(ParamId id) const noexcept {
        if (id >= slots_.size()) return 0.0f;
        return slots_[id].value.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool isInGesture(ParamId id) const noexcept {
        if (id >= slots_.size()) return false;
        return slots_[id].in_gesture.load(std::memory_order_acquire);
    }

    /// Polled by UI widget to detect external changes without re-emitting onValueChanged!
    [[nodiscard]] bool pollExternalUpdate(ParamId id, uint64_t& last_seen_ext_rev, float& out_value) const noexcept {
        if (id >= slots_.size()) return false;
        const auto& s = slots_[id];
        const uint64_t rev = s.external_revision.load(std::memory_order_acquire);
        if (rev != last_seen_ext_rev) {
            last_seen_ext_rev = rev;
            out_value = s.value.load(std::memory_order_relaxed);
            return true;
        }
        return false;
    }

    [[nodiscard]] uint64_t uiRevision(ParamId id) const noexcept {
        if (id >= slots_.size()) return 0;
        return slots_[id].ui_revision.load(std::memory_order_acquire);
    }

private:
    std::vector<Slot> slots_;
};

struct ParamSyncBinding {
    ParamSyncStore* store{nullptr}; // non-owning optional binding to app-owned ParamSyncStore
    ParamId id{0};
    uint64_t last_seen_external_rev{0};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
