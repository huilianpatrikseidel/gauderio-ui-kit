#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <utility>

namespace gauderio::ui {

/// Wait-free single-producer, single-consumer Triple Buffer ("latest value" mailbox).
/// Ideal for pre-computed spectrum bins, oscilloscope snapshots, and envelope/LFO visual phases
/// where the UI always wants the newest frame without FIFO backlog or locks.
template <typename T>
class LatestFrameMailbox {
public:
    LatestFrameMailbox() = default;

    /// Producer obtains a writable slot, fills it, then calls publish().
    [[nodiscard]] T& writeBuffer() noexcept {
        return slots_[write_idx_];
    }

    /// Atomically publishes the filled write slot as the new latest frame.
    void publish() noexcept {
        const uint8_t prev = shared_state_.exchange(
            static_cast<uint8_t>(write_idx_ | kNewDataBit),
            std::memory_order_acq_rel);
        write_idx_ = static_cast<uint8_t>(prev & kIndexMask);
        generation_.fetch_add(1, std::memory_order_release);
    }

    /// Convenience helper for publishing a copy/move of value.
    void publish(const T& value) {
        writeBuffer() = value;
        publish();
    }

    void publish(T&& value) noexcept {
        writeBuffer() = std::move(value);
        publish();
    }

    /// Consumer checks if a newer frame is available and swaps it into readBuffer().
    /// Returns true if a new frame was acquired.
    [[nodiscard]] bool acquireLatest() noexcept {
        const uint8_t state = shared_state_.load(std::memory_order_relaxed);
        if ((state & kNewDataBit) == 0) {
            return false;
        }
        const uint8_t prev = shared_state_.exchange(
            static_cast<uint8_t>(read_idx_),
            std::memory_order_acq_rel);
        read_idx_ = static_cast<uint8_t>(prev & kIndexMask);
        return true;
    }

    [[nodiscard]] const T& readBuffer() const noexcept {
        return slots_[read_idx_];
    }

    [[nodiscard]] uint64_t generation() const noexcept {
        return generation_.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool hasUnread() const noexcept {
        return (shared_state_.load(std::memory_order_acquire) & kNewDataBit) != 0;
    }

private:
    static constexpr uint8_t kIndexMask = 0x03u;
    static constexpr uint8_t kNewDataBit = 0x04u;

    alignas(64) std::array<T, 3> slots_{};
    alignas(64) std::atomic<uint8_t> shared_state_{1}; // middle slot starts as index 1, no new data
    alignas(64) std::atomic<uint64_t> generation_{0};
    alignas(64) uint8_t write_idx_{0};
    alignas(64) uint8_t read_idx_{2};
};

/// Standard pre-computed spectrum frame payload (UI-only display bins in dB).
template <size_t MaxBins = 512>
struct SpectrumFrame {
    std::array<float, MaxBins> magnitudes_db{};
    uint32_t bin_count{0};
    float min_freq_hz{20.0f};
    float max_freq_hz{20000.0f};
    float sample_rate_hz{48000.0f};
};

/// Standard pre-computed oscilloscope frame payload (normalized [-1..1] pairs).
template <size_t MaxSamples = 1024>
struct ScopeFrame {
    std::array<float, MaxSamples> left{};
    std::array<float, MaxSamples> right{};
    uint32_t sample_count{0};
    float phase_correlation{0.0f}; // pre-computed [-1..+1]
};

/// Envelope / LFO playhead visual indicator published by app.
struct ModulationVisualPhase {
    float normalized_phase{0.0f};  // [0..1]
    float current_value{0.0f};     // [0..1] or [-1..1]
    uint8_t active_stage{0};       // 0=Idle, 1=D, 2=A, 3=H, 4=D, 5=S, 6=R
    bool active{false};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
