#include "guik/core/task_pool.hpp"

#include <algorithm>

namespace gauderio::ui {

namespace {
constexpr size_t kMaxCompletedSnapshots = 64;
}

TaskPool::TaskPool(MainThreadExecutor& main_executor, size_t worker_count)
    : main_executor_(main_executor) {
    const size_t n = (worker_count > 0)
                         ? worker_count
                         : std::max<size_t>(2, std::min<size_t>(4, std::thread::hardware_concurrency()));
    workers_.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        workers_.emplace_back([this]() { workerLoop(); });
    }
}

TaskPool::~TaskPool() {
    shutdown();
}

void TaskPool::shutdown() {
    {
        std::lock_guard lk(mutex_);
        if (stopping_) return;
        stopping_ = true;
        if (alive_) alive_->store(false, std::memory_order_release);
    }
    cv_.notify_all();
    for (auto& t : workers_) {
        if (t.joinable()) t.join();
    }
    workers_.clear();
}

TaskHandle TaskPool::submitTask(
    TaskPriority priority,
    std::string name,
    std::function<void(const CancellationToken&, std::function<void(TaskProgress)>)> work,
    std::function<void()> on_complete_main_thread) {
    CancellationToken token;
    uint64_t id = 0;
    {
        std::lock_guard lk(mutex_);
        id = ++next_id_;
        active_count_->fetch_add(1, std::memory_order_acq_rel);
        snapshot_index_[id] = snapshots_.size();
        snapshots_.push_back(TaskSnapshot{id, name, priority, 0.0f, "Queued", false, false});
        pending_.push(QueuedTask{id, priority, id, std::move(name), token, std::move(work),
                                 std::move(on_complete_main_thread)});
    }
    cv_.notify_one();
    return TaskHandle{id, token};
}

std::vector<TaskSnapshot> TaskPool::activeTasks() const {
    std::lock_guard lk(mutex_);
    return snapshots_;
}

float TaskPool::aggregateProgress() const {
    std::lock_guard lk(mutex_);
    if (snapshots_.empty()) return 1.0f;
    float sum = 0.0f;
    size_t count = 0;
    for (const auto& s : snapshots_) {
        if (!s.completed) {
            sum += std::clamp(s.progress, 0.0f, 1.0f);
            ++count;
        }
    }
    return (count == 0) ? 1.0f : (sum / static_cast<float>(count));
}

void TaskPool::workerLoop() {
    auto alive = alive_;
    for (;;) {
        QueuedTask task{};
        {
            std::unique_lock lk(mutex_);
            cv_.wait(lk, [&]() { return stopping_ || !pending_.empty(); });
            if (stopping_ && pending_.empty()) return;
            task = std::move(const_cast<QueuedTask&>(pending_.top()));
            pending_.pop();
        }

        auto report = [this, alive, id = task.id](TaskProgress prog) {
            TaskSnapshot snap{};
            {
                std::lock_guard lk(mutex_);
                if (!alive || !alive->load(std::memory_order_acquire)) return;
                if (auto it = snapshot_index_.find(id); it != snapshot_index_.end() && it->second < snapshots_.size()) {
                    auto& s = snapshots_[it->second];
                    s.progress = std::clamp(prog.fraction, 0.0f, 1.0f);
                    s.stage = prog.stage;
                    snap = s;
                } else {
                    return;
                }
            }
            main_executor_.post([this, alive, snap]() {
                if (!alive || !alive->load(std::memory_order_acquire)) return;
                onTaskUpdated.emit(snap);
            });
        };

        if (task.work && !task.token.isCancelled()) {
            task.work(task.token, report);
        }

        TaskSnapshot final_snap{};
        {
            std::lock_guard lk(mutex_);
            if (auto it = snapshot_index_.find(task.id); it != snapshot_index_.end() && it->second < snapshots_.size()) {
                auto& s = snapshots_[it->second];
                s.completed = true;
                s.cancelled = task.token.isCancelled();
                s.progress = s.cancelled ? s.progress : 1.0f;
                final_snap = s;
            }
            // Prune oldest completed snapshots to prevent unbounded growth.
            size_t completed_count = 0;
            for (const auto& s : snapshots_) {
                if (s.completed) ++completed_count;
            }
            if (completed_count > kMaxCompletedSnapshots) {
                size_t to_drop = completed_count - kMaxCompletedSnapshots;
                std::vector<TaskSnapshot> kept;
                kept.reserve(snapshots_.size() - to_drop);
                snapshot_index_.clear();
                for (auto& s : snapshots_) {
                    if (s.completed && to_drop > 0) {
                        --to_drop;
                        continue;
                    }
                    snapshot_index_[s.id] = kept.size();
                    kept.push_back(std::move(s));
                }
                snapshots_ = std::move(kept);
            }
        }

        auto on_done = std::move(task.on_complete);
        auto active_counter = active_count_;
        main_executor_.post([this, alive, final_snap, on_done = std::move(on_done),
                             active_counter = std::move(active_counter)]() {
            active_counter->fetch_sub(1, std::memory_order_acq_rel);
            if (!alive || !alive->load(std::memory_order_acquire)) return;
            onTaskUpdated.emit(final_snap);
            if (on_done) on_done();
        });
    }
}

} // namespace gauderio::ui
