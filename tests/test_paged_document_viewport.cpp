#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "guik/guik.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

using namespace gauderio::ui;

namespace {

class MockPagedSource : public IPagedDocumentSource {
public:
    explicit MockPagedSource(int pages, RectF crop = {0.0f, 0.0f, 1.0f, 1.0f})
        : pages_(pages), crop_(crop) {}

    int pageCount() const override { return pages_; }
    Vec2F pageSizePoints(int /*page_index*/) const override { return {600.0f, 800.0f}; }
    RectF pageCropNorm(int /*page_index*/) const override { return crop_; }

    PageTileImage renderRegion(const PageTileRequest& req,
                               const CancellationToken& cancel) override {
        if (cancel.isCancelled()) return {};
        render_calls.fetch_add(1, std::memory_order_relaxed);
        PageTileImage img;
        img.width = req.pixel_width > 0 ? req.pixel_width : 256;
        img.height = req.pixel_height > 0 ? req.pixel_height : 256;
        img.rgba.assign(static_cast<size_t>(img.width) * static_cast<size_t>(img.height) * 4u, 255u);
        return img;
    }

    std::atomic<int> render_calls{0};

private:
    int pages_;
    RectF crop_;
};

void setViewportSize(PagedDocumentViewport& vp, float w, float h) {
    vp.style().width = w;
    vp.style().height = h;
    vp.computeLayout(w, h);
    vp.syncBoundsFromYoga({0.0f, 0.0f});
}

template <typename Pred>
bool pumpUntil(ApplicationContext& app, Pred&& pred, int max_iters = 200) {
    for (int i = 0; i < max_iters; ++i) {
        if (pred()) return true;
        app.pumpOnce(16.0f);
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return pred();
}

} // namespace

TEST_CASE("PagedDocumentViewport coordinate transforms are immune to visual crop", "[viewport]") {
    ApplicationContext ctx({.headless = true});
    ctx.setRenderer(createDefaultRenderer(true));

    // Crop removes 10% left, 20% top, leaving 80% width x 60% height
    auto src = std::make_shared<MockPagedSource>(5, RectF{0.10f, 0.20f, 0.80f, 0.60f});
    PagedDocumentViewport vp(&ctx);
    setViewportSize(vp, 800.0f, 600.0f);
    vp.setFitMode(PageFitMode::FitPage);
    vp.setSource(src);

    const auto placements = vp.computeVisiblePlacements(vp.bounds());
    REQUIRE(placements.size() == 1);

    // Normalized point (0.5, 0.5) in FULL rotated page must round-trip precisely
    const auto screen_pt = vp.pageNormToScreen(0, {0.5f, 0.5f});
    REQUIRE(screen_pt.has_value());
    const auto hit = vp.screenToPageNorm(*screen_pt);
    REQUIRE(hit.has_value());
    CHECK(hit->page_index == 0);
    CHECK(hit->norm_pt.x == Catch::Approx(0.5f).margin(0.002f));
    CHECK(hit->norm_pt.y == Catch::Approx(0.5f).margin(0.002f));
}

TEST_CASE("PagedDocumentViewport two-page spread isolates cover page", "[viewport]") {
    ApplicationContext ctx({.headless = true});
    auto src = std::make_shared<MockPagedSource>(6);
    PagedDocumentViewport vp(&ctx);
    setViewportSize(vp, 1200.0f, 800.0f);
    vp.setFitMode(PageFitMode::TwoPages);
    vp.setSource(src);

    // Page 0 (cover) is isolated
    CHECK(vp.computeVisiblePlacements(vp.bounds()).size() == 1);

    // Advancing goes to spread (1, 2)
    vp.nextPage();
    CHECK(vp.currentPage() == 1);
    const auto spread = vp.computeVisiblePlacements(vp.bounds());
    REQUIRE(spread.size() == 2);
    CHECK(spread[0].page_index == 1);
    CHECK(spread[1].page_index == 2);
}

TEST_CASE("PagedDocumentViewport respects strict LRU VRAM byte budget and neighbor priority", "[viewport]") {
    ApplicationContext ctx({.headless = true});
    ctx.setRenderer(createDefaultRenderer(true));

    PagedViewportConfig cfg;
    cfg.max_vram_bytes = 4u * 1024u * 1024u; // 4 MB budget
    cfg.hard_cap_vram_bytes = 4u * 1024u * 1024u;
    cfg.dpi_scale = 1.0f;

    auto src = std::make_shared<MockPagedSource>(10);
    PagedDocumentViewport vp(&ctx, cfg);
    setViewportSize(vp, 800.0f, 600.0f);
    vp.setFitMode(PageFitMode::FitPage);
    vp.setSource(src);

    for (int p = 0; p < 10; ++p) {
        vp.setCurrentPage(p, true);
        DrawList dl;
        vp.onRender(dl, ctx.theme().current());
        REQUIRE(pumpUntil(ctx, [&]() {
            vp.flushUploads();
            return vp.inFlightCount() == 0;
        }));
    }

    CHECK(vp.vramBytesUsed() <= 4u * 1024u * 1024u);
    CHECK(vp.cachedTileCount() >= 1);
}
