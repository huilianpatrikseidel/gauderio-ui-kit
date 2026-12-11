#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

#include "guik/core/theme_tokens.hpp"

namespace gauderio::ui {

enum class Easing : uint8_t {
    Linear = 0,
    EaseOutCubic,
    EaseInOutCubic,
    EaseOutQuad,
    EaseOutExpo
};

[[nodiscard]] inline float evaluateEasing(Easing e, float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    switch (e) {
        case Easing::Linear: return t;
        case Easing::EaseOutCubic: {
            const float u = 1.0f - t;
            return 1.0f - u * u * u;
        }
        case Easing::EaseInOutCubic:
            return (t < 0.5f) ? (4.0f * t * t * t) : (1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) * 0.5f);
        case Easing::EaseOutQuad:
            return 1.0f - (1.0f - t) * (1.0f - t);
        case Easing::EaseOutExpo:
            return (t >= 1.0f) ? 1.0f : (1.0f - std::pow(2.0f, -10.0f * t));
    }
    return t;
}

/// Exact analytical spring solver for critically damped (zeta == 1), overdamped (zeta > 1),
/// and underdamped (zeta < 1) harmonic oscillators — guaranteed unconditionally stable at any dt!
struct SpringState {
    float value{0.0f};
    float velocity{0.0f};
    float target{0.0f};

    bool step(const SpringSpec& spec, float dt_sec, float epsilon = 0.0005f) noexcept {
        if (dt_sec <= 0.0f) return !isSettled(epsilon);
        const float omega = std::sqrt(spec.stiffness / std::max(0.0001f, spec.mass));
        const float zeta = spec.damping / (2.0f * std::sqrt(spec.stiffness * spec.mass));
        const float x0 = value - target;
        const float v0 = velocity;

        if (std::abs(zeta - 1.0f) < 1e-3f) {
            // Critically damped exact analytical solution: ZERO overshoot when v0 == 0!
            const float e = std::exp(-omega * dt_sec);
            const float c1 = x0;
            const float c2 = v0 + omega * x0;
            value = target + (c1 + c2 * dt_sec) * e;
            velocity = (c2 - omega * (c1 + c2 * dt_sec)) * e;
        } else if (zeta < 1.0f) {
            // Underdamped exact analytical solution (for opt-in spring_expressive)
            const float omega_d = omega * std::sqrt(1.0f - zeta * zeta);
            const float e = std::exp(-zeta * omega * dt_sec);
            const float c1 = x0;
            const float c2 = (v0 + zeta * omega * x0) / omega_d;
            const float cos_t = std::cos(omega_d * dt_sec);
            const float sin_t = std::sin(omega_d * dt_sec);
            value = target + e * (c1 * cos_t + c2 * sin_t);
            velocity = e * ((c2 * omega_d - c1 * zeta * omega) * cos_t -
                            (c1 * omega_d + c2 * zeta * omega) * sin_t);
        } else {
            // Overdamped exact analytical solution
            const float s = std::sqrt(zeta * zeta - 1.0f);
            const float r1 = -omega * (zeta - s);
            const float r2 = -omega * (zeta + s);
            const float c2 = (v0 - r1 * x0) / (r2 - r1);
            const float c1 = x0 - c2;
            const float e1 = std::exp(r1 * dt_sec);
            const float e2 = std::exp(r2 * dt_sec);
            value = target + c1 * e1 + c2 * e2;
            velocity = c1 * r1 * e1 + c2 * r2 * e2;
        }

        if (isSettled(epsilon)) {
            value = target;
            velocity = 0.0f;
            return false;
        }
        return true;
    }

    [[nodiscard]] bool isSettled(float epsilon = 0.0005f) const noexcept {
        return std::abs(value - target) < epsilon && std::abs(velocity) < epsilon;
    }
};

using AnimationId = uint64_t;

class AnimationEngine {
public:
    AnimationId startTween(float from, float to, float duration_ms, Easing easing,
                           std::function<void(float)> on_update,
                           std::function<void()> on_complete = {},
                           bool decorative = false) {
        if (reduced_motion_ || duration_ms <= 0.0f) {
            if (on_update) on_update(to);
            if (on_complete) on_complete();
            return 0;
        }
        const AnimationId id = ++next_id_;
        tweens_.push_back(TweenEntry{id, from, to, duration_ms, 0.0f, easing, decorative,
                                     std::move(on_update), std::move(on_complete), true});
        return id;
    }

    AnimationId startSpring(float from, float to, SpringSpec spec,
                            std::function<void(float)> on_update,
                            std::function<void()> on_complete = {}) {
        if (reduced_motion_) {
            if (on_update) on_update(to);
            if (on_complete) on_complete();
            return 0;
        }
        const AnimationId id = ++next_id_;
        springs_.push_back(SpringEntry{id, SpringState{from, 0.0f, to}, spec,
                                       std::move(on_update), std::move(on_complete), true});
        return id;
    }

    void cancel(AnimationId id) {
        for (auto& t : tweens_) if (t.id == id) t.alive = false;
        for (auto& s : springs_) if (s.id == id) s.alive = false;
    }

    void setReducedMotion(bool reduced) noexcept { reduced_motion_ = reduced; }
    void setDecorativeFpsCap(uint32_t fps) noexcept { decorative_fps_cap_ = std::max<uint32_t>(1, fps); }

    /// Advances active animations. Returns true if a visual frame should be rendered.
    bool tick(float dt_ms) {
        bool any_visual_change = false;
        decorative_accum_ms_ += dt_ms;
        const float dec_step_ms = 1000.0f / static_cast<float>(decorative_fps_cap_);
        const bool fire_decorative = decorative_accum_ms_ >= dec_step_ms;
        if (fire_decorative) {
            decorative_accum_ms_ = std::fmod(decorative_accum_ms_, dec_step_ms);
        }

        const size_t tween_count = tweens_.size();
        for (size_t i = 0; i < tween_count; ++i) {
            if (!tweens_[i].alive) continue;
            tweens_[i].elapsed_ms += dt_ms;
            if (tweens_[i].decorative && !fire_decorative && tweens_[i].elapsed_ms < tweens_[i].duration_ms) {
                continue;
            }
            const float u = std::clamp(tweens_[i].elapsed_ms / tweens_[i].duration_ms, 0.0f, 1.0f);
            const float val = tweens_[i].from + (tweens_[i].to - tweens_[i].from) * evaluateEasing(tweens_[i].easing, u);
            auto upd = tweens_[i].on_update;
            auto done = (u >= 1.0f) ? tweens_[i].on_complete : std::function<void()>{};
            if (u >= 1.0f) tweens_[i].alive = false;
            if (upd) upd(val);
            any_visual_change = true;
            if (done) done();
        }

        const float dt_sec = dt_ms * 0.001f;
        const size_t spring_count = springs_.size();
        for (size_t i = 0; i < spring_count; ++i) {
            if (!springs_[i].alive) continue;
            const bool running = springs_[i].state.step(springs_[i].spec, dt_sec);
            const float val = springs_[i].state.value;
            auto upd = springs_[i].on_update;
            auto done = (!running) ? springs_[i].on_complete : std::function<void()>{};
            if (!running) springs_[i].alive = false;
            if (upd) upd(val);
            any_visual_change = true;
            if (done) done();
        }

        tweens_.erase(std::remove_if(tweens_.begin(), tweens_.end(),
                                     [](const TweenEntry& e) { return !e.alive; }),
                      tweens_.end());
        springs_.erase(std::remove_if(springs_.begin(), springs_.end(),
                                      [](const SpringEntry& e) { return !e.alive; }),
                       springs_.end());
        return any_visual_change;
    }

    [[nodiscard]] bool hasActiveAnimations() const noexcept {
        return !tweens_.empty() || !springs_.empty();
    }

    [[nodiscard]] bool hasOnlyDecorativeAnimations() const noexcept {
        if (!springs_.empty()) return false;
        if (tweens_.empty()) return false;
        for (const auto& t : tweens_) {
            if (!t.decorative) return false;
        }
        return true;
    }

private:
    struct TweenEntry {
        AnimationId id{0};
        float from{0.0f};
        float to{1.0f};
        float duration_ms{150.0f};
        float elapsed_ms{0.0f};
        Easing easing{Easing::EaseOutCubic};
        bool decorative{false};
        std::function<void(float)> on_update;
        std::function<void()> on_complete;
        bool alive{true};
    };

    struct SpringEntry {
        AnimationId id{0};
        SpringState state{};
        SpringSpec spec{};
        std::function<void(float)> on_update;
        std::function<void()> on_complete;
        bool alive{true};
    };

    std::vector<TweenEntry> tweens_;
    std::vector<SpringEntry> springs_;
    AnimationId next_id_{0};
    bool reduced_motion_{false};
    uint32_t decorative_fps_cap_{30};
    float decorative_accum_ms_{0.0f};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
