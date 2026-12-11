#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>

namespace gauderio::ui {

inline constexpr int64_t kDefaultPpq = 960;

struct TempoChange {
    int64_t tick_ppq{0};
    double bpm{120.0};
};

struct MeterChange {
    int64_t tick_ppq{0};
    uint8_t numerator{4};
    uint8_t denominator{4};
};

struct BarBeatTick {
    int64_t bar{1};
    int32_t beat{1};
    int32_t tick{0};
};

/// Pure timing math utility for visual timelines (TimelineRuler, PianoRoll, TransportDisplay).
/// Uses exact integer PPQ ticks (960 PPQ default) so zero floating-point drift occurs.
class TempoMap {
public:
    explicit TempoMap(int64_t ppq = kDefaultPpq, double initial_bpm = 120.0)
        : ppq_(ppq > 0 ? ppq : kDefaultPpq) {
        tempos_.push_back({0, initial_bpm > 1.0 ? initial_bpm : 120.0});
    }

    [[nodiscard]] int64_t ppq() const noexcept { return ppq_; }

    void setInitialBpm(double bpm) {
        tempos_[0].bpm = std::clamp(bpm, 20.0, 999.0);
    }

    void addTempoChange(int64_t tick_ppq, double bpm) {
        bpm = std::clamp(bpm, 20.0, 999.0);
        auto it = std::lower_bound(tempos_.begin(), tempos_.end(), tick_ppq,
                                   [](const TempoChange& a, int64_t t) { return a.tick_ppq < t; });
        if (it != tempos_.end() && it->tick_ppq == tick_ppq) {
            it->bpm = bpm;
        } else {
            tempos_.insert(it, TempoChange{tick_ppq, bpm});
        }
    }

    [[nodiscard]] double bpmAt(int64_t tick_ppq) const noexcept {
        double bpm = tempos_.front().bpm;
        for (const auto& tc : tempos_) {
            if (tc.tick_ppq > tick_ppq) break;
            bpm = tc.bpm;
        }
        return bpm;
    }

    [[nodiscard]] double ticksToSeconds(int64_t target_tick) const noexcept {
        if (target_tick <= 0) return 0.0;
        double seconds = 0.0;
        for (size_t i = 0; i < tempos_.size(); ++i) {
            const int64_t seg_start = tempos_[i].tick_ppq;
            if (seg_start >= target_tick) break;
            const int64_t seg_end = (i + 1 < tempos_.size())
                                        ? std::min(target_tick, tempos_[i + 1].tick_ppq)
                                        : target_tick;
            const double beats = static_cast<double>(seg_end - seg_start) / static_cast<double>(ppq_);
            seconds += beats * (60.0 / tempos_[i].bpm);
        }
        return seconds;
    }

    [[nodiscard]] int64_t secondsToTicks(double target_sec) const noexcept {
        if (target_sec <= 0.0) return 0;
        double accum_sec = 0.0;
        for (size_t i = 0; i < tempos_.size(); ++i) {
            const double sec_per_beat = 60.0 / tempos_[i].bpm;
            if (i + 1 < tempos_.size()) {
                const int64_t seg_ticks = tempos_[i + 1].tick_ppq - tempos_[i].tick_ppq;
                const double seg_sec = (static_cast<double>(seg_ticks) / static_cast<double>(ppq_)) * sec_per_beat;
                if (accum_sec + seg_sec > target_sec) {
                    const double rem = target_sec - accum_sec;
                    return tempos_[i].tick_ppq +
                           static_cast<int64_t>(std::llround((rem / sec_per_beat) * static_cast<double>(ppq_)));
                }
                accum_sec += seg_sec;
            } else {
                const double rem = target_sec - accum_sec;
                return tempos_[i].tick_ppq +
                       static_cast<int64_t>(std::llround((rem / sec_per_beat) * static_cast<double>(ppq_)));
            }
        }
        return 0;
    }

private:
    int64_t ppq_{kDefaultPpq};
    std::vector<TempoChange> tempos_;
};

class MeterMap {
public:
    explicit MeterMap(int64_t ppq = kDefaultPpq, uint8_t num = 4, uint8_t den = 4)
        : ppq_(ppq > 0 ? ppq : kDefaultPpq) {
        meters_.push_back({0, num ? num : uint8_t{4}, den ? den : uint8_t{4}});
    }

    void addMeterChange(int64_t tick_ppq, uint8_t num, uint8_t den) {
        auto it = std::lower_bound(meters_.begin(), meters_.end(), tick_ppq,
                                   [](const MeterChange& a, int64_t t) { return a.tick_ppq < t; });
        if (it != meters_.end() && it->tick_ppq == tick_ppq) {
            it->numerator = num;
            it->denominator = den;
        } else {
            meters_.insert(it, MeterChange{tick_ppq, num, den});
        }
    }

    [[nodiscard]] int64_t ticksPerBeat(uint8_t denominator) const noexcept {
        return (ppq_ * 4) / std::max<int64_t>(1, denominator);
    }

    [[nodiscard]] BarBeatTick ticksToBarBeatTick(int64_t tick_ppq) const noexcept {
        if (tick_ppq < 0) tick_ppq = 0;
        int64_t current_bar = 1;
        for (size_t i = 0; i < meters_.size(); ++i) {
            const auto& m = meters_[i];
            const int64_t tpb = ticksPerBeat(m.denominator);
            const int64_t ticks_per_bar = tpb * m.numerator;
            const int64_t next_change = (i + 1 < meters_.size()) ? meters_[i + 1].tick_ppq : INT64_MAX;
            if (tick_ppq < next_change) {
                const int64_t rel = tick_ppq - m.tick_ppq;
                const int64_t bars_elapsed = rel / ticks_per_bar;
                const int64_t rem_bar = rel % ticks_per_bar;
                const int64_t beat_idx = rem_bar / tpb;
                const int64_t rem_tick = rem_bar % tpb;
                return BarBeatTick{
                    .bar = current_bar + bars_elapsed,
                    .beat = static_cast<int32_t>(beat_idx + 1),
                    .tick = static_cast<int32_t>(rem_tick),
                };
            }
            const int64_t seg_ticks = next_change - m.tick_ppq;
            current_bar += (seg_ticks + ticks_per_bar - 1) / ticks_per_bar;
        }
        return {};
    }

private:
    int64_t ppq_{kDefaultPpq};
    std::vector<MeterChange> meters_;
};

/// Plain transport display snapshot published by the app.
struct TransportState {
    int64_t position_ppq{0};
    double bpm{120.0};
    double sample_rate_hz{48000.0};
    int64_t ppq_resolution{kDefaultPpq};
    uint8_t time_sig_num{4};
    uint8_t time_sig_den{4};
    bool playing{false};
    bool recording{false};
    bool looping{false};
    float app_load_pct{0.0f}; // optional app-reported metric
    uint64_t steady_time_ns{0};
};

/// Lock-free Seqlock holding the latest TransportState + smooth 60 FPS visual interpolation helper.
class alignas(64) TransportSnapshot {
public:
    static uint64_t nowSteadyNs() noexcept {
        return static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch())
                .count());
    }

    /// Producer thread writes atomically via seqlock (zero blocking for writer).
    void publish(const TransportState& state) noexcept {
        const uint64_t seq = seq_.load(std::memory_order_relaxed);
        seq_.store(seq + 1, std::memory_order_release); // odd = writing
        state_ = state;
        if (state_.steady_time_ns == 0) {
            state_.steady_time_ns = nowSteadyNs();
        }
        seq_.store(seq + 2, std::memory_order_release); // even = stable
    }

    /// UI thread reads a consistent copy without mutexes.
    [[nodiscard]] TransportState read() const noexcept {
        TransportState copy{};
        for (;;) {
            const uint64_t s1 = seq_.load(std::memory_order_acquire);
            if ((s1 & 1u) != 0) continue; // writer active
            copy = state_;
            std::atomic_thread_fence(std::memory_order_acquire);
            const uint64_t s2 = seq_.load(std::memory_order_relaxed);
            if (s1 == s2) return copy;
        }
    }

    /// Smoothly extrapolates visual playhead position at `now_ns` between sparse app callbacks.
    [[nodiscard]] int64_t interpolatedPpq(uint64_t now_ns = nowSteadyNs()) const noexcept {
        const TransportState s = read();
        if (!s.playing || now_ns <= s.steady_time_ns) {
            return s.position_ppq;
        }
        // Clamp extrapolation window to 100 ms to avoid visual runaway if producer stalls.
        const double dt_sec = std::min(0.1, static_cast<double>(now_ns - s.steady_time_ns) * 1e-9);
        const double beats_per_sec = s.bpm / 60.0;
        const double delta_ticks = dt_sec * beats_per_sec * static_cast<double>(s.ppq_resolution);
        return s.position_ppq + static_cast<int64_t>(std::llround(delta_ticks));
    }

    [[nodiscard]] uint64_t generation() const noexcept {
        return seq_.load(std::memory_order_acquire) >> 1u;
    }

private:
    std::atomic<uint64_t> seq_{0};
    TransportState state_{};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
