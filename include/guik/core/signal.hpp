#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace gauderio::ui {

using ConnectionId = uint64_t;

/// Re-entrancy-safe, FIFO, main-thread Signal<Args...>.
/// Disconnecting or adding slots during emit() is completely safe.
template <typename... Args>
class Signal {
public:
    using SlotFn = std::function<void(Args...)>;

    Signal() = default;
    ~Signal() {
        if (lifetime_) {
            *lifetime_ = false;
        }
    }
    Signal(const Signal&) = delete;
    Signal& operator=(const Signal&) = delete;

    Signal(Signal&& other) noexcept
        : slots_(std::move(other.slots_)),
          next_id_(std::exchange(other.next_id_, 0)),
          emit_depth_(0),
          dirty_(std::exchange(other.dirty_, false)),
          lifetime_(std::make_shared<bool>(true)) {
        if (other.lifetime_) {
            *other.lifetime_ = false;
        }
        other.lifetime_ = std::make_shared<bool>(true);
        other.emit_depth_ = 0;
        if (dirty_) {
            compact();
        }
    }

    Signal& operator=(Signal&& other) noexcept {
        if (this != &other) {
            if (lifetime_) {
                *lifetime_ = false;
            }
            lifetime_ = std::make_shared<bool>(true);
            slots_ = std::move(other.slots_);
            next_id_ = std::exchange(other.next_id_, 0);
            emit_depth_ = 0;
            dirty_ = std::exchange(other.dirty_, false);
            if (other.lifetime_) {
                *other.lifetime_ = false;
            }
            other.lifetime_ = std::make_shared<bool>(true);
            other.emit_depth_ = 0;
            if (dirty_) {
                compact();
            }
        }
        return *this;
    }

    ConnectionId connect(SlotFn fn) {
        const ConnectionId id = ++next_id_;
        slots_.push_back(Slot{id, std::move(fn), true});
        return id;
    }

    void disconnect(ConnectionId id) {
        for (auto& s : slots_) {
            if (s.id == id) {
                s.alive = false;
                dirty_ = true;
                break;
            }
        }
        if (emit_depth_ == 0 && dirty_) {
            compact();
        }
    }

    void disconnectAll() {
        for (auto& s : slots_) {
            s.alive = false;
        }
        dirty_ = true;
        if (emit_depth_ == 0) {
            slots_.clear();
            dirty_ = false;
        }
    }

    void emit(Args... args) {
        if (slots_.empty()) return;
        auto life = lifetime_;
        if (!life || !*life) return;
        ++emit_depth_;
        // Iterate by index up to current count so newly connected slots during emit
        // don't invalidate iterators or cause infinite loops.
        const size_t count = slots_.size();
        for (size_t i = 0; i < count; ++i) {
            if (slots_[i].alive && slots_[i].fn) {
                auto fn_copy = slots_[i].fn;
                fn_copy(args...);
                if (!*life) return;
            }
        }
        if (!*life) return;
        --emit_depth_;
        if (emit_depth_ == 0 && dirty_) {
            compact();
        }
    }

    void operator()(Args... args) { emit(std::forward<Args>(args)...); }

    [[nodiscard]] size_t slotCount() const noexcept {
        size_t n = 0;
        for (const auto& s : slots_) {
            if (s.alive) ++n;
        }
        return n;
    }

private:
    struct Slot {
        ConnectionId id{0};
        SlotFn fn;
        bool alive{true};
    };

    void compact() {
        slots_.erase(std::remove_if(slots_.begin(), slots_.end(),
                                    [](const Slot& s) { return !s.alive; }),
                     slots_.end());
        dirty_ = false;
    }

    std::vector<Slot> slots_;
    ConnectionId next_id_{0};
    uint32_t emit_depth_{0};
    bool dirty_{false};
    std::shared_ptr<bool> lifetime_{std::make_shared<bool>(true)};
};

/// RAII scoped connection guard that automatically disconnects on destruction.
class ScopedConnection {
public:
    ScopedConnection() = default;
    explicit ScopedConnection(std::function<void()> disconnector)
        : disconnect_fn_(std::move(disconnector)) {}

    ~ScopedConnection() { reset(); }

    ScopedConnection(const ScopedConnection&) = delete;
    ScopedConnection& operator=(const ScopedConnection&) = delete;

    ScopedConnection(ScopedConnection&& o) noexcept
        : disconnect_fn_(std::exchange(o.disconnect_fn_, nullptr)) {}

    ScopedConnection& operator=(ScopedConnection&& o) noexcept {
        if (this != &o) {
            reset();
            disconnect_fn_ = std::exchange(o.disconnect_fn_, nullptr);
        }
        return *this;
    }

    void reset() {
        if (disconnect_fn_) {
            auto fn = std::exchange(disconnect_fn_, nullptr);
            fn();
        }
    }

private:
    std::function<void()> disconnect_fn_;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
