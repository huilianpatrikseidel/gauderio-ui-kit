#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace gauderio::ui {

/// Immutable multi-resolution peak pyramid for O(width) visual waveform rendering at any zoom level.
/// Built purely from pre-decoded float samples supplied by the consuming application (ZERO audio I/O).
class WaveformPeakData {
public:
    struct PeakBucket {
        float min_val{0.0f};
        float max_val{0.0f};
        float rms_val{0.0f};
    };

    struct MipLevel {
        uint32_t samples_per_bucket{1};
        std::vector<PeakBucket> buckets;
    };

    /// Builds an immutable mip pyramid on any background TaskPool thread.
    static std::shared_ptr<const WaveformPeakData> buildFromSamples(
        std::span<const float> mono_or_channel_samples,
        double sample_rate_hz = 48000.0,
        uint32_t base_block_size = 64) {
        auto data = std::make_shared<WaveformPeakData>();
        data->total_samples_ = mono_or_channel_samples.size();
        data->sample_rate_hz_ = sample_rate_hz > 0.0 ? sample_rate_hz : 48000.0;
        if (mono_or_channel_samples.empty()) {
            return data;
        }

        const uint32_t block = std::max<uint32_t>(16u, base_block_size);
        const size_t base_count = (mono_or_channel_samples.size() + block - 1) / block;

        MipLevel level0;
        level0.samples_per_bucket = block;
        level0.buckets.resize(base_count);

        for (size_t b = 0; b < base_count; ++b) {
            const size_t start = b * block;
            const size_t end = std::min(start + block, mono_or_channel_samples.size());
            float mn = 1.0f;
            float mx = -1.0f;
            double sum_sq = 0.0;
            for (size_t i = start; i < end; ++i) {
                const float s = mono_or_channel_samples[i];
                if (s < mn) mn = s;
                if (s > mx) mx = s;
                sum_sq += static_cast<double>(s) * static_cast<double>(s);
            }
            const double count = static_cast<double>(end - start);
            level0.buckets[b] = PeakBucket{
                .min_val = mn,
                .max_val = mx,
                .rms_val = static_cast<float>(std::sqrt(sum_sq / std::max(1.0, count))),
            };
        }
        data->levels_.push_back(std::move(level0));

        // Build 4x decimated upper mip levels until <= 256 buckets remain
        while (data->levels_.back().buckets.size() > 256) {
            const auto& prev = data->levels_.back();
            MipLevel next;
            next.samples_per_bucket = prev.samples_per_bucket * 4u;
            const size_t next_count = (prev.buckets.size() + 3) / 4;
            next.buckets.resize(next_count);
            for (size_t b = 0; b < next_count; ++b) {
                const size_t start = b * 4;
                const size_t end = std::min(start + 4, prev.buckets.size());
                float mn = 1.0f;
                float mx = -1.0f;
                float rms_sq = 0.0f;
                for (size_t i = start; i < end; ++i) {
                    mn = std::min(mn, prev.buckets[i].min_val);
                    mx = std::max(mx, prev.buckets[i].max_val);
                    rms_sq += prev.buckets[i].rms_val * prev.buckets[i].rms_val;
                }
                next.buckets[b] = PeakBucket{
                    .min_val = mn,
                    .max_val = mx,
                    .rms_val = std::sqrt(rms_sq / static_cast<float>(end - start)),
                };
            }
            data->levels_.push_back(std::move(next));
        }
        return data;
    }

    /// Queries exactly `out_columns.size()` peak buckets across [start_sample, end_sample) in O(width).
    void queryRange(size_t start_sample, size_t end_sample, std::span<PeakBucket> out_columns) const noexcept {
        if (out_columns.empty()) return;
        if (levels_.empty() || end_sample <= start_sample || total_samples_ == 0) {
            std::fill(out_columns.begin(), out_columns.end(), PeakBucket{});
            return;
        }
        end_sample = std::min(end_sample, total_samples_);
        const double samples_per_col =
            static_cast<double>(end_sample - start_sample) / static_cast<double>(out_columns.size());

        // Select the coarsest mip level whose bucket size <= samples_per_col
        size_t chosen = 0;
        for (size_t i = 0; i < levels_.size(); ++i) {
            if (static_cast<double>(levels_[i].samples_per_bucket) <= samples_per_col) {
                chosen = i;
            } else {
                break;
            }
        }

        const auto& lvl = levels_[chosen];
        const double inv_spb = 1.0 / static_cast<double>(lvl.samples_per_bucket);
        const size_t max_idx = lvl.buckets.size() - 1;

        for (size_t col = 0; col < out_columns.size(); ++col) {
            const double s0 = static_cast<double>(start_sample) + static_cast<double>(col) * samples_per_col;
            const double s1 = s0 + samples_per_col;
            const size_t b0 = std::min(max_idx, static_cast<size_t>(s0 * inv_spb));
            const size_t b1 = std::min(max_idx, static_cast<size_t>(s1 * inv_spb));
            PeakBucket acc = lvl.buckets[b0];
            for (size_t b = b0 + 1; b <= b1; ++b) {
                acc.min_val = std::min(acc.min_val, lvl.buckets[b].min_val);
                acc.max_val = std::max(acc.max_val, lvl.buckets[b].max_val);
                acc.rms_val = std::max(acc.rms_val, lvl.buckets[b].rms_val);
            }
            out_columns[col] = acc;
        }
    }

    [[nodiscard]] size_t totalSamples() const noexcept { return total_samples_; }
    [[nodiscard]] double sampleRateHz() const noexcept { return sample_rate_hz_; }
    [[nodiscard]] size_t mipLevelCount() const noexcept { return levels_.size(); }

private:
    size_t total_samples_{0};
    double sample_rate_hz_{48000.0};
    std::vector<MipLevel> levels_;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
