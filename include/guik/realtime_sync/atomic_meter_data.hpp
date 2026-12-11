#pragma once

#include <atomic>
#include <cstdint>
#include <limits>

namespace gauderio::ui {

/// Pre-computed level readings pushed by an external application thread for visual display.
/// Gauderio UI Kit performs ZERO DSP/audio measurement; LevelMeter reads these atomics
/// and applies display-only fall/hold ballistics on the UI thread.
struct alignas(64) AtomicMeterData {
    static constexpr float kFloorDb = -96.0f;

    std::atomic<float> peak_db{kFloorDb};
    std::atomic<float> rms_db{kFloorDb};
    std::atomic<float> true_peak_db{kFloorDb};
    std::atomic<float> lufs_momentary{kFloorDb};
    std::atomic<float> lufs_short_term{kFloorDb};
    std::atomic<float> lufs_integrated{kFloorDb};
    std::atomic<bool> clip_latch{false};
    std::atomic<uint64_t> generation{0};

    /// Called by the producer thread (lock-free, allocation-free).
    void publish(float peak, float rms, float true_peak = kFloorDb, bool clipped = false) noexcept {
        peak_db.store(peak, std::memory_order_relaxed);
        rms_db.store(rms, std::memory_order_relaxed);
        true_peak_db.store(true_peak, std::memory_order_relaxed);
        if (clipped || peak >= 0.0f || true_peak >= 0.0f) {
            clip_latch.store(true, std::memory_order_relaxed);
        }
        generation.fetch_add(1, std::memory_order_release);
    }

    /// Optional pre-computed loudness values supplied by the consuming application.
    void publishLoudness(float momentary, float short_term, float integrated) noexcept {
        lufs_momentary.store(momentary, std::memory_order_relaxed);
        lufs_short_term.store(short_term, std::memory_order_relaxed);
        lufs_integrated.store(integrated, std::memory_order_relaxed);
        generation.fetch_add(1, std::memory_order_release);
    }

    struct Snapshot {
        float peak_db{kFloorDb};
        float rms_db{kFloorDb};
        float true_peak_db{kFloorDb};
        float lufs_momentary{kFloorDb};
        float lufs_short_term{kFloorDb};
        float lufs_integrated{kFloorDb};
        bool clipped{false};
        uint64_t generation{0};
    };

    /// Called by the UI thread (lock-free).
    [[nodiscard]] Snapshot read() const noexcept {
        const uint64_t gen = generation.load(std::memory_order_acquire);
        return Snapshot{
            .peak_db = peak_db.load(std::memory_order_relaxed),
            .rms_db = rms_db.load(std::memory_order_relaxed),
            .true_peak_db = true_peak_db.load(std::memory_order_relaxed),
            .lufs_momentary = lufs_momentary.load(std::memory_order_relaxed),
            .lufs_short_term = lufs_short_term.load(std::memory_order_relaxed),
            .lufs_integrated = lufs_integrated.load(std::memory_order_relaxed),
            .clipped = clip_latch.load(std::memory_order_relaxed),
            .generation = gen,
        };
    }

    void resetClip() noexcept {
        clip_latch.store(false, std::memory_order_relaxed);
        generation.fetch_add(1, std::memory_order_release);
    }

    void silence() noexcept {
        peak_db.store(kFloorDb, std::memory_order_relaxed);
        rms_db.store(kFloorDb, std::memory_order_relaxed);
        true_peak_db.store(kFloorDb, std::memory_order_relaxed);
        generation.fetch_add(1, std::memory_order_release);
    }

    [[nodiscard]] bool isActiveAbove(float threshold_db = -90.0f) const noexcept {
        return peak_db.load(std::memory_order_relaxed) > threshold_db ||
               rms_db.load(std::memory_order_relaxed) > threshold_db;
    }
};

/// Lock-free atomic bitset of currently active MIDI notes (0..127) for visual highlighting
/// in VirtualKeyboard and KeyZoneEditor. Zero MIDI processing inside guik.
struct alignas(64) AtomicNoteActivity {
    std::atomic<uint64_t> low_bits{0};   // notes 0..63
    std::atomic<uint64_t> high_bits{0};  // notes 64..127
    std::atomic<uint64_t> generation{0};

    void setNote(uint8_t note, bool active) noexcept {
        if (note >= 128) return;
        const uint64_t mask = uint64_t{1} << (note & 63u);
        auto& word = (note < 64) ? low_bits : high_bits;
        if (active) {
            word.fetch_or(mask, std::memory_order_relaxed);
        } else {
            word.fetch_and(~mask, std::memory_order_relaxed);
        }
        generation.fetch_add(1, std::memory_order_release);
    }

    [[nodiscard]] bool isNoteActive(uint8_t note) const noexcept {
        if (note >= 128) return false;
        const uint64_t mask = uint64_t{1} << (note & 63u);
        const auto& word = (note < 64) ? low_bits : high_bits;
        return (word.load(std::memory_order_acquire) & mask) != 0;
    }

    void clearAll() noexcept {
        low_bits.store(0, std::memory_order_relaxed);
        high_bits.store(0, std::memory_order_relaxed);
        generation.fetch_add(1, std::memory_order_release);
    }
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
