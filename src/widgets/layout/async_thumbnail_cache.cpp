#include "guik/widgets/layout/async_thumbnail_cache.hpp"

#include "guik/core/application.hpp"
#include "guik/widgets/layout/layout_widgets.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <span>

namespace gauderio::ui {

AsyncThumbnailCache::AsyncThumbnailCache(ApplicationContext& ctx, AsyncThumbnailCacheConfig cfg)
    : ctx_(ctx),
      cfg_(cfg),
      provider_(std::make_shared<SystemThumbnailProvider>()),
      alive_(std::make_shared<std::atomic<bool>>(true)) {}

AsyncThumbnailCache::~AsyncThumbnailCache() {
    alive_->store(false, std::memory_order_release);
    clear();
}

void AsyncThumbnailCache::setProvider(std::shared_ptr<IThumbnailProvider> provider) {
    provider_ = provider ? std::move(provider) : std::make_shared<SystemThumbnailProvider>();
}

void AsyncThumbnailCache::setDiskCache(std::shared_ptr<IThumbnailDiskCache> disk_cache) {
    disk_cache_ = std::move(disk_cache);
}

void AsyncThumbnailCache::setConfig(const AsyncThumbnailCacheConfig& cfg) {
    cfg_ = cfg;
    evictIfNeeded();
    pumpQueue();
}

int32_t AsyncThumbnailCache::targetThumbPx(float cell_w, float cell_h, float dpi_scale) const noexcept {
    const float sc = std::max(1.0f, dpi_scale);
    const int32_t base = std::clamp(cfg_.base_thumb_px, 64, 512);
    const int32_t from_cell = static_cast<int32_t>(std::ceil(std::max(cell_w, cell_h) * sc));
    const int32_t from_base = static_cast<int32_t>(std::ceil(static_cast<float>(base) * sc));
    return std::clamp(std::max(from_cell, from_base), base, 512);
}

AsyncThumbnailCache::CachedEntry AsyncThumbnailCache::lookup(std::string_view key) {
    if (key.empty()) return {};
    const auto it = entries_.find(key);
    if (it == entries_.end()) return {};
    it->second.last_used = ++clock_;
    return {it->second.texture, it->second.pixel_size, it->second.byte_size};
}

void AsyncThumbnailCache::request(const ThumbnailRequest& req, bool high_priority) {
    if (req.key.empty()) return;
    if (entries_.contains(req.key) || failed_.contains(req.key) || in_flight_.contains(req.key)) {
        return;
    }

    if (pending_keys_.contains(req.key)) {
        if (high_priority) {
            auto it = std::find_if(pending_queue_.begin(), pending_queue_.end(),
                                   [&](const ThumbnailRequest& r) { return r.key == req.key; });
            if (it != pending_queue_.end()) {
                ThumbnailRequest moved = std::move(*it);
                pending_queue_.erase(it);
                pending_queue_.push_back(std::move(moved));
            }
        }
        return;
    }

    pending_keys_.insert(req.key);
    if (high_priority) {
        pending_queue_.push_back(req);   // LIFO: back popped first!
    } else {
        pending_queue_.push_front(req);
    }
    pumpQueue();
}

void AsyncThumbnailCache::prunePendingNotIn(const std::unordered_set<std::string>& keep_keys) {
    if (pending_queue_.empty()) return;
    std::deque<ThumbnailRequest> kept;
    pending_keys_.clear();
    for (auto& r : pending_queue_) {
        if (keep_keys.contains(r.key)) {
            pending_keys_.insert(r.key);
            kept.push_back(std::move(r));
        }
    }
    pending_queue_ = std::move(kept);
}

void AsyncThumbnailCache::invalidate(std::string_view key) {
    if (key.empty()) return;
    if (const auto fit = failed_.find(key); fit != failed_.end()) {
        failed_.erase(fit);
    }
    // Remove from pending queue if not yet started
    if (pending_keys_.erase(std::string(key)) > 0) {
        pending_queue_.erase(
            std::remove_if(pending_queue_.begin(), pending_queue_.end(),
                           [key](const ThumbnailRequest& r) { return r.key == key; }),
            pending_queue_.end());
    }
    uint64_t user_id = 0;
    const auto it = entries_.find(key);
    if (it != entries_.end()) {
        user_id = it->second.user_id;
        if (it->second.texture != 0) {
            if (auto* r = ctx_.renderer()) {
                r->destroyTexture(it->second.texture);
            }
        }
        vram_bytes_used_ = (vram_bytes_used_ >= it->second.byte_size)
            ? (vram_bytes_used_ - it->second.byte_size)
            : 0;
        entries_.erase(it);
        notifyGridsTexture(key, user_id, 0, {0, 0});
        onThumbnailEvicted.emit(key);
    }
}

void AsyncThumbnailCache::clear() {
    ++generation_;
    if (auto* r = ctx_.renderer()) {
        for (const auto& [_, entry] : entries_) {
            if (entry.texture != 0) r->destroyTexture(entry.texture);
        }
    }
    for (const auto& [key, entry] : entries_) {
        notifyGridsTexture(key, entry.user_id, 0, {0, 0});
    }
    entries_.clear();
    vram_bytes_used_ = 0;
    in_flight_.clear();
    failed_.clear();
    pending_queue_.clear();
    pending_keys_.clear();
    {
        std::lock_guard lock(ready_mutex_);
        ready_queue_.clear();
    }
}

void AsyncThumbnailCache::attachGrid(ThumbnailGrid* grid) {
    if (!grid) return;
    const WeakRef<Widget> w = grid->weakSelf();
    for (const auto& existing : attached_grids_) {
        if (existing.get() == grid) return;
    }
    attached_grids_.push_back(w);
}

void AsyncThumbnailCache::detachGrid(ThumbnailGrid* grid) {
    if (!grid) return;
    attached_grids_.erase(
        std::remove_if(attached_grids_.begin(), attached_grids_.end(),
                       [grid](const WeakRef<Widget>& w) {
                           Widget* ptr = w.get();
                           return !ptr || ptr == grid;
                       }),
        attached_grids_.end());
}

void AsyncThumbnailCache::collectVisibleKeys(std::unordered_set<std::string>& out_keys) const {
    for (const auto& ref : attached_grids_) {
        if (auto* g = dynamic_cast<ThumbnailGrid*>(ref.get())) {
            g->appendActiveThumbnailKeys(out_keys);
        }
    }
}

void AsyncThumbnailCache::notifyGridsTexture(std::string_view key, uint64_t user_id,
                                             TextureHandle tex, Vec2I px_size) {
    attached_grids_.erase(
        std::remove_if(attached_grids_.begin(), attached_grids_.end(),
                       [&](const WeakRef<Widget>& ref) {
                           Widget* ptr = ref.get();
                           if (!ptr) return true;
                           if (auto* g = dynamic_cast<ThumbnailGrid*>(ptr)) {
                               g->applyCachedThumbnail(key, user_id, tex, px_size);
                           }
                           return false;
                       }),
        attached_grids_.end());
}

void AsyncThumbnailCache::evictIfNeeded() {
    if (cfg_.max_vram_bytes == 0 || vram_bytes_used_ <= cfg_.max_vram_bytes) return;

    std::unordered_set<std::string> protected_keys;
    collectVisibleKeys(protected_keys);
    auto* renderer = ctx_.renderer();

    while (vram_bytes_used_ > cfg_.max_vram_bytes && !entries_.empty()) {
        auto victim = entries_.end();
        uint64_t min_tick = std::numeric_limits<uint64_t>::max();
        // Prefer evicting non-visible entries first.
        for (auto it = entries_.begin(); it != entries_.end(); ++it) {
            if (protected_keys.contains(it->first)) continue;
            if (it->second.last_used < min_tick) {
                min_tick = it->second.last_used;
                victim = it;
            }
        }
        // Fallback: if every cached entry is currently protected, evict oldest overall.
        if (victim == entries_.end()) {
            for (auto it = entries_.begin(); it != entries_.end(); ++it) {
                if (it->second.last_used < min_tick) {
                    min_tick = it->second.last_used;
                    victim = it;
                }
            }
        }
        if (victim == entries_.end()) break;

        const std::string evicted_key = victim->first;
        const uint64_t user_id = victim->second.user_id;
        const TextureHandle tex = victim->second.texture;
        const size_t bytes = victim->second.byte_size;
        entries_.erase(victim);
        vram_bytes_used_ = (vram_bytes_used_ >= bytes) ? (vram_bytes_used_ - bytes) : 0;

        if (renderer && tex != 0) renderer->destroyTexture(tex);
        notifyGridsTexture(evicted_key, user_id, 0, {0, 0});
        onThumbnailEvicted.emit(evicted_key);
    }
}

void AsyncThumbnailCache::scheduleUploadDrain() {
    if (upload_drain_scheduled_) return;
    upload_drain_scheduled_ = true;
    const auto alive = alive_;
    ctx_.mainExecutor().post([this, alive]() {
        if (!alive->load(std::memory_order_acquire)) return;
        upload_drain_scheduled_ = false;
        flushUploads();
    });
}

void AsyncThumbnailCache::pumpQueue() {
    const size_t max_jobs = std::max<size_t>(1, cfg_.max_concurrent_jobs);
    while (active_jobs_ < max_jobs && !pending_queue_.empty()) {
        ThumbnailRequest req = std::move(pending_queue_.back()); // LIFO: pop newest visible request first
        pending_queue_.pop_back();
        pending_keys_.erase(req.key);

        if (entries_.contains(req.key) || failed_.contains(req.key) || in_flight_.contains(req.key)) {
            continue;
        }

        in_flight_.insert(req.key);
        ++active_jobs_;

        const uint64_t gen = generation_;
        const auto provider = provider_;
        const auto disk = disk_cache_;
        const auto alive = alive_;

        ctx_.taskPool().submitTask(
            TaskPriority::Normal,
            "DecodeThumbnail",
            [this, alive, gen, req, provider, disk](const CancellationToken& tok, auto) {
                ThumbnailDecodeResult res{};
                if (!tok.isCancelled() && alive->load(std::memory_order_acquire)) {
                    if (disk) {
                        if (auto hit = disk->lookup(req.key); hit && hit->valid()) {
                            res.image = std::move(*hit);
                            res.source = ThumbnailSource::DiskCache;
                        }
                    }
                    if (!res.ok() && provider) {
                        res = provider->decode(req, tok);
                        if (res.ok() && disk && res.source == ThumbnailSource::Decoded) {
                            disk->store(req.key, res.image);
                        }
                    }
                }
                if (alive->load(std::memory_order_acquire)) {
                    std::lock_guard lock(ready_mutex_);
                    ready_queue_.push_back({gen, req, std::move(res)});
                }
            },
            [this, alive]() {
                if (!alive->load(std::memory_order_acquire)) return;
                if (active_jobs_ > 0) --active_jobs_;
                scheduleUploadDrain();
                pumpQueue();
            });
    }
}

void AsyncThumbnailCache::flushUploads() {
    auto* renderer = ctx_.renderer();
    const size_t budget = std::max<size_t>(1, cfg_.max_uploads_per_tick);
    size_t uploaded = 0;
    bool more_remaining = false;

    while (uploaded < budget) {
        ReadyDecode item;
        {
            std::lock_guard lock(ready_mutex_);
            if (ready_queue_.empty()) break;
            item = std::move(ready_queue_.front());
            ready_queue_.pop_front();
            more_remaining = !ready_queue_.empty();
        }

        if (item.generation != generation_) {
            continue;
        }
        in_flight_.erase(item.req.key);

        if (!renderer || !item.result.ok()) {
            failed_.insert(item.req.key);
            continue;
        }

        const auto& img = item.result.image;
        const TextureHandle tex = renderer->createTextureRgba8(
            img.width, img.height,
            std::span<const uint8_t>(img.rgba.data(), img.rgba.size()));
        if (tex == 0) {
            failed_.insert(item.req.key);
            continue;
        }

        const size_t bytes = img.byteSize();
        const Vec2I px_size{img.width, img.height};
        if (auto old = entries_.find(item.req.key); old != entries_.end()) {
            if (old->second.texture != 0) renderer->destroyTexture(old->second.texture);
            vram_bytes_used_ = (vram_bytes_used_ >= old->second.byte_size)
                ? (vram_bytes_used_ - old->second.byte_size)
                : 0;
            entries_.erase(old);
        }

        entries_[item.req.key] = LruEntry{tex, px_size, bytes, ++clock_, item.req.user_id};
        vram_bytes_used_ += bytes;
        evictIfNeeded();

        notifyGridsTexture(item.req.key, item.req.user_id, tex, px_size);
        onThumbnailReady.emit(item.req.user_id, item.req.key, tex, px_size);
        ++uploaded;
    }

    if (more_remaining) {
        scheduleUploadDrain();
    }
    pumpQueue();
}

} // namespace gauderio::ui
