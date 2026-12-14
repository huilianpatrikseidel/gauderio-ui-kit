#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "guik/core/window/window_components.hpp"
#include "guik/platform/update_manager.hpp"
#include "guik/widgets/overlays/overlay_widgets.hpp"

namespace gauderio::ui {

enum class ChangelogBlockKind : uint8_t {
    Heading = 0,
    Bullet,
    Paragraph,
    CodeLine
};

struct ChangelogBlock {
    ChangelogBlockKind kind{ChangelogBlockKind::Paragraph};
    std::string text;
};

struct UpdateDialogLabels {
    std::string title{"Software Update"};
    std::string checking_title{"Checking for Updates…"};
    std::string up_to_date_title{"You’re Up to Date"};
    std::string up_to_date_body{"You are already running the latest version."};
    std::string available_subtitle{"A new version is available."};
    std::string error_title{"Update Check Failed"};
    std::string current_version_label{"Current version"};
    std::string new_version_label{"New version"};
    std::string whats_new_label{"What’s new"};
    std::string btn_release_notes{"Release Notes"};
    std::string downloading_label{"Downloading update…"};
    std::string verifying_label{"Verifying SHA-256 signature…"};
    std::string installing_label{"Launching installer…"};
    std::string flatpak_hint{"Installed via Flatpak. Update via your software center or run:"};
    std::string btn_download_install{"Download & Install"};
    std::string btn_open_flathub{"Open Flathub"};
    std::string btn_copy_cmd{"Copy Command"};
    std::string btn_copied{"Copied"};
    std::string btn_skip{"Skip Version"};
    std::string btn_later{"Later"};
    std::string btn_cancel{"Cancel"};
    std::string btn_close{"Close"};
};

/// Modal dialog presenting UpdateManager status, formatted changelog, download progress, and install actions.
class UpdateDialog : public Overlay {
public:
    explicit UpdateDialog(std::shared_ptr<UpdateManager> manager, ApplicationContext* ctx = nullptr);
    ~UpdateDialog() override;

    void setLabels(UpdateDialogLabels labels);
    [[nodiscard]] const UpdateDialogLabels& labels() const noexcept { return labels_; }

    /// Parses lightweight Markdown / Keep-a-Changelog text into structured display blocks.
    [[nodiscard]] static std::vector<ChangelogBlock> parseChangelogBlocks(std::string_view markdown);

    void open() override;
    void onPointerEvent(PointerEvent& ev) override;
    void onWheelEvent(WheelEvent& ev) override;
    void onKeyEvent(KeyEvent& ev) override;
    void onRender(DrawList& dl, const ThemeTokens& theme) override;

private:
    [[nodiscard]] RectF cardRect() const noexcept;
    [[nodiscard]] RectF changelogHeaderRect(RectF card) const noexcept;
    [[nodiscard]] RectF changelogViewportRect(RectF card) const noexcept;
    [[nodiscard]] RectF releaseNotesLinkRect(RectF card, const ThemeTokens& theme) const;
    [[nodiscard]] RectF scrollbarThumbRect(RectF vp, float content_h) const noexcept;
    [[nodiscard]] RectF primaryBtnRect(RectF card) const noexcept;
    [[nodiscard]] RectF secondaryBtnRect(RectF card) const noexcept;
    [[nodiscard]] RectF tertiaryBtnRect(RectF card) const noexcept;
    [[nodiscard]] std::string formatBytes(uint64_t bytes) const;
    [[nodiscard]] std::vector<ChangelogBlock> buildDisplayedBlocks() const;
    [[nodiscard]] float measureBlocksHeight(const std::vector<ChangelogBlock>& blocks,
                                            RectF vp,
                                            const ThemeTokens& theme) const;

    std::shared_ptr<UpdateManager> manager_;
    UpdateDialogLabels labels_{};
    int hovered_btn_{-1}; // 0=primary, 1=secondary, 2=tertiary, 3=release_notes_link, 4=scrollbar
    float scroll_y_{0.0f};
    float content_h_cache_{0.0f};
    bool dragging_scroll_{false};
    float drag_start_y_{0.0f};
    float drag_start_scroll_{0.0f};
    bool copied_cmd_{false};
    std::vector<ScopedConnection> connections_;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
