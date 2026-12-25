#include <catch2/catch_all.hpp>

#include "guik/guik.hpp"
#include "guik/realtime_sync/transport_snapshot.hpp"
#include "guik_embedded_assets.hpp"

#include <SDL3/SDL_scancode.h>
#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

class CaptureConsumeWidget : public guik::Widget {
public:
    using guik::Widget::Widget;
    void onPointerEvent(guik::PointerEvent& ev) override {
        if (ev.phase == guik::EventPhase::Capture && ev.kind == guik::PointerEventKind::Up) {
            saw_capture_up = true;
            ev.consume();
        }
    }
    bool saw_capture_up{false};
};

class DestroyParentOnClick : public guik::Widget {
public:
    explicit DestroyParentOnClick(guik::ApplicationContext* ctx, guik::Widget* container)
        : guik::Widget(ctx), container_(container) {}
    void onPointerEvent(guik::PointerEvent& ev) override {
        if (ev.phase == guik::EventPhase::Target && ev.kind == guik::PointerEventKind::Down) {
            if (container_) container_->clearChildren();
        }
    }
    guik::Widget* container_{nullptr};
};

class TabConsumerWidget : public guik::Control {
public:
    using guik::Control::Control;
    void onKeyEvent(guik::KeyEvent& ev) override {
        if (ev.pressed && ev.scancode == SDL_SCANCODE_TAB) {
            saw_tab = true;
            ev.consume();
        }
    }
    bool saw_tab{false};
};

} // namespace

TEST_CASE("Audit: TransportSnapshot mailbox concurrent publish/read stays consistent", "[audit][realtime]") {
    guik::TransportSnapshot snap;
    std::atomic<bool> done{false};

    std::thread writer([&]() {
        for (uint64_t i = 1; i <= 5000; ++i) {
            guik::TransportState st{};
            st.bpm = 100.0 + static_cast<double>(i % 60);
            st.position_ppq = static_cast<int64_t>(i);
            st.playing = (i % 2 == 0);
            st.time_sig_num = 4;
            st.time_sig_den = 4;
            st.steady_time_ns = guik::TransportSnapshot::nowSteadyNs();
            snap.publish(st);
        }
        done.store(true, std::memory_order_release);
    });

    uint64_t reads = 0;
    while (!done.load(std::memory_order_acquire) || reads < 10) {
        const auto st = snap.read();
        CHECK(st.bpm >= 0.0);
        if (snap.generation() > 0 && st.steady_time_ns > 0) {
            CHECK(st.bpm >= 100.0);
            CHECK(st.bpm < 160.0);
            CHECK(st.time_sig_num == 4);
            CHECK(st.time_sig_den == 4);
        }
        ++reads;
    }
    writer.join();
    CHECK(snap.generation() > 0);
    const auto last = snap.read();
    CHECK(last.position_ppq == 5000);
}

TEST_CASE("Audit: EventRouter releases pointer capture safely and respects weak chains", "[audit][events]") {
    guik::ApplicationContext app({.headless = true});
    guik::FocusManager focus;
    guik::EventRouter router(focus);

    // 1. Capture consumed on Up still releases captured_ widget
    auto root = std::make_unique<CaptureConsumeWidget>(&app);
    root->setBoundsDirect({0, 0, 200, 200});
    auto* child = root->emplaceChild<guik::Widget>(&app);
    child->setBoundsDirect({10, 10, 80, 80});

    guik::PointerEvent down{};
    down.kind = guik::PointerEventKind::Down;
    down.button = guik::PointerButton::Left;
    down.pos = {20, 20};
    router.dispatchPointer(root.get(), down);
    REQUIRE(router.pointerCaptureWidget() == child);

    // Unrelated right-click Up must NOT break active left-button capture
    guik::PointerEvent right_up{};
    right_up.kind = guik::PointerEventKind::Up;
    right_up.button = guik::PointerButton::Right;
    right_up.pos = {20, 20};
    router.dispatchPointer(root.get(), right_up);
    CHECK(router.pointerCaptureWidget() == child);

    // Matching left Up consumed in Capture phase MUST release capture
    guik::PointerEvent left_up{};
    left_up.kind = guik::PointerEventKind::Up;
    left_up.button = guik::PointerButton::Left;
    left_up.pos = {20, 20};
    router.dispatchPointer(root.get(), left_up);
    CHECK(root->saw_capture_up);
    CHECK(router.pointerCaptureWidget() == nullptr);

    // 2. Self-destruction during Target phase must not crash Bubble phase
    auto host = std::make_unique<guik::Widget>(&app);
    host->setBoundsDirect({0, 0, 200, 200});
    auto* victim = host->emplaceChild<DestroyParentOnClick>(&app, host.get());
    victim->setBoundsDirect({0, 0, 100, 100});
    guik::PointerEvent kill_down{};
    kill_down.kind = guik::PointerEventKind::Down;
    kill_down.button = guik::PointerButton::Left;
    kill_down.pos = {10, 10};
    router.dispatchPointer(host.get(), kill_down);
    CHECK(host->children().empty());
    CHECK(router.pointerCaptureWidget() == nullptr);
}

TEST_CASE("Audit: ThumbnailGrid defers onVisibleRangeChanged safely outside onRender", "[audit][thumbnailgrid]") {
    guik::ApplicationContext app({.headless = true});
    auto grid = std::make_unique<guik::ThumbnailGrid>(&app);
    std::vector<guik::ThumbnailItem> items;
    for (uint64_t i = 1; i <= 40; ++i) {
        guik::ThumbnailItem it{};
        it.id = i;
        it.filename = "F" + std::to_string(i) + ".JPG";
        it.badge_text = "JPG";
        items.push_back(std::move(it));
    }
    grid->setItems(items);
    grid->setBoundsDirect({0, 0, 440, 260});

    int range_calls = 0;
    grid->onVisibleRangeChanged.connect([&](size_t, size_t) {
        ++range_calls;
        // Mutating items inside onVisibleRangeChanged must be completely safe (runs deferred outside onRender).
        guik::ThumbnailItem repl{};
        repl.id = 999;
        repl.filename = "REPLACED.JPG";
        repl.badge_text = "JPG";
        grid->setItems({std::move(repl)});
    });

    guik::DrawList dl;
    grid->onRender(dl, app.tokens());
    CHECK(range_calls == 0);
    app.pumpOnce(0.0f);
    CHECK(range_calls == 1);
    CHECK(grid->itemCount() == 1);
}

TEST_CASE("Audit: Dialog/MessageDialog honor close_on_escape_ and sheets consume inner clicks", "[audit][overlays]") {
    guik::ApplicationContext app({.headless = true});

    auto dlg = std::make_unique<guik::Dialog>("Test", &app);
    dlg->setBoundsDirect({0, 0, 800, 600});
    dlg->setCloseOnBackdrop(false);
    dlg->setCloseOnEscape(true);
    dlg->open();
    guik::KeyEvent esc{};
    esc.pressed = true;
    esc.scancode = SDL_SCANCODE_ESCAPE;
    dlg->onKeyEvent(esc);
    CHECK(esc.handled);
    CHECK_FALSE(dlg->isOpen());

    auto mdlg = std::make_unique<guik::MessageDialog>(&app);
    mdlg->setBoundsDirect({0, 0, 800, 600});
    mdlg->showMessage("Title", "Body", guik::MessageButtons::OkCancel);
    mdlg->setCloseOnBackdrop(true);
    mdlg->setCloseOnEscape(false);
    guik::KeyEvent esc2{};
    esc2.pressed = true;
    esc2.scancode = SDL_SCANCODE_ESCAPE;
    mdlg->onKeyEvent(esc2);
    CHECK(mdlg->isOpen());

    auto side = std::make_unique<guik::SideSheet>("Side", &app);
    side->setBoundsDirect({0, 0, 800, 600});
    side->setSheetWidth(300.0f);
    side->open();
    guik::PointerEvent inner_click{};
    inner_click.kind = guik::PointerEventKind::Down;
    inner_click.button = guik::PointerButton::Left;
    inner_click.pos = {700, 100}; // Inside right-anchored sheet
    side->onPointerEvent(inner_click);
    CHECK(inner_click.handled);
    CHECK(side->isOpen());

    auto bottom = std::make_unique<guik::BottomSheet>("Bottom", &app);
    bottom->setBoundsDirect({0, 0, 800, 600});
    bottom->setSheetHeight(200.0f);
    bottom->open();
    guik::PointerEvent b_click{};
    b_click.kind = guik::PointerEventKind::Down;
    b_click.button = guik::PointerButton::Left;
    b_click.pos = {400, 500}; // Inside bottom sheet
    bottom->onPointerEvent(b_click);
    CHECK(b_click.handled);
    CHECK(bottom->isOpen());
}

TEST_CASE("Audit: TreeView collapses child nodes and DatePicker validates EXIF dates strictly", "[audit][widgets]") {
    guik::ApplicationContext app({.headless = true});
    auto tree = std::make_unique<guik::TreeView>(&app);
    tree->setBoundsDirect({0, 0, 260, 200});
    tree->setNodes({
        {1, "Root", "", 0, true, true},
        {2, "Child A", "", 1, false, false},
        {3, "Child B", "", 1, false, false},
        {4, "Sibling", "", 0, false, false},
    });
    // Collapse Root by clicking its disclosure triangle
    guik::PointerEvent toggle{};
    toggle.kind = guik::PointerEventKind::Down;
    toggle.button = guik::PointerButton::Left;
    toggle.pos = {14, 10};
    tree->onPointerEvent(toggle);
    // Next visible row (index 1 at y=36) should now be Sibling (id 4), NOT Child A (id 2)!
    guik::PointerEvent click_row1{};
    click_row1.kind = guik::PointerEventKind::Down;
    click_row1.button = guik::PointerButton::Left;
    click_row1.pos = {60, 36};
    uint64_t sel_id = 0;
    tree->onSelectionChanged.connect([&](uint64_t id) { sel_id = id; });
    tree->onPointerEvent(click_row1);
    CHECK(sel_id == 4);

    CHECK(guik::DatePicker::validateExifDate("2024:02:29"));
    CHECK(guik::DatePicker::validateExifDate("2024:02:29 23:59:59"));
    CHECK_FALSE(guik::DatePicker::validateExifDate("2023:02:29"));
    CHECK_FALSE(guik::DatePicker::validateExifDate("2024:04:31"));
    CHECK_FALSE(guik::DatePicker::validateExifDate("2024:02:29 24:00:00"));
    CHECK_FALSE(guik::DatePicker::validateExifDate("2024:02:29extra"));
}

TEST_CASE("Audit: TextDocument enforces grapheme max_length_ and restores caret on undo", "[audit][text]") {
    guik::TextDocument doc(false);
    doc.setMaxLength(3);
    doc.insertUtf8("aé"); // 2 graphemes, 3 bytes
    CHECK(doc.text() == "aé");
    doc.insertUtf8("ç");  // 3 graphemes, 5 bytes — must succeed!
    CHECK(doc.text() == "aéç");
    doc.insertUtf8("x");  // 4 graphemes — must be rejected!
    CHECK(doc.text() == "aéç");

    doc.setMaxLength(0);
    doc.setText("abc", false);
    doc.setCaret(3);
    doc.deleteBackward();
    CHECK(doc.text() == "ab");
    REQUIRE(doc.undo());
    CHECK(doc.text() == "abc");
    CHECK(doc.caretByteOffset() == 3);
    CHECK_FALSE(doc.hasSelection());
}

TEST_CASE("Audit: VirtualKeyboard, DrumPadGrid, RoutingMatrix and WindowControls edge cases", "[audit][music][chrome]") {
    guik::ApplicationContext app({.headless = true});

    guik::VirtualKeyboard vk(48, 60, &app);
    int note_ons = 0;
    int note_offs = 0;
    vk.onNoteOn.connect([&](uint8_t, float) { ++note_ons; });
    vk.onNoteOff.connect([&](uint8_t) { ++note_offs; });
    guik::KeyEvent rep{};
    rep.pressed = true;
    rep.repeat = true;
    rep.scancode = SDL_SCANCODE_A;
    vk.onKeyEvent(rep);
    CHECK(note_ons == 0);
    vk.setNoteActive(60, 0.8f, true);
    CHECK(note_ons == 1);
    vk.onFocusChanged(false, false);
    CHECK(note_offs == 1);

    guik::DrumPadGrid pads(0, 0, &app);
    pads.setBoundsDirect({0, 0, 100, 100});
    guik::PointerEvent pe{};
    pe.kind = guik::PointerEventKind::Down;
    pe.button = guik::PointerButton::Left;
    pe.pos = {10, 10};
    pads.onPointerEvent(pe); // Must not divide by zero

    guik::RoutingMatrix rm(0, 0, &app);
    rm.setBoundsDirect({0, 0, 100, 100});
    rm.onPointerEvent(pe); // Must not divide by zero

    guik::WindowControls wc(&app);
    wc.setBoundsDirect({0, 0, 88, 44});
    wc.setShowMinimize(true);
    wc.setShowMaximize(false);
    CHECK(wc.minimizeButtonRect().w == Catch::Approx(44.0f));
    CHECK(wc.closeButtonRect().w == Catch::Approx(44.0f));
}

TEST_CASE("Audit: StringTable transparent lookup and embedded icon binary search", "[audit][perf]") {
    guik::StringTable st;
    st.setEntry("hello.world", "Olá");
    CHECK(st.translate("hello.world") == "Olá");
    CHECK(st.translate("missing.key", "Fallback") == "Fallback");

    for (const auto name : guik::embedded::embeddedIconNames()) {
        const auto svg = guik::embedded::findEmbeddedIconSvg(name);
        CHECK_FALSE(svg.empty());
    }
    CHECK(guik::embedded::findEmbeddedIconSvg("__nonexistent_icon_xyz__").empty());
}
