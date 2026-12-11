// Phase 0 — Spike 04: Lock-Free guik_realtime_sync + Armed-Poll 20 Hz -> 60 FPS -> Sleeping Wakeup
#include "guik/guik.hpp"
#include <atomic>
#include <iostream>
#include <thread>

int main() {
    auto meter = std::make_shared<guik::AtomicMeterData>();
    guik::LatestFrameMailbox<guik::SpectrumFrame<64>> mailbox;
    guik::SpscQueue<guik::UiCommand, 1024> cmd_queue;
    guik::TransportSnapshot transport;
    guik::ParamSyncStore params(32);

    // 1. Verify hybrid power state machine: Sleeping -> ArmedSilent -> ActiveVSync -> ArmedSilent -> Sleeping
    guik::ApplicationContext app({.headless = true});
    const bool s0 = (app.computePowerState() == guik::LoopPowerState::Sleeping);

    const uint64_t wid = app.registerRealtimeWatch([meter]() { return meter->isActiveAbove(-90.0f); });
    const bool s1 = (app.computePowerState() == guik::LoopPowerState::ArmedSilent);

    meter->publish(-6.5f, -12.0f);
    const bool s2 = (app.computePowerState() == guik::LoopPowerState::ActiveVSync);

    meter->silence();
    const bool s3 = (app.computePowerState() == guik::LoopPowerState::ArmedSilent);

    app.setRealtimeWatchArmed(wid, false);
    const bool s4 = (app.computePowerState() == guik::LoopPowerState::Sleeping);

    // 2. Concurrent producer/consumer lock-free stress test (50,000 messages)
    std::atomic<bool> done{false};
    uint64_t received_cmds = 0;
    uint64_t received_frames = 0;

    std::thread producer([&]() {
        for (uint32_t i = 0; i < 50000; ++i) {
            meter->publish(-20.0f + static_cast<float>(i % 20), -26.0f);
            auto& wf = mailbox.writeBuffer();
            wf.bin_count = 64;
            wf.magnitudes_db[0] = -10.0f - static_cast<float>(i % 30);
            mailbox.publish();
            while (!cmd_queue.tryPush(guik::UiCommand{guik::UiCommandType::NoteOn, 0, static_cast<uint8_t>(i & 127), 0, i, 0.8f, 0, 0})) {
                std::this_thread::yield();
            }
            if ((i & 255u) == 0) {
                transport.publish({static_cast<int64_t>(i) * 4, 124.0, 48000.0, 960, 4, 4, true, false, false, 12.0f, 0});
            }
        }
        done.store(true, std::memory_order_release);
    });

    while (!done.load(std::memory_order_acquire) || !cmd_queue.empty()) {
        guik::UiCommand c{};
        while (cmd_queue.tryPop(c)) ++received_cmds;
        if (mailbox.acquireLatest()) ++received_frames;
    }
    producer.join();

    // 3. Verify ParamSyncStore anti-feedback during gesture
    params.beginGesture(3);
    params.setFromUI(3, 0.75f);
    const bool ext_blocked = !params.setFromExternal(3, 0.20f);
    params.endGesture(3);
    const bool ext_allowed = params.setFromExternal(3, 0.42f);

    std::cout << "[Spike 04] PowerStates=" << (s0 && s1 && s2 && s3 && s4)
              << " Cmds=" << received_cmds << "/50000"
              << " MailboxFrames=" << received_frames
              << " AntiFeedbackOK=" << (ext_blocked && ext_allowed) << "\n";

    if (!(s0 && s1 && s2 && s3 && s4) || received_cmds != 50000 || !ext_blocked || !ext_allowed) {
        std::cerr << "[FAIL] Realtime sync spike failed!\n";
        return 1;
    }
    std::cout << "[PASS] Spike 04 Lock-Free Realtime Sync & Armed-Poll Wakeup validated.\n";
    return 0;
}
