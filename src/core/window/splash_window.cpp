#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/splash_card.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/core/window/window_components.hpp"
#include "guik_embedded_assets.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

// ============================================================================
// SplashWindow (Lowered Labels, Borderless Version, GPU Procedural Accent Shader!)
// ============================================================================
SplashWindow::SplashWindow(ApplicationContext* ctx, const SplashWindowDesc& desc)
    : Window(ctx, WindowDesc{
          .title = desc.app_name,
          .size = desc.size,
          .min_size = desc.size,
          .chrome_mode = WindowChromeMode::FramelessNoChrome,
          .resizable = false,
          .transparent = desc.transparent_bg,
          .always_on_top = true,
          .headless_offscreen = desc.headless_offscreen,
      }),
      splash_desc_(desc),
      owner_thread_id_(std::this_thread::get_id()),
      alive_token_(std::make_shared<std::atomic<bool>>(true)) {
    if (splash_desc_.module_tag.has_value()) {
        module_tag_ = *splash_desc_.module_tag;
    }
    if (!splash_desc_.initial_status.empty()) {
        status_text_ = splash_desc_.initial_status;
    } else if (ctx_) {
        status_text_ = ctx_->i18n().translate("guik.splash.loading", "Initializing...");
    } else {
        status_text_ = "Initializing...";
    }
}

SplashWindow::~SplashWindow() {
    if (alive_token_) {
        alive_token_->store(false, std::memory_order_release);
    }
    if (ctx_ && fade_anim_id_ != 0) {
        ctx_->animations().cancel(fade_anim_id_);
        fade_anim_id_ = 0;
    }
}

void SplashWindow::applyProgress(float fraction_0_to_1, std::string status_text, std::string module_tag) {
    progress_ = std::clamp(fraction_0_to_1, 0.0f, 1.0f);
    status_text_ = std::move(status_text);
    if (!module_tag.empty()) module_tag_ = std::move(module_tag);
    requestRepaint();
}

void SplashWindow::setModuleTag(std::string module_tag) {
    if (!ctx_ || std::this_thread::get_id() == owner_thread_id_) {
        module_tag_ = std::move(module_tag);
        requestRepaint();
        return;
    }
    auto alive = alive_token_;
    ctx_->post([this, alive, mod = std::move(module_tag)]() mutable {
        if (!alive || !alive->load(std::memory_order_acquire)) return;
        module_tag_ = std::move(mod);
        requestRepaint();
    });
}

void SplashWindow::postProgress(float fraction_0_to_1, std::string status_text, std::string module_tag) {
    const float clamped = std::clamp(fraction_0_to_1, 0.0f, 1.0f);
    if (ctx_) {
        auto alive = alive_token_;
        ctx_->post([this, alive, clamped, st = std::move(status_text), mod = std::move(module_tag)]() mutable {
            if (!alive || !alive->load(std::memory_order_acquire)) return;
            applyProgress(clamped, std::move(st), std::move(mod));
        });
    } else {
        applyProgress(clamped, std::move(status_text), std::move(module_tag));
    }
}

void SplashWindow::setError(std::string error_msg) {
    if (!ctx_ || std::this_thread::get_id() == owner_thread_id_) {
        error_state_ = true;
        status_text_ = std::move(error_msg);
        requestRepaint();
        return;
    }
    auto alive = alive_token_;
    ctx_->post([this, alive, msg = std::move(error_msg)]() mutable {
        if (!alive || !alive->load(std::memory_order_acquire)) return;
        error_state_ = true;
        status_text_ = std::move(msg);
        requestRepaint();
    });
}

void SplashWindow::requestClose() {
    onCancelRequested.emit();
    Window::requestClose();
}

void SplashWindow::forceClose() {
    if (ctx_ && fade_anim_id_ != 0) {
        ctx_->animations().cancel(fade_anim_id_);
        fade_anim_id_ = 0;
    }
    fading_out_ = false;
    Window::forceClose();
}

void SplashWindow::finishAndClose(bool fade_out) {
    if (!open_) return;
    if (fading_out_) {
        if (fade_out) return;
        if (ctx_ && fade_anim_id_ != 0) {
            ctx_->animations().cancel(fade_anim_id_);
            fade_anim_id_ = 0;
        }
        fading_out_ = false;
    }

    const bool immediate = !fade_out || !ctx_ ||
                           splash_desc_.fade_out_duration_ms <= 0.0f || opacity_ <= 0.001f;
    if (immediate) {
        fading_out_ = false;
        setOpacity(0.0f);
        Window::forceClose();
        if (!finished_emitted_) {
            finished_emitted_ = true;
            auto alive = alive_token_;
            onFinished.emit();
            if (!alive || !alive->load(std::memory_order_acquire)) return;
        }
        return;
    }

    fading_out_ = true;
    auto alive = alive_token_;
    fade_anim_id_ = ctx_->animations().startTween(
        opacity_, 0.0f, splash_desc_.fade_out_duration_ms, Easing::EaseOutCubic,
        [this, alive](float v) {
            if (!alive || !alive->load(std::memory_order_acquire)) return;
            setOpacity(v);
        },
        [this, alive]() {
            if (!alive || !alive->load(std::memory_order_acquire)) return;
            fade_anim_id_ = 0;
            fading_out_ = false;
            setOpacity(0.0f);
            Window::forceClose();
            if (!finished_emitted_) {
                finished_emitted_ = true;
                onFinished.emit();
                if (!alive || !alive->load(std::memory_order_acquire)) return;
            }
        });
}

std::string SplashWindow::formattedModuleLabel() const {
    if (module_tag_.empty()) return {};
    std::string prefix;
    if (splash_desc_.module_prefix.has_value()) {
        prefix = *splash_desc_.module_prefix;
    } else if (ctx_) {
        prefix = ctx_->i18n().translate("guik.splash.module_prefix", "module: ");
    } else {
        prefix = "module: ";
    }
    return prefix + module_tag_;
}

void SplashWindow::tickAnimation(float dt_sec) {
    has_ticked_ = true;
    const float k = std::clamp(dt_sec * 10.0f, 0.0f, 1.0f);
    display_progress_ += (progress_ - display_progress_) * k;
    if (std::abs(progress_ - display_progress_) < 0.002f) display_progress_ = progress_;
    if (splash_desc_.backdrop_pattern != SplashBackdropPattern::None) {
        shader_time_sec_ += dt_sec * splash_desc_.backdrop_motion_speed;
        requestRepaint();
    } else if (std::abs(progress_ - display_progress_) >= 0.002f) {
        requestRepaint();
    }
}

FrameStats SplashWindow::renderFrame(IRenderer& renderer, const ThemeTokens& theme, bool /*debug*/) {
    draw_list_.clear();
    const Color clear_col = splash_desc_.transparent_bg ? Color::transparent() : theme.color.bg.canvas;
    if (!sdl_window_ && opacity_ <= 0.001f) {
        last_stats_ = renderer.renderFrame(surface_, draw_list_, clear_col, effectiveDpiScale());
        needs_repaint_ = false;
        return last_stats_;
    }

    const float alpha_scale = sdl_window_ ? 1.0f : opacity_;
    auto fade = [alpha_scale](Color c) { return c.withAlpha(c.a * alpha_scale); };

    const float w = static_cast<float>(logical_size_.x);
    const float h = static_cast<float>(logical_size_.y);
    const RectF card{0.0f, 0.0f, w, h};
    const float eff_rad = sdl_window_ ? std::min(theme.radius.card, 8.0f) : theme.radius.card;
    const CornerRadii radii = CornerRadii::all(eff_rad);
    const float band_h = 96.0f;
    const float band_y = h - band_h;

    drawSplashCardFrame(draw_list_, theme, card, radii, {
        .app_name = splash_desc_.app_name,
        .subtitle = splash_desc_.subtitle,
        .version_text = splash_desc_.version_text,
        .engine_tag = splash_desc_.engine_tag,
        .backdrop_pattern = splash_desc_.backdrop_pattern,
        .shader_time_sec = shader_time_sec_,
        .band_height = band_h,
        .alpha = alpha_scale,
        .opaque_card = false,
        .draw_shadow = false,
    });

    draw_list_.drawText({30.0f, band_y + 18.0f, w - 120.0f, 20.0f}, status_text_,
                        fade(error_state_ ? theme.color.status.danger : theme.color.text.primary),
                        12.5f, FontFamilyKind::UiSans, theme.typography.weight_medium,
                        TextAlignH::Left, TextAlignV::Middle);

    const float shown_prog = has_ticked_ ? display_progress_ : progress_;
    if (splash_desc_.show_percentage) {
        std::ostringstream pct;
        pct << static_cast<int>(std::round(shown_prog * 100.0f)) << "%";
        draw_list_.drawText({w - 90.0f, band_y + 18.0f, 60.0f, 20.0f}, pct.str(),
                            fade(theme.color.accent.text_on_surface), 12.0f, FontFamilyKind::DisplayMono,
                            theme.typography.weight_bold, TextAlignH::Right, TextAlignV::Middle);
    }

    if (splash_desc_.show_progress_bar) {
        const float bar_w = w - 60.0f;
        const RectF track{30.0f, band_y + 46.0f, bar_w, 5.0f};
        draw_list_.drawRoundedRect(track, 2.5f, fade(theme.color.border.subtle));
        draw_list_.drawRoundedRect({track.x, track.y, bar_w * shown_prog, track.h}, 2.5f,
                                   fade(error_state_ ? theme.color.status.danger : theme.color.accent.primary));
    }

    const std::string mod_label = formattedModuleLabel();
    if (!mod_label.empty()) {
        draw_list_.drawText({30.0f, band_y + 66.0f, w - 60.0f, 18.0f}, mod_label,
                            fade(theme.color.text.muted), 10.5f, FontFamilyKind::DisplayMono,
                            theme.typography.weight_regular, TextAlignH::Left, TextAlignV::Middle);
    }

    last_stats_ = renderer.renderFrame(surface_, draw_list_, clear_col, effectiveDpiScale());
    needs_repaint_ = false;
    return last_stats_;
}

} // namespace gauderio::ui
