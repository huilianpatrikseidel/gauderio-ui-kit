#include "guik/widgets/overlays/update_dialog.hpp"

#include "guik/core/application.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/platform/platform_info.hpp"
#include "overlays_internal.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

namespace {

std::string_view trimView(std::string_view s) noexcept {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

/// Strips lightweight Markdown inline syntax (`**bold**`, `` `code` ``, `[label](url)`) for clean UI prose.
std::string stripInlineMarkdown(std::string_view in) {
    std::string out;
    out.reserve(in.size());
    size_t i = 0;
    while (i < in.size()) {
        if (in[i] == '[') {
            const size_t close_br = in.find(']', i + 1);
            if (close_br != std::string_view::npos && close_br + 1 < in.size() && in[close_br + 1] == '(') {
                const size_t close_par = in.find(')', close_br + 2);
                if (close_par != std::string_view::npos) {
                    out.append(in.substr(i + 1, close_br - (i + 1)));
                    i = close_par + 1;
                    continue;
                }
            }
        }
        if (i + 1 < in.size() && ((in[i] == '*' && in[i + 1] == '*') || (in[i] == '_' && in[i + 1] == '_'))) {
            const char marker = in[i];
            const size_t end = in.find(std::string(2, marker), i + 2);
            if (end != std::string_view::npos && end > i + 2) {
                out.append(in.substr(i + 2, end - (i + 2)));
                i = end + 2;
                continue;
            }
        }
        if (in[i] == '`') {
            const size_t end = in.find('`', i + 1);
            if (end != std::string_view::npos && end > i + 1) {
                out.append(in.substr(i + 1, end - (i + 1)));
                i = end + 1;
                continue;
            }
        }
        out.push_back(in[i]);
        ++i;
    }
    return out;
}

} // namespace

std::vector<ChangelogBlock> UpdateDialog::parseChangelogBlocks(std::string_view markdown) {
    std::vector<ChangelogBlock> blocks;
    bool in_fence = false;
    size_t pos = 0;
    while (pos <= markdown.size()) {
        const size_t nl = markdown.find('\n', pos);
        std::string_view line = (nl == std::string_view::npos)
            ? markdown.substr(pos)
            : markdown.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);

        const std::string_view trimmed = trimView(line);
        if (trimmed.rfind("```", 0) == 0) {
            in_fence = !in_fence;
        } else if (!trimmed.empty()) {
            if (in_fence) {
                blocks.push_back({ChangelogBlockKind::CodeLine, std::string(trimmed)});
            } else if (trimmed.front() == '#') {
                size_t hashes = 0;
                while (hashes < trimmed.size() && hashes < 6 && trimmed[hashes] == '#') ++hashes;
                std::string_view title = trimView(trimmed.substr(hashes));
                if (!title.empty()) {
                    blocks.push_back({ChangelogBlockKind::Heading, stripInlineMarkdown(title)});
                }
            } else if (trimmed.size() >= 2 &&
                       (trimmed[0] == '-' || trimmed[0] == '*' || trimmed[0] == '+') &&
                       std::isspace(static_cast<unsigned char>(trimmed[1]))) {
                std::string_view item = trimView(trimmed.substr(2));
                if (!item.empty()) {
                    blocks.push_back({ChangelogBlockKind::Bullet, stripInlineMarkdown(item)});
                }
            } else if (trimmed.rfind("flatpak update", 0) == 0) {
                blocks.push_back({ChangelogBlockKind::CodeLine, std::string(trimmed)});
            } else {
                blocks.push_back({ChangelogBlockKind::Paragraph, stripInlineMarkdown(trimmed)});
            }
        }

        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }
    return blocks;
}

UpdateDialog::UpdateDialog(std::shared_ptr<UpdateManager> manager, ApplicationContext* ctx)
    : Overlay(ctx), manager_(std::move(manager)) {
    animate_open_close_ = true;
    open_anim_ms_ = 175.0f;
    close_anim_ms_ = 135.0f;

    if (manager_) {
        auto weak = weakSelf();
        std::weak_ptr<UpdateManager> mgr_weak = manager_;
        {
            auto id = manager_->onStateChanged.connect([weak](UpdateState) {
                if (auto* self = static_cast<UpdateDialog*>(weak.get())) {
                    self->copied_cmd_ = false;
                    self->dragging_scroll_ = false;
                    self->scroll_y_ = 0.0f;
                    self->markVisualDirty();
                }
            });
            connections_.emplace_back([mgr_weak, id]() {
                if (auto m = mgr_weak.lock()) m->onStateChanged.disconnect(id);
            });
        }
        {
            auto id = manager_->onDownloadProgress.connect([weak](uint64_t, uint64_t) {
                if (auto* self = static_cast<UpdateDialog*>(weak.get())) {
                    self->markVisualDirty();
                }
            });
            connections_.emplace_back([mgr_weak, id]() {
                if (auto m = mgr_weak.lock()) m->onDownloadProgress.disconnect(id);
            });
        }
    }
}

UpdateDialog::~UpdateDialog() {
    connections_.clear();
}

void UpdateDialog::setLabels(UpdateDialogLabels labels) {
    labels_ = std::move(labels);
    markVisualDirty();
}

void UpdateDialog::open() {
    hovered_btn_ = -1;
    copied_cmd_ = false;
    dragging_scroll_ = false;
    scroll_y_ = 0.0f;
    Overlay::open();
}

RectF UpdateDialog::cardRect() const noexcept {
    const float max_w = std::max(360.0f, bounds_.w - 40.0f);
    const float max_h = std::max(260.0f, bounds_.h - 40.0f);
    const float cw = std::min(540.0f, max_w);
    const UpdateState st = manager_ ? manager_->state() : UpdateState::Idle;
    const float target_h = (st == UpdateState::Available || st == UpdateState::Downloading ||
                            st == UpdateState::Verifying || st == UpdateState::Installing)
        ? 442.0f
        : 248.0f;
    const float ch = std::min(target_h, max_h);
    const float y = clampModalYBelowTitleBar(this, bounds_, ch, bounds_.y + (bounds_.h - ch) * 0.5f);
    return {bounds_.x + (bounds_.w - cw) * 0.5f, y, cw, ch};
}

RectF UpdateDialog::changelogHeaderRect(RectF card) const noexcept {
    return {card.x + 24.0f, card.y + 138.0f, std::max(120.0f, card.w - 48.0f), 22.0f};
}

RectF UpdateDialog::changelogViewportRect(RectF card) const noexcept {
    return {card.x + 24.0f, card.y + 164.0f, std::max(120.0f, card.w - 48.0f),
            std::max(64.0f, card.h - 238.0f)};
}

RectF UpdateDialog::releaseNotesLinkRect(RectF card, const ThemeTokens& theme) const {
    if (!manager_ || !manager_->latestManifest() || manager_->latestManifest()->release_notes_url.empty()) {
        return {};
    }
    const RectF hdr = changelogHeaderRect(card);
    const std::string text = (labels_.btn_release_notes.empty() ? std::string("Release Notes") : labels_.btn_release_notes) + " \xE2\x86\x97";
    const float w = std::min(hdr.w * 0.55f,
                             measureLayoutTextWidth(ctx_, text, FontFamilyKind::UiSans, 12.0f,
                                                    theme.typography.weight_medium) + 6.0f);
    return {hdr.right() - w, hdr.y, w, hdr.h};
}

RectF UpdateDialog::scrollbarThumbRect(RectF vp, float content_h) const noexcept {
    if (content_h <= vp.h + 1.0f || vp.h <= 24.0f) return {};
    const float track_h = std::max(1.0f, vp.h - 12.0f);
    const float thumb_h = std::clamp((vp.h / content_h) * track_h, 24.0f, track_h);
    const float max_scroll = std::max(1.0f, content_h - vp.h);
    const float t = std::clamp(scroll_y_ / max_scroll, 0.0f, 1.0f);
    return {vp.right() - 8.0f, vp.y + 6.0f + t * (track_h - thumb_h), 4.0f, thumb_h};
}

RectF UpdateDialog::primaryBtnRect(RectF card) const noexcept {
    return {card.right() - 166.0f, card.bottom() - 48.0f, 144.0f, 32.0f};
}

RectF UpdateDialog::secondaryBtnRect(RectF card) const noexcept {
    return {card.right() - 278.0f, card.bottom() - 48.0f, 102.0f, 32.0f};
}

RectF UpdateDialog::tertiaryBtnRect(RectF card) const noexcept {
    return {card.x + 22.0f, card.bottom() - 48.0f, 118.0f, 32.0f};
}

std::string UpdateDialog::formatBytes(uint64_t bytes) const {
    if (bytes == 0) return {};
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1);
    if (bytes < 1024u * 1024u) {
        oss << (static_cast<double>(bytes) / 1024.0) << " KiB";
    } else {
        oss << (static_cast<double>(bytes) / (1024.0 * 1024.0)) << " MiB";
    }
    return oss.str();
}

std::vector<ChangelogBlock> UpdateDialog::buildDisplayedBlocks() const {
    std::vector<ChangelogBlock> blocks;
    if (!manager_ || !manager_->latestManifest()) return blocks;

    if (manager_->isFlatpakUpdateFlow()) {
        if (!labels_.flatpak_hint.empty()) {
            blocks.push_back({ChangelogBlockKind::Paragraph, labels_.flatpak_hint});
        }
        blocks.push_back({ChangelogBlockKind::CodeLine, manager_->flatpakUpdateCommand()});
    }

    const std::string locale = ctx_ ? ctx_->i18n().locale() : std::string("en-US");
    const std::string notes = manager_->latestManifest()->changelogForLocale(locale);
    auto parsed = parseChangelogBlocks(notes);
    blocks.insert(blocks.end(), std::make_move_iterator(parsed.begin()),
                  std::make_move_iterator(parsed.end()));
    return blocks;
}

float UpdateDialog::measureBlocksHeight(const std::vector<ChangelogBlock>& blocks,
                                        RectF vp,
                                        const ThemeTokens& theme) const {
    if (blocks.empty()) return 0.0f;
    const float text_w = std::max(60.0f, vp.w - 30.0f);
    float y = 10.0f;
    for (size_t i = 0; i < blocks.size(); ++i) {
        const auto& blk = blocks[i];
        switch (blk.kind) {
            case ChangelogBlockKind::Heading: {
                if (i > 0) y += 8.0f;
                const auto lines = wrapTextLines(ctx_, blk.text, text_w, true,
                                                 FontFamilyKind::UiSans, 12.0f,
                                                 theme.typography.weight_semibold);
                y += std::max<size_t>(1u, lines.size()) * 17.5f + 4.0f;
                break;
            }
            case ChangelogBlockKind::Bullet: {
                const auto lines = wrapTextLines(ctx_, blk.text, std::max(40.0f, text_w - 14.0f), true,
                                                 FontFamilyKind::UiSans, 12.5f,
                                                 theme.typography.weight_regular);
                y += std::max<size_t>(1u, lines.size()) * 18.0f + 4.0f;
                break;
            }
            case ChangelogBlockKind::CodeLine: {
                y += 28.0f;
                break;
            }
            case ChangelogBlockKind::Paragraph: {
                const auto lines = wrapTextLines(ctx_, blk.text, text_w, true,
                                                 FontFamilyKind::UiSans, 12.5f,
                                                 theme.typography.weight_regular);
                y += std::max<size_t>(1u, lines.size()) * 18.0f + 5.0f;
                break;
            }
        }
    }
    return y + 8.0f;
}

void UpdateDialog::onKeyEvent(KeyEvent& ev) {
    if (!open_ || !ev.pressed) return;
    if (ev.scancode == SDL_SCANCODE_ESCAPE) {
        if (manager_ && manager_->isBusy()) {
            manager_->cancelActiveTask();
        } else {
            close();
        }
        ev.consume();
    }
}

void UpdateDialog::onWheelEvent(WheelEvent& ev) {
    if (!open_) return;
    const RectF card = cardRect();
    const RectF vp = changelogViewportRect(card);
    if (vp.contains(ev.pos)) {
        const float max_scroll = std::max(0.0f, content_h_cache_ - vp.h);
        if (max_scroll > 0.5f) {
            scroll_y_ = std::clamp(scroll_y_ - ev.scroll_delta.y * 32.0f, 0.0f, max_scroll);
            markVisualDirty();
        }
    }
    ev.consume();
}

void UpdateDialog::onPointerEvent(PointerEvent& ev) {
    if (!open_ || !manager_) return;
    const RectF card = cardRect();
    const RectF vp = changelogViewportRect(card);
    const RectF thumb_r = scrollbarThumbRect(vp, content_h_cache_);
    const UpdateState st = manager_->state();
    const bool flatpak = manager_->isFlatpakUpdateFlow();
    const bool show_changelog = (st == UpdateState::Available || st == UpdateState::Downloading ||
                                 st == UpdateState::Verifying || st == UpdateState::Installing);

    const bool has_primary = (st == UpdateState::Available || st == UpdateState::UpToDate ||
                              st == UpdateState::Error || st == UpdateState::Idle ||
                              st == UpdateState::Downloading);
    const bool has_secondary = (st == UpdateState::Available || st == UpdateState::Checking);
    const bool has_tertiary = (st == UpdateState::Available);

    const RectF r0 = has_primary ? primaryBtnRect(card) : RectF{};
    const RectF r1 = has_secondary ? secondaryBtnRect(card) : RectF{};
    const RectF r2 = has_tertiary ? tertiaryBtnRect(card) : RectF{};
    const ThemeTokens fallback_theme{};
    const ThemeTokens& theme = ctx_ ? ctx_->tokens() : fallback_theme;
    const RectF r_link = show_changelog ? releaseNotesLinkRect(card, theme) : RectF{};
    const RectF scroll_strip = (show_changelog && !thumb_r.empty())
        ? RectF{vp.right() - 14.0f, vp.y, 14.0f, vp.h}
        : RectF{};

    if (ev.kind == PointerEventKind::Move) {
        if (dragging_scroll_) {
            const float max_scroll = std::max(1.0f, content_h_cache_ - vp.h);
            const float track_avail = std::max(1.0f, vp.h - 12.0f - thumb_r.h);
            const float dy = ev.pos.y - drag_start_y_;
            scroll_y_ = std::clamp(drag_start_scroll_ + (dy / track_avail) * max_scroll, 0.0f, max_scroll);
            markVisualDirty();
            ev.consume();
            return;
        }
        int h = -1;
        if (!r0.empty() && r0.contains(ev.pos)) h = 0;
        else if (!r1.empty() && r1.contains(ev.pos)) h = 1;
        else if (!r2.empty() && r2.contains(ev.pos)) h = 2;
        else if (!r_link.empty() && r_link.contains(ev.pos)) h = 3;
        else if (!scroll_strip.empty() && scroll_strip.contains(ev.pos)) h = 4;
        if (hovered_btn_ != h) {
            hovered_btn_ = h;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Leave) {
        if (hovered_btn_ != -1) {
            hovered_btn_ = -1;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left) {
        if (dragging_scroll_) {
            dragging_scroll_ = false;
            markVisualDirty();
            ev.consume();
            return;
        }
    }
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (!card.contains(ev.pos) && close_on_backdrop_ && !manager_->isBusy()) {
            close();
            ev.consume();
            return;
        }
        if (!scroll_strip.empty() && scroll_strip.contains(ev.pos)) {
            dragging_scroll_ = true;
            drag_start_y_ = ev.pos.y;
            drag_start_scroll_ = scroll_y_;
            markVisualDirty();
            ev.consume();
            return;
        }
        if (!r_link.empty() && r_link.contains(ev.pos)) {
            if (manager_->latestManifest() && !manager_->latestManifest()->release_notes_url.empty()) {
                Platform::openUrl(manager_->latestManifest()->release_notes_url);
            }
            ev.consume();
            return;
        }
        if (!r0.empty() && r0.contains(ev.pos)) {
            if (st == UpdateState::Available) {
                manager_->startDownloadAndInstall();
            } else if (st == UpdateState::Downloading) {
                manager_->cancelActiveTask();
            } else {
                close();
            }
            ev.consume();
            return;
        }
        if (!r1.empty() && r1.contains(ev.pos)) {
            if (manager_->isBusy()) {
                manager_->cancelActiveTask();
            } else {
                close();
            }
            ev.consume();
            return;
        }
        if (!r2.empty() && r2.contains(ev.pos)) {
            if (flatpak) {
                const std::string cmd = manager_->flatpakUpdateCommand();
                SDL_SetClipboardText(cmd.c_str());
                copied_cmd_ = true;
                markVisualDirty();
            } else {
                manager_->skipAvailableVersion();
                close();
            }
            ev.consume();
            return;
        }
        ev.consume();
    }
}

void UpdateDialog::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_ && anim_progress_ <= 0.01f) return;
    if (!manager_) return;
    const float p = effectiveOpacity();
    drawModalBackdrop(dl, theme, p);

    RectF card = cardRect();
    card.y += (1.0f - p) * (open_ ? 10.0f : 8.0f);
    const CornerRadii radii = CornerRadii::all(theme.radius.card);
    auto fade = [p](Color c) { return c.withAlpha(c.a * p); };

    dl.drawShadow(card, radii, theme.elevation.lg_blur, {0.0f, theme.elevation.lg_offset_y * p},
                  fade(theme.elevation.shadow_color));
    dl.drawRoundedRect(card, radii, fade(theme.color.bg.surface), fade(theme.color.border.accent_subtle), 1.0f);

    const UpdateState st = manager_->state();
    std::string heading = labels_.title;
    if (st == UpdateState::Checking) heading = labels_.checking_title;
    else if (st == UpdateState::UpToDate) heading = labels_.up_to_date_title;
    else if (st == UpdateState::Error) heading = labels_.error_title;

    dl.drawText({card.x + 24.0f, card.y + 20.0f, card.w - 48.0f, 26.0f}, heading,
                fade(theme.color.text.primary), 17.5f, FontFamilyKind::UiSans,
                theme.typography.weight_semibold, TextAlignH::Left, TextAlignV::Middle);

    if (st == UpdateState::Checking) {
        const RectF bar_bg{card.x + 24.0f, card.y + 108.0f, card.w - 48.0f, 6.0f};
        dl.drawRoundedRect(bar_bg, 3.0f, fade(theme.color.bg.surface_subtle));
        dl.drawRoundedRect({bar_bg.x + bar_bg.w * 0.25f, bar_bg.y, bar_bg.w * 0.45f, 6.0f}, 3.0f,
                           fade(theme.color.accent.primary));
        drawModalActionButton(dl, theme, secondaryBtnRect(card), labels_.btn_cancel, false, hovered_btn_ == 1, p);
        return;
    }

    if (st == UpdateState::UpToDate || st == UpdateState::Error || st == UpdateState::Idle) {
        const std::string body = (st == UpdateState::Error)
            ? (manager_->lastError().empty() ? labels_.error_title : manager_->lastError())
            : (labels_.up_to_date_body + " (v" + manager_->config().current_version + ")");
        const auto lines = wrapTextLines(ctx_, body, card.w - 48.0f, true,
                                         FontFamilyKind::UiSans, 13.0f, theme.typography.weight_regular);
        float ty = card.y + 68.0f;
        for (const auto& ln : lines) {
            dl.drawText({card.x + 24.0f, ty, card.w - 48.0f, 19.0f}, ln,
                        fade(st == UpdateState::Error ? theme.color.status.danger : theme.color.text.secondary),
                        13.0f, FontFamilyKind::UiSans, theme.typography.weight_regular,
                        TextAlignH::Left, TextAlignV::Top);
            ty += 19.0f;
        }
        drawModalActionButton(dl, theme, primaryBtnRect(card), labels_.btn_close, true, hovered_btn_ == 0, p);
        return;
    }

    // Available / Downloading / Verifying / Installing
    const auto& cfg = manager_->config();
    const auto& man = manager_->latestManifest();
    const std::string newVer = man ? man->version : "";
    const std::string dateStr = (man && !man->release_date.empty()) ? (" (" + man->release_date + ")") : "";

    dl.drawText({card.x + 24.0f, card.y + 48.0f, card.w - 48.0f, 20.0f},
                labels_.available_subtitle, fade(theme.color.text.secondary),
                12.5f, FontFamilyKind::UiSans, theme.typography.weight_regular,
                TextAlignH::Left, TextAlignV::Middle);

    const RectF ver_box{card.x + 24.0f, card.y + 76.0f, card.w - 48.0f, 52.0f};
    dl.drawRoundedRect(ver_box, theme.radius.sm, fade(theme.color.bg.surface_subtle),
                       fade(theme.color.border.subtle), 1.0f);
    dl.drawText({ver_box.x + 14.0f, ver_box.y + 6.0f, 140.0f, 18.0f}, labels_.current_version_label,
                fade(theme.color.text.muted), 11.5f);
    dl.drawText({ver_box.x + 160.0f, ver_box.y + 6.0f, ver_box.w - 174.0f, 18.0f},
                "v" + cfg.current_version, fade(theme.color.text.secondary),
                12.0f, FontFamilyKind::DisplayMono);
    dl.drawText({ver_box.x + 14.0f, ver_box.y + 27.0f, 140.0f, 18.0f}, labels_.new_version_label,
                fade(theme.color.text.secondary), 11.5f);
    dl.drawText({ver_box.x + 160.0f, ver_box.y + 27.0f, ver_box.w - 174.0f, 18.0f},
                "v" + newVer + dateStr, fade(theme.color.accent.text_on_surface),
                12.5f, FontFamilyKind::DisplayMono, theme.typography.weight_semibold);

    // Changelog header strip ("What's new" + clickable GitHub Release Notes link)
    const RectF hdr = changelogHeaderRect(card);
    const RectF link_r = releaseNotesLinkRect(card, theme);
    const float label_w = link_r.empty() ? hdr.w : std::max(60.0f, hdr.w - link_r.w - 12.0f);
    dl.drawText({hdr.x, hdr.y, label_w, hdr.h},
                labels_.whats_new_label.empty() ? std::string("What’s new") : labels_.whats_new_label,
                fade(theme.color.text.secondary), 12.0f, FontFamilyKind::UiSans,
                theme.typography.weight_semibold, TextAlignH::Left, TextAlignV::Middle);
    if (!link_r.empty()) {
        const std::string link_txt =
            (labels_.btn_release_notes.empty() ? std::string("Release Notes") : labels_.btn_release_notes) + " \xE2\x86\x97";
        const Color link_col = (hovered_btn_ == 3)
            ? theme.color.accent.primary
            : theme.color.accent.text_on_surface;
        dl.drawText(link_r, link_txt, fade(link_col), 12.0f, FontFamilyKind::UiSans,
                    theme.typography.weight_medium, TextAlignH::Right, TextAlignV::Middle);
        if (hovered_btn_ == 3) {
            dl.drawLine({link_r.x + 4.0f, link_r.bottom() - 2.0f},
                        {link_r.right(), link_r.bottom() - 2.0f}, 1.0f, fade(link_col));
        }
    }

    // Formatted, scrollable changelog viewport
    const RectF vp = changelogViewportRect(card);
    dl.drawRoundedRect(vp, theme.radius.sm, fade(theme.color.bg.surface_subtle),
                       fade(theme.color.border.subtle), 1.0f);

    const auto blocks = buildDisplayedBlocks();
    content_h_cache_ = measureBlocksHeight(blocks, vp, theme);
    const float max_scroll = std::max(0.0f, content_h_cache_ - vp.h);
    const float eff_scroll = std::clamp(scroll_y_, 0.0f, max_scroll);
    const float text_w = std::max(60.0f, vp.w - 30.0f);

    if (!blocks.empty()) {
        dl.pushClip(vp.inset(Insets{1.0f, 1.0f, 1.0f, 1.0f}));
        float ly = vp.y + 10.0f - eff_scroll;
        for (size_t i = 0; i < blocks.size(); ++i) {
            const auto& blk = blocks[i];
            switch (blk.kind) {
                case ChangelogBlockKind::Heading: {
                    if (i > 0) ly += 8.0f;
                    const auto lines = wrapTextLines(ctx_, blk.text, text_w, true,
                                                     FontFamilyKind::UiSans, 12.0f,
                                                     theme.typography.weight_semibold);
                    for (const auto& ln : lines) {
                        if (ly + 17.5f >= vp.y && ly <= vp.bottom()) {
                            dl.drawText({vp.x + 12.0f, ly, text_w, 17.5f}, ln,
                                        fade(theme.color.accent.text_on_surface), 12.0f,
                                        FontFamilyKind::UiSans, theme.typography.weight_semibold,
                                        TextAlignH::Left, TextAlignV::Top);
                        }
                        ly += 17.5f;
                    }
                    ly += 4.0f;
                    break;
                }
                case ChangelogBlockKind::Bullet: {
                    const float bullet_w = std::max(40.0f, text_w - 14.0f);
                    const auto lines = wrapTextLines(ctx_, blk.text, bullet_w, true,
                                                     FontFamilyKind::UiSans, 12.5f,
                                                     theme.typography.weight_regular);
                    if (ly + 12.0f >= vp.y && ly <= vp.bottom()) {
                        dl.drawRoundedRect({vp.x + 14.0f, ly + 6.5f, 4.5f, 4.5f}, 2.25f,
                                           fade(theme.color.accent.primary));
                    }
                    for (const auto& ln : lines) {
                        if (ly + 18.0f >= vp.y && ly <= vp.bottom()) {
                            dl.drawText({vp.x + 26.0f, ly, bullet_w, 18.0f}, ln,
                                        fade(theme.color.text.primary), 12.5f,
                                        FontFamilyKind::UiSans, theme.typography.weight_regular,
                                        TextAlignH::Left, TextAlignV::Top);
                        }
                        ly += 18.0f;
                    }
                    ly += 4.0f;
                    break;
                }
                case ChangelogBlockKind::CodeLine: {
                    if (ly + 24.0f >= vp.y && ly <= vp.bottom()) {
                        const RectF code_box{vp.x + 12.0f, ly, text_w, 24.0f};
                        dl.drawRoundedRect(code_box, theme.radius.xs,
                                           fade(theme.color.bg.surface_elevated),
                                           fade(theme.color.border.subtle), 1.0f);
                        dl.drawText({code_box.x + 8.0f, code_box.y, std::max(20.0f, code_box.w - 16.0f), code_box.h},
                                    blk.text, fade(theme.color.text.primary), 11.5f,
                                    FontFamilyKind::DisplayMono, theme.typography.weight_regular,
                                    TextAlignH::Left, TextAlignV::Middle);
                    }
                    ly += 28.0f;
                    break;
                }
                case ChangelogBlockKind::Paragraph: {
                    const auto lines = wrapTextLines(ctx_, blk.text, text_w, true,
                                                     FontFamilyKind::UiSans, 12.5f,
                                                     theme.typography.weight_regular);
                    for (const auto& ln : lines) {
                        if (ly + 18.0f >= vp.y && ly <= vp.bottom()) {
                            dl.drawText({vp.x + 12.0f, ly, text_w, 18.0f}, ln,
                                        fade(theme.color.text.secondary), 12.5f,
                                        FontFamilyKind::UiSans, theme.typography.weight_regular,
                                        TextAlignH::Left, TextAlignV::Top);
                        }
                        ly += 18.0f;
                    }
                    ly += 5.0f;
                    break;
                }
            }
        }
        dl.popClip();
    }

    const RectF thumb_r = scrollbarThumbRect(vp, content_h_cache_);
    if (!thumb_r.empty()) {
        dl.drawRoundedRect(thumb_r, thumb_r.w * 0.5f,
                           fade((dragging_scroll_ || hovered_btn_ == 4)
                                    ? theme.color.accent.primary
                                    : theme.color.border.def.withAlpha(0.65f)));
    }

    if (st == UpdateState::Downloading || st == UpdateState::Verifying || st == UpdateState::Installing) {
        std::string status = labels_.downloading_label;
        float prog = manager_->downloadProgress01();
        if (st == UpdateState::Downloading && manager_->bytesDownloaded() > 0) {
            status += " " + formatBytes(manager_->bytesDownloaded());
            if (manager_->bytesTotal() > 0) {
                status += " / " + formatBytes(manager_->bytesTotal());
            }
        } else if (st == UpdateState::Verifying) {
            status = labels_.verifying_label;
            prog = 1.0f;
        } else if (st == UpdateState::Installing) {
            status = labels_.installing_label;
            prog = 1.0f;
        }
        dl.drawText({card.x + 24.0f, card.bottom() - 66.0f, card.w - 48.0f, 16.0f},
                    status, fade(theme.color.text.secondary), 11.5f);
        const RectF track{card.x + 24.0f, card.bottom() - 42.0f,
                          st == UpdateState::Downloading ? std::max(80.0f, card.w - 160.0f) : (card.w - 48.0f), 6.0f};
        dl.drawRoundedRect(track, 3.0f, fade(theme.color.bg.surface_subtle));
        dl.drawRoundedRect({track.x, track.y, track.w * std::clamp(prog, 0.02f, 1.0f), 6.0f}, 3.0f,
                           fade(theme.color.accent.primary));
        if (st == UpdateState::Downloading) {
            drawModalActionButton(dl, theme, primaryBtnRect(card), labels_.btn_cancel, false, hovered_btn_ == 0, p);
        }
    } else {
        const bool flatpak = manager_->isFlatpakUpdateFlow();
        drawModalActionButton(dl, theme, tertiaryBtnRect(card),
                              flatpak ? (copied_cmd_ ? labels_.btn_copied : labels_.btn_copy_cmd)
                                      : labels_.btn_skip,
                              false, hovered_btn_ == 2, p);
        drawModalActionButton(dl, theme, secondaryBtnRect(card), labels_.btn_later, false, hovered_btn_ == 1, p);
        drawModalActionButton(dl, theme, primaryBtnRect(card),
                              flatpak ? labels_.btn_open_flathub : labels_.btn_download_install,
                              true, hovered_btn_ == 0, p);
    }
}

} // namespace gauderio::ui
