#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "guik/core/signal.hpp"

namespace gauderio::ui {

enum class TaskPriority : uint8_t {
    High = 0,   // Visible ImageViewport tiles, viewport thumbnails
    Normal = 1, // WaveformPeakData pyramid, 100k DataTable sort/filter
    Low = 2     // Background batch jobs queued by consuming app
};

class CancellationToken {
public:
    CancellationToken() : flag_(std::make_shared<std::atomic<bool>>(false)) {}
    explicit CancellationToken(std::shared_ptr<std::atomic<bool>> f) : flag_(std::move(f)) {}

    [[nodiscard]] bool isCancelled() const noexcept {
        return flag_ && flag_->load(std::memory_order_acquire);
    }

    void cancel() noexcept {
        if (flag_) flag_->store(true, std::memory_order_release);
    }

private:
    std::shared_ptr<std::atomic<bool>> flag_;
};

struct TaskProgress {
    float fraction{0.0f}; // [0.0..1.0]
    std::string stage;
};

struct TaskSnapshot {
    uint64_t id{0};
    std::string name;
    TaskPriority priority{TaskPriority::Normal};
    float progress{0.0f};
    std::string stage;
    bool completed{false};
    bool cancelled{false};
};

class TaskHandle {
public:
    TaskHandle() = default;
    TaskHandle(uint64_t id, CancellationToken token) : id_(id), token_(std::move(token)) {}

    [[nodiscard]] uint64_t id() const noexcept { return id_; }
    void cancel() noexcept { token_.cancel(); }
    [[nodiscard]] bool isCancelled() const noexcept { return token_.isCancelled(); }

private:
    uint64_t id_{0};
    CancellationToken token_;
};

/// Thread-safe MPSC queue that posts UI callbacks back to the Main Thread with coalesced wakeup.
class MainThreadExecutor {
public:
    void setWakeupCallback(std::function<void()> cb) {
        std::lock_guard lk(mutex_);
        wakeup_cb_ = std::move(cb);
    }

    void post(std::function<void()> fn) {
        std::function<void()> wake;
        {
            std::lock_guard lk(mutex_);
            queue_.push_back(std::move(fn));
            if (!wakeup_pending_.exchange(true, std::memory_order_acq_rel)) {
                wake = wakeup_cb_;
            }
        }
        if (wake) wake();
    }

    /// Drains all pending callbacks on the Main Thread. Returns count executed.
    size_t drain() {
        std::vector<std::function<void()>> batch;
        {
            std::lock_guard lk(mutex_);
            batch.swap(queue_);
            wakeup_pending_.store(false, std::memory_order_release);
        }
        for (auto& fn : batch) {
            if (fn) fn();
        }
        return batch.size();
    }

    [[nodiscard]] bool hasPending() const {
        std::lock_guard lk(mutex_);
        return !queue_.empty();
    }

private:
    mutable std::mutex mutex_;
    std::vector<std::function<void()>> queue_;
    std::function<void()> wakeup_cb_;
    std::atomic<bool> wakeup_pending_{false};
};

/// Priority worker pool integrated with MainThreadExecutor & TaskQueuePanel.
class TaskPool {
public:
    explicit TaskPool(MainThreadExecutor& main_executor, size_t worker_count = 0);
    ~TaskPool();

    TaskPool(const TaskPool&) = delete;
    TaskPool& operator=(const TaskPool&) = delete;

    TaskHandle submitTask(
        TaskPriority priority,
        std::string name,
        std::function<void(const CancellationToken&, std::function<void(TaskProgress)>)> work,
        std::function<void()> on_complete_main_thread = {});

    [[nodiscard]] std::vector<TaskSnapshot> activeTasks() const;
    [[nodiscard]] bool hasActiveTasks() const noexcept {
        return active_count_->load(std::memory_order_acquire) > 0;
    }
    [[nodiscard]] float aggregateProgress() const;

    void shutdown();

    Signal<const TaskSnapshot&> onTaskUpdated;

private:
    struct QueuedTask {
        uint64_t id{0};
        TaskPriority priority{TaskPriority::Normal};
        uint64_t seq{0};
        std::string name;
        CancellationToken token;
        std::function<void(const CancellationToken&, std::function<void(TaskProgress)>)> work;
        std::function<void()> on_complete;

        bool operator<(const QueuedTask& o) const noexcept {
            if (priority != o.priority) {
                return static_cast<uint8_t>(priority) > static_cast<uint8_t>(o.priority);
            }
            return seq > o.seq;
        }
    };

    void workerLoop();

    MainThreadExecutor& main_executor_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::priority_queue<QueuedTask> pending_;
    std::vector<TaskSnapshot> snapshots_;
    std::unordered_map<uint64_t, size_t> snapshot_index_;
    std::vector<std::thread> workers_;
    std::shared_ptr<std::atomic<size_t>> active_count_{std::make_shared<std::atomic<size_t>>(0)};
    std::shared_ptr<std::atomic<bool>> alive_{std::make_shared<std::atomic<bool>>(true)};
    uint64_t next_id_{0};
    bool stopping_{false};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
