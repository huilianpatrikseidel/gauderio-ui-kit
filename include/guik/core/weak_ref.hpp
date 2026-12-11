#pragma once

#include <cstdint>
#include <memory>
#include <unordered_map>

#include "guik/core/types.hpp"

namespace gauderio::ui {

class Widget;

/// Non-owning safe handle table owned by ApplicationContext (ZERO global singletons!).
/// Eliminates all raw dangling widget pointers across overlays, tooltips, anchors, and async tasks.
class WidgetRegistry {
public:
    WidgetId registerWidget(Widget* ptr) {
        const WidgetId id = ++next_id_;
        entries_[id] = ptr;
        return id;
    }

    void unregisterWidget(WidgetId id) noexcept {
        entries_.erase(id);
    }

    [[nodiscard]] Widget* resolve(WidgetId id) const noexcept {
        if (id == 0) return nullptr;
        auto it = entries_.find(id);
        return (it != entries_.end()) ? it->second : nullptr;
    }

    [[nodiscard]] size_t aliveCount() const noexcept { return entries_.size(); }

private:
    WidgetId next_id_{0};
    std::unordered_map<WidgetId, Widget*> entries_;
};

/// Type-safe non-owning weak reference to any Widget (or derived class).
/// Always returns nullptr cleanly after the referenced widget is destroyed.
template <typename T = Widget>
class WeakRef {
public:
    WeakRef() = default;
    WeakRef(std::weak_ptr<WidgetRegistry> registry, WidgetId id) noexcept
        : registry_(std::move(registry)), id_(id) {}

    [[nodiscard]] T* get() const noexcept {
        auto reg = registry_.lock();
        if (!reg || id_ == 0) return nullptr;
        Widget* base = reg->resolve(id_);
        if (!base) return nullptr;
        if constexpr (std::is_same_v<T, Widget>) {
            return base;
        } else {
            return dynamic_cast<T*>(base);
        }
    }

    [[nodiscard]] bool expired() const noexcept { return get() == nullptr; }
    [[nodiscard]] explicit operator bool() const noexcept { return !expired(); }
    [[nodiscard]] WidgetId id() const noexcept { return id_; }

    void reset() noexcept {
        registry_.reset();
        id_ = 0;
    }

    template <typename U>
    [[nodiscard]] WeakRef<U> cast() const noexcept {
        return WeakRef<U>(registry_, id_);
    }

private:
    std::weak_ptr<WidgetRegistry> registry_;
    WidgetId id_{0};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
