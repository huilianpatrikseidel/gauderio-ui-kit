#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "guik/core/irenderer.hpp"
#include "guik/core/signal.hpp"
#include "guik/core/types.hpp"
#include "guik/core/weak_ref.hpp"
#include "guik/platform/thumbnail_provider.hpp"

namespace gauderio::ui {

class ApplicationContext;
class ThumbnailGrid;
class Widget;

struct AsyncThumbnailCacheConfig {
    size_t max_vram_bytes{128u * 1024u * 1024u}; // 128 MB default VRAM budget
    int32_t base_thumb_px{256};                  // Base size at 100% DPI (scaled up to 512px in HiDPI)
    size_t max_concurrent_jobs{3};               // Keep TaskPool responsive for other background work
    size_t max_uploads_per_tick{8};              // UI-thread upload time-slicing (< 1 ms/frame)
    size_t overscan_items{12};                   // Prefetch items around visible range
};

/// Centralized asynchronous GPU texture cache for ThumbnailGrid / Filmstrip views.
/// - Byte-budgeted LRU eviction in VRAM (default 128 MB) with automatic TextureHandle clearing on attached grids.
/// - LIFO priority queue favoring the most recently scrolled visible range.
/// - Optional pluggable IThumbnailProvider (default: SystemThumbnailProvider) and IThumbnailDiskCache (e.g. thumbs.db).
/// - HiDPI-aware target thumbnail sizing.
class AsyncThumbnailCache {
public:
    struct CachedEntry {
        TextureHandle texture{0};
        Vec2I pixel_size{0, 0};
        size_t byte_size{0};
    };

    explicit AsyncThumbnailCache(ApplicationContext& ctx, AsyncThumbnailCacheConfig cfg = {});
    ~AsyncThumbnailCache();

    AsyncThumbnailCache(const AsyncThumbnailCache&) = delete;
    AsyncThumbnailCache& operator=(const AsyncThumbnailCache&) = delete;

    void setProvider(std::shared_ptr<IThumbnailProvider> provider);
    void setDiskCache(std::shared_ptr<IThumbnailDiskCache> disk_cache);
    void setConfig(const AsyncThumbnailCacheConfig& cfg);
    [[nodiscard]] const AsyncThumbnailCacheConfig& config() const noexcept { return cfg_; }

    /// Computes recommended target thumbnail dimension (px) for a cell size and effective DPI scale.
    [[nodiscard]] int32_t targetThumbPx(float cell_w, float cell_h, float dpi_scale) const noexcept;

    /// Looks up an already-uploaded GPU texture and refreshes its LRU timestamp.
    [[nodiscard]] CachedEntry lookup(std::string_view key);

    /// Enqueues a decode request if not cached, failed, or already in flight.
    /// High-priority requests are pushed to the front (LIFO) so fast scrolling stays instantaneous.
    void request(const ThumbnailRequest& req, bool high_priority = true);

    /// Cancels/drops queued (not yet started) pending requests outside the given active keys set.
    void prunePendingNotIn(const std::unordered_set<std::string>& keep_keys);

    /// Invalidates a single key (destroys GPU texture, clears failed marker, notifies attached grids).
    void invalidate(std::string_view key);

    /// Destroys all uploaded GPU textures and invalidates all in-flight jobs.
    void clear();

    /// Attaches/detaches a ThumbnailGrid so it receives automatic texture updates and eviction clears.
    void attachGrid(ThumbnailGrid* grid);
    void detachGrid(ThumbnailGrid* grid);

    /// Processes queued ready GPU uploads (automatically scheduled on mainExecutor; callable synchronously in tests).
    void flushUploads();

    [[nodiscard]] size_t entryCount() const noexcept { return entries_.size(); }
    [[nodiscard]] size_t vramBytesUsed() const noexcept { return vram_bytes_used_; }
    [[nodiscard]] size_t pendingCount() const noexcept { return pending_queue_.size(); }
    [[nodiscard]] size_t activeJobs() const noexcept { return active_jobs_; }

    /// Emitted on the UI thread when a thumbnail texture finishes uploading.
    Signal<uint64_t /*user_id*/, std::string_view /*key*/, TextureHandle, Vec2I> onThumbnailReady;
    /// Emitted on the UI thread when a thumbnail texture is evicted or invalidated.
    Signal<std::string_view /*key*/> onThumbnailEvicted;

private:
    struct TransparentHash {
        using is_transparent = void;
        size_t operator()(std::string_view sv) const noexcept {
            return std::hash<std::string_view>{}(sv);
        }
    };
    struct TransparentEqual {
        using is_transparent = void;
        bool operator()(std::string_view a, std::string_view b) const noexcept {
            return a == b;
        }
    };

    struct LruEntry {
        TextureHandle texture{0};
        Vec2I pixel_size{0, 0};
        size_t byte_size{0};
        uint64_t last_used{0};
        uint64_t user_id{0};
    };

    struct ReadyDecode {
        uint64_t generation{0};
        ThumbnailRequest req;
        ThumbnailDecodeResult result;
    };

    void pumpQueue();
    void evictIfNeeded();
    void scheduleUploadDrain();
    void notifyGridsTexture(std::string_view key, uint64_t user_id, TextureHandle tex, Vec2I px_size);
    void collectVisibleKeys(std::unordered_set<std::string>& out_keys) const;

    ApplicationContext& ctx_;
    AsyncThumbnailCacheConfig cfg_{};
    std::shared_ptr<IThumbnailProvider> provider_;
    std::shared_ptr<IThumbnailDiskCache> disk_cache_;
    std::shared_ptr<std::atomic<bool>> alive_;

    uint64_t generation_{1};
    uint64_t clock_{0};
    size_t vram_bytes_used_{0};
    size_t active_jobs_{0};
    bool upload_drain_scheduled_{false};

    std::unordered_map<std::string, LruEntry, TransparentHash, TransparentEqual> entries_;
    std::unordered_set<std::string, TransparentHash, TransparentEqual> in_flight_;
    std::unordered_set<std::string, TransparentHash, TransparentEqual> failed_;
    std::deque<ThumbnailRequest> pending_queue_;
    std::unordered_set<std::string> pending_keys_;

    std::mutex ready_mutex_;
    std::deque<ReadyDecode> ready_queue_;

    std::vector<WeakRef<Widget>> attached_grids_;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
