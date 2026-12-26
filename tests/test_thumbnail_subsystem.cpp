#include <catch2/catch_all.hpp>

#include "guik/guik.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

guik::RgbaImage makeSolidRgba(int32_t w, int32_t h, uint8_t r, uint8_t g, uint8_t b) {
    guik::RgbaImage img;
    img.width = w;
    img.height = h;
    img.rgba.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
    for (size_t i = 0; i < img.rgba.size(); i += 4) {
        img.rgba[i + 0] = r;
        img.rgba[i + 1] = g;
        img.rgba[i + 2] = b;
        img.rgba[i + 3] = 255u;
    }
    return img;
}

class FakeThumbProvider final : public guik::IThumbnailProvider {
public:
    explicit FakeThumbProvider(int32_t w = 32, int32_t h = 32) : w_(w), h_(h) {}

    guik::ThumbnailDecodeResult decode(const guik::ThumbnailRequest& req,
                                       const guik::CancellationToken& cancel) override {
        if (cancel.isCancelled()) return {};
        {
            std::lock_guard lock(mu_);
            decoded_order.push_back(req.key);
        }
        if (gate_enabled_.load()) {
            std::unique_lock lock(mu_);
            cv_.wait(lock, [&]() { return !gate_enabled_.load() || cancel.isCancelled(); });
        }
        guik::ThumbnailDecodeResult res{};
        res.image = makeSolidRgba(w_, h_, 40, 140, 220);
        res.source = guik::ThumbnailSource::Decoded;
        return res;
    }

    void setGate(bool open) {
        gate_enabled_.store(!open);
        cv_.notify_all();
    }

    std::vector<std::string> copyOrder() {
        std::lock_guard lock(mu_);
        return decoded_order;
    }

private:
    int32_t w_;
    int32_t h_;
    std::mutex mu_;
    std::condition_variable cv_;
    std::atomic<bool> gate_enabled_{false};
    std::vector<std::string> decoded_order;
};

class MemoryDiskCache final : public guik::IThumbnailDiskCache {
public:
    std::optional<guik::RgbaImage> lookup(std::string_view key) override {
        std::lock_guard lock(mu_);
        ++lookup_calls;
        if (const auto it = store_.find(std::string(key)); it != store_.end()) {
            ++hits;
            return it->second;
        }
        return std::nullopt;
    }
    void store(std::string_view key, const guik::RgbaImage& image) override {
        std::lock_guard lock(mu_);
        ++store_calls;
        store_[std::string(key)] = image;
    }

    std::mutex mu_;
    std::unordered_map<std::string, guik::RgbaImage> store_;
    int lookup_calls{0};
    int hits{0};
    int store_calls{0};
};

template <typename Pred>
bool pumpUntil(guik::ApplicationContext& app, Pred&& pred, int max_iters = 400) {
    for (int i = 0; i < max_iters; ++i) {
        if (pred()) return true;
        app.pumpOnce(16.0f);
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return pred();
}

} // namespace

TEST_CASE("Thumbnails: RgbaImage orientation and downscaling", "[thumbnails]") {
    auto img = makeSolidRgba(120, 60, 10, 20, 30);
    REQUIRE(img.valid());

    const auto rot = img.oriented(6);
    CHECK(rot.width == 60);
    CHECK(rot.height == 120);

    // >2x reduction (area averaging)
    const auto area = img.scaledToFit(40, 40);
    CHECK(area.width == 40);
    CHECK(area.height == 20);
    CHECK(area.rgba[0] == 10);
    CHECK(area.rgba[1] == 20);
    CHECK(area.rgba[2] == 30);

    // <2x reduction (bilinear)
    const auto bilin = img.scaledToFit(80, 80);
    CHECK(bilin.width == 80);
    CHECK(bilin.height == 40);

    // No upscale
    const auto same = img.scaledToFit(300, 300);
    CHECK(same.width == 120);
    CHECK(same.height == 60);

    // Missing / corrupt files fail safely
    CHECK_FALSE(guik::SystemThumbnailProvider::thumbnailForFile("Z:/definitely/missing_file_xyz.jpg", 256, 256).ok());
    CHECK(guik::SystemThumbnailProvider::canDecodeDirectly("photo.JPG"));
    CHECK(guik::SystemThumbnailProvider::canDecodeDirectly("scan.tiff"));
    CHECK_FALSE(guik::SystemThumbnailProvider::canDecodeDirectly("clip.mp4"));
}

TEST_CASE("Thumbnails: AsyncThumbnailCache HiDPI sizing and IThumbnailDiskCache hook", "[thumbnails]") {
    guik::ApplicationContext app({.headless = true});
    app.setRenderer(guik::createDefaultRenderer(true));
    guik::AsyncThumbnailCacheConfig cfg{};
    cfg.base_thumb_px = 256;
    cfg.max_vram_bytes = 4u * 1024u * 1024u;
    guik::AsyncThumbnailCache cache(app, cfg);

    CHECK(cache.targetThumbPx(164.0f, 196.0f, 1.0f) == 256);
    CHECK(cache.targetThumbPx(164.0f, 196.0f, 1.5f) == 384);
    CHECK(cache.targetThumbPx(164.0f, 196.0f, 2.0f) == 512);
    CHECK(cache.targetThumbPx(164.0f, 196.0f, 3.0f) == 512); // clamped

    auto prov = std::make_shared<FakeThumbProvider>(32, 32);
    auto disk = std::make_shared<MemoryDiskCache>();
    cache.setProvider(prov);
    cache.setDiskCache(disk);

    int ready_count = 0;
    cache.onThumbnailReady.connect([&](uint64_t, std::string_view, guik::TextureHandle tex, guik::Vec2I sz) {
        if (tex != 0 && sz.x == 32 && sz.y == 32) ++ready_count;
    });

    cache.request({"k1", "", 256, 256, 1, 0}, true);
    REQUIRE(pumpUntil(app, [&]() { return ready_count == 1; }));
    CHECK(disk->lookup_calls == 1);
    CHECK(disk->hits == 0);
    CHECK(disk->store_calls == 1);

    // Clear VRAM -> second request must hit IThumbnailDiskCache instead of provider
    cache.clear();
    cache.request({"k1", "", 256, 256, 1, 0}, true);
    REQUIRE(pumpUntil(app, [&]() { return ready_count == 2; }));
    CHECK(disk->hits == 1);
    CHECK(prov->copyOrder().size() == 1);
}

TEST_CASE("Thumbnails: AsyncThumbnailCache enforces VRAM byte budget and clears evicted grid textures", "[thumbnails]") {
    guik::ApplicationContext app({.headless = true});
    app.setRenderer(guik::createDefaultRenderer(true));
    // Each 32x32 RGBA8 texture = 4096 bytes. Cap at 8192 bytes -> max 2 textures retained!
    guik::AsyncThumbnailCacheConfig cfg{};
    cfg.max_vram_bytes = 2u * 32u * 32u * 4u;
    cfg.max_concurrent_jobs = 1;
    cfg.max_uploads_per_tick = 8;
    cfg.overscan_items = 0;

    guik::AsyncThumbnailCache cache(app, cfg);
    cache.setProvider(std::make_shared<FakeThumbProvider>(32, 32));

    auto grid = std::make_unique<guik::ThumbnailGrid>(&app);
    grid->setBoundsDirect({0, 0, 500, 100});
    grid->setCellSize(100.0f, 90.0f);
    std::vector<guik::ThumbnailItem> items;
    for (uint64_t i = 1; i <= 3; ++i) {
        guik::ThumbnailItem it{};
        it.id = i;
        it.filename = "P" + std::to_string(i);
        it.thumbnail_key = "k" + std::to_string(i);
        items.push_back(std::move(it));
    }
    grid->setItems(std::move(items));
    grid->setThumbnailCache(&cache);

    int evictions = 0;
    cache.onThumbnailEvicted.connect([&](std::string_view) { ++evictions; });

    REQUIRE(pumpUntil(app, [&]() { return evictions >= 1 && cache.vramBytesUsed() <= cfg.max_vram_bytes; }));
    CHECK(cache.entryCount() == 2);
    CHECK(cache.vramBytesUsed() == cfg.max_vram_bytes);
}

TEST_CASE("Thumbnails: AsyncThumbnailCache LIFO priority serves newest visible request first", "[thumbnails]") {
    guik::ApplicationContext app({.headless = true});
    app.setRenderer(guik::createDefaultRenderer(true));
    guik::AsyncThumbnailCacheConfig cfg{};
    cfg.max_concurrent_jobs = 1;
    guik::AsyncThumbnailCache cache(app, cfg);

    auto prov = std::make_shared<FakeThumbProvider>(16, 16);
    prov->setGate(false); // keep worker paused until we enqueue
    cache.setProvider(prov);

    // Pause before queueing
    cache.request({"first", "", 16, 16, 1, 0}, true);
    cache.request({"second", "", 16, 16, 2, 0}, true);
    cache.request({"third", "", 16, 16, 3, 0}, true);
    prov->setGate(true);

    REQUIRE(pumpUntil(app, [&]() { return cache.entryCount() == 3; }));
    const auto order = prov->copyOrder();
    REQUIRE(order.size() == 3);
    // `first` started immediately on enqueue; between queued `second` and `third`, LIFO runs `third` first!
    CHECK(order[0] == "first");
    CHECK(order[1] == "third");
    CHECK(order[2] == "second");
}
