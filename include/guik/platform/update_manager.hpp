#pragma once

#include <atomic>
#include <compare>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "guik/core/application.hpp"
#include "guik/core/signal.hpp"
#include "guik/core/task_pool.hpp"

namespace gauderio::ui {

/// Semantic version supporting 3-part (1.0.0) and 4-part (1.0.0.145) build numbers.
struct SemVer {
    int major{0};
    int minor{0};
    int patch{0};
    int build{0};

    [[nodiscard]] static std::optional<SemVer> parse(std::string_view text) noexcept;
    [[nodiscard]] std::string toString(bool include_build_if_zero = false) const;
    [[nodiscard]] auto operator<=>(const SemVer&) const noexcept = default;
};

struct UpdateAssetInfo {
    std::string url;
    std::string sha256;
    uint64_t size_bytes{0};
    std::string installer_args;
    std::string flathub_id;
};

struct UpdateManifest {
    std::string version;
    std::string release_date;
    std::string release_notes_url;
    std::unordered_map<std::string, std::string> changelog_by_locale;
    UpdateAssetInfo windows_x64;
    UpdateAssetInfo macos_universal;
    UpdateAssetInfo linux_flatpak;

    [[nodiscard]] static std::optional<UpdateManifest> parseJson(std::string_view json_text,
                                                                 std::string* out_error = nullptr);
    [[nodiscard]] std::string changelogForLocale(std::string_view locale) const;
};

struct UpdateConfig {
    std::string app_slug;            // e.g. "ExifGuiEditor"
    std::string app_name;            // e.g. "exif gui editor"
    std::string current_version;     // e.g. "1.0.0.145"
    std::string manifest_url;        // e.g. "https://github.com/huilianpatrikseidel/.../latest.json"
    std::string flatpak_app_id;      // e.g. "io.github.huilianpatrikseidel.ExifGuiEditor"
    std::string user_agent;
    std::function<std::string()> get_skipped_version;
    std::function<void(const std::string&)> set_skipped_version;
    std::function<void()> on_request_app_quit;
};

enum class UpdateState : uint8_t {
    Idle = 0,
    Checking,
    UpToDate,
    Available,
    Downloading,
    Verifying,
    Installing,
    Error
};

/// Cross-platform GitHub Releases (`latest.json`) auto-updater managed inside GUIK.
class UpdateManager {
public:
    explicit UpdateManager(ApplicationContext& app);
    ~UpdateManager();

    UpdateManager(const UpdateManager&) = delete;
    UpdateManager& operator=(const UpdateManager&) = delete;

    void setConfig(UpdateConfig cfg);
    [[nodiscard]] const UpdateConfig& config() const noexcept { return cfg_; }

    /// Starts an asynchronous manifest check. When `silent` is true, skipped versions do not emit prompt signals.
    void checkForUpdates(bool silent = false);

    /// Starts asynchronous download, SHA-256 verification, and OS installer handoff (or opens Flathub on Flatpak).
    void startDownloadAndInstall();

    void cancelActiveTask();
    void skipAvailableVersion();

    [[nodiscard]] UpdateState state() const noexcept { return state_; }
    [[nodiscard]] bool isBusy() const noexcept {
        return state_ == UpdateState::Checking || state_ == UpdateState::Downloading ||
               state_ == UpdateState::Verifying || state_ == UpdateState::Installing;
    }
    [[nodiscard]] bool isFlatpakUpdateFlow() const noexcept;
    [[nodiscard]] std::string flatpakUpdateCommand() const;
    [[nodiscard]] std::string flathubUrl() const;
    [[nodiscard]] const std::optional<UpdateManifest>& latestManifest() const noexcept { return manifest_; }
    [[nodiscard]] const std::string& lastError() const noexcept { return last_error_; }
    [[nodiscard]] uint64_t bytesDownloaded() const noexcept { return bytes_downloaded_; }
    [[nodiscard]] uint64_t bytesTotal() const noexcept { return bytes_total_; }
    [[nodiscard]] float downloadProgress01() const noexcept;

    Signal<UpdateState> onStateChanged;
    Signal<const UpdateManifest&> onUpdateAvailable;
    Signal<uint64_t, uint64_t> onDownloadProgress;

private:
    void transitionState(UpdateState s);
    [[nodiscard]] const UpdateAssetInfo* currentPlatformAsset() const noexcept;

    ApplicationContext& app_;
    UpdateConfig cfg_{};
    UpdateState state_{UpdateState::Idle};
    std::optional<UpdateManifest> manifest_;
    std::string last_error_;
    uint64_t bytes_downloaded_{0};
    uint64_t bytes_total_{0};
    TaskHandle active_task_;
    std::shared_ptr<std::atomic<bool>> alive_{std::make_shared<std::atomic<bool>>(true)};
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
