#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <type_traits>
#include <utility>

namespace gauderio::ui {

/// Cache-line-aligned, lock-free Single-Producer Single-Consumer circular ring buffer.
/// Capacity must be a power of two >= 2. Holds up to Capacity - 1 items.
template <typename T, size_t Capacity>
class SpscQueue {
    static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0,
                  "SpscQueue Capacity must be a power of two >= 2");
    static_assert(std::is_trivially_copyable_v<T> || std::is_nothrow_move_assignable_v<T>,
                  "SpscQueue requires trivially copyable or nothrow-move-assignable T");

public:
    SpscQueue() = default;

    [[nodiscard]] bool tryPush(const T& item) noexcept {
        const size_t head = head_.load(std::memory_order_relaxed);
        const size_t next = (head + 1) & kMask;
        if (next == tail_.load(std::memory_order_acquire)) {
            return false; // full
        }
        buffer_[head] = item;
        head_.store(next, std::memory_order_release);
        return true;
    }

    [[nodiscard]] bool tryPush(T&& item) noexcept {
        const size_t head = head_.load(std::memory_order_relaxed);
        const size_t next = (head + 1) & kMask;
        if (next == tail_.load(std::memory_order_acquire)) {
            return false;
        }
        buffer_[head] = std::move(item);
        head_.store(next, std::memory_order_release);
        return true;
    }

    [[nodiscard]] bool tryPop(T& out) noexcept {
        const size_t tail = tail_.load(std::memory_order_relaxed);
        if (tail == head_.load(std::memory_order_acquire)) {
            return false; // empty
        }
        out = std::move(buffer_[tail]);
        tail_.store((tail + 1) & kMask, std::memory_order_release);
        return true;
    }

    [[nodiscard]] std::optional<T> tryPop() noexcept {
        T val{};
        if (tryPop(val)) {
            return val;
        }
        return std::nullopt;
    }

    [[nodiscard]] size_t sizeApprox() const noexcept {
        const size_t h = head_.load(std::memory_order_acquire);
        const size_t t = tail_.load(std::memory_order_acquire);
        return (h - t) & kMask;
    }

    [[nodiscard]] bool empty() const noexcept {
        return head_.load(std::memory_order_acquire) == tail_.load(std::memory_order_acquire);
    }

    static constexpr size_t maxElements() noexcept { return Capacity - 1; }

private:
    static constexpr size_t kMask = Capacity - 1;

    alignas(64) std::atomic<size_t> head_{0};
    alignas(64) std::atomic<size_t> tail_{0};
    alignas(64) std::array<T, Capacity> buffer_{};
};

/// Optional lock-free discrete UI command emitted from UI widgets toward external app logic.
enum class UiCommandType : uint8_t {
    None = 0,
    NoteOn,
    NoteOff,
    Aftertouch,
    TransportPlay,
    TransportPause,
    TransportStop,
    TransportRecordToggle,
    TransportLoopToggle,
    TransportSeekPpq,
    ParamGestureBegin,
    ParamGestureEnd,
    Custom
};

struct UiCommand {
    UiCommandType type{UiCommandType::None};
    uint8_t channel{0};
    uint8_t note_or_index{0};
    uint8_t flags{0};
    uint32_t param_id{0};
    float value_f{0.0f};
    int64_t position_ppq{0};
    uint64_t steady_time_ns{0};
};

using UiCommandSink = SpscQueue<UiCommand, 1024>;

} // namespace gauderio::ui

namespace guik = gauderio::ui;
