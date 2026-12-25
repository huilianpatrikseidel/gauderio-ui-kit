#include "guik/platform/update_manager.hpp"

#include "guik/core/crypto_sha256.hpp"
#include "guik/platform/http_client.hpp"
#include "guik/platform/platform_info.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <filesystem>
#include <sstream>
#include <nlohmann/json.hpp>

namespace gauderio::ui {

namespace {

std::string toLowerAscii(std::string_view s) {
    std::string out(s);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

std::filesystem::path utf8ToFsPath(std::string_view s) {
    return std::filesystem::path(std::u8string_view(
        reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

std::string sanitizeFilenameComponent(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        const auto uc = static_cast<unsigned char>(c);
        if (std::isalnum(uc) || c == '.' || c == '-' || c == '_') {
            out.push_back(c);
        }
    }
    return out.empty() ? std::string("update") : out;
}

bool isValidSha256Hex(std::string_view s) noexcept {
    if (s.size() != 64) return false;
    for (char c : s) {
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!hex) return false;
    }
    return true;
}

bool isAllowedUpdateUrl(std::string_view url) noexcept {
    const std::string lower = toLowerAscii(url);
    if (lower.rfind("https://", 0) == 0 && url.size() > 8) {
        return true;
    }
    // Permit plain HTTP strictly on loopback hosts for hermetic local test servers.
    if (lower.rfind("http://127.0.0.1", 0) == 0 ||
        lower.rfind("http://localhost", 0) == 0 ||
        lower.rfind("http://[::1]", 0) == 0) {
        return true;
    }
    return false;
}

std::string sanitizeInstallerArgs(std::string_view raw) {
    std::string result;
    std::istringstream iss{std::string(raw)};
    std::string tok;
    while (iss >> tok) {
        const std::string up = [&]() {
            std::string t = tok;
            for (char& ch : t) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            return t;
        }();
        if (up == "/SILENT" || up == "/VERYSILENT" || up == "/NORESTART" ||
            up == "/SUPPRESSMSGBOXES" || up == "/CLOSEAPPLICATIONS" || up == "/RESTARTAPPLICATIONS") {
            if (!result.empty()) result.push_back(' ');
            result += up;
        }
    }
    return result.empty() ? std::string("/SILENT /CLOSEAPPLICATIONS /RESTARTAPPLICATIONS") : result;
}

UpdateAssetInfo parseAssetNode(const nlohmann::json& obj) {
    UpdateAssetInfo a{};
    if (!obj.is_object()) return a;
    if (obj.contains("url") && obj["url"].is_string()) a.url = obj["url"].get<std::string>();
    if (obj.contains("sha256") && obj["sha256"].is_string()) {
        a.sha256 = toLowerAscii(obj["sha256"].get<std::string>());
    }
    if (obj.contains("size_bytes") && obj["size_bytes"].is_number_unsigned()) {
        a.size_bytes = obj["size_bytes"].get<uint64_t>();
    }
    if (obj.contains("installer_args") && obj["installer_args"].is_string()) {
        a.installer_args = obj["installer_args"].get<std::string>();
    }
    if (obj.contains("flathub_id") && obj["flathub_id"].is_string()) {
        a.flathub_id = obj["flathub_id"].get<std::string>();
    }
    return a;
}

} // namespace

std::optional<SemVer> SemVer::parse(std::string_view text) noexcept {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) {
        text.remove_prefix(1);
    }
    if (text.empty()) return std::nullopt;

    // Strip optional pre-release suffix (-beta.1) / metadata (+abc)
    if (const size_t cut = text.find_first_of("-+"); cut != std::string_view::npos) {
        text = text.substr(0, cut);
    }
    if (text.empty()) return std::nullopt;

    int parts[4]{0, 0, 0, 0};
    int count = 0;
    size_t pos = 0;
    while (pos <= text.size() && count < 4) {
        const size_t dot = text.find('.', pos);
        const std::string_view seg = (dot == std::string_view::npos)
            ? text.substr(pos)
            : text.substr(pos, dot - pos);
        if (seg.empty()) return std::nullopt;
        int val = 0;
        const auto res = std::from_chars(seg.data(), seg.data() + seg.size(), val);
        if (res.ec != std::errc{} || res.ptr != seg.data() + seg.size() || val < 0) {
            return std::nullopt;
        }
        parts[count++] = val;
        if (dot == std::string_view::npos) break;
        pos = dot + 1;
        if (pos == text.size()) return std::nullopt;
    }
    if (count == 0) return std::nullopt;
    return SemVer{parts[0], parts[1], parts[2], parts[3]};
}

std::string SemVer::toString(bool include_build_if_zero) const {
    std::string s = std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
    if (include_build_if_zero || build != 0) {
        s += "." + std::to_string(build);
    }
    return s;
}

std::optional<UpdateManifest> UpdateManifest::parseJson(std::string_view json_text, std::string* out_error) {
    try {
        const auto j = nlohmann::json::parse(json_text.begin(), json_text.end());
        if (!j.is_object() || !j.contains("version") || !j["version"].is_string()) {
            if (out_error) *out_error = "Invalid manifest: missing version";
            return std::nullopt;
        }
        UpdateManifest m;
        m.version = j["version"].get<std::string>();
        if (!SemVer::parse(m.version).has_value()) {
            if (out_error) *out_error = "Invalid version format in manifest";
            return std::nullopt;
        }
        if (j.contains("release_date") && j["release_date"].is_string()) {
            m.release_date = j["release_date"].get<std::string>();
        }
        if (j.contains("release_notes_url") && j["release_notes_url"].is_string()) {
            m.release_notes_url = j["release_notes_url"].get<std::string>();
        }
        if (j.contains("changelog")) {
            if (j["changelog"].is_object()) {
                for (auto it = j["changelog"].begin(); it != j["changelog"].end(); ++it) {
                    if (it.value().is_string()) {
                        m.changelog_by_locale[it.key()] = it.value().get<std::string>();
                    }
                }
            } else if (j["changelog"].is_string()) {
                m.changelog_by_locale["en-US"] = j["changelog"].get<std::string>();
            }
        }
        if (j.contains("assets") && j["assets"].is_object()) {
            const auto& assets = j["assets"];
            if (assets.contains("windows_x64")) m.windows_x64 = parseAssetNode(assets["windows_x64"]);
            if (assets.contains("macos_universal")) m.macos_universal = parseAssetNode(assets["macos_universal"]);
            if (assets.contains("linux_flatpak")) m.linux_flatpak = parseAssetNode(assets["linux_flatpak"]);
        }
        return m;
    } catch (const std::exception& ex) {
        if (out_error) *out_error = ex.what();
        return std::nullopt;
    }
}

std::string UpdateManifest::changelogForLocale(std::string_view locale) const {
    if (changelog_by_locale.empty()) return {};
    const std::string key(locale);
    if (auto it = changelog_by_locale.find(key); it != changelog_by_locale.end()) {
        return it->second;
    }
    if (locale.size() >= 2) {
        const std::string prefix = toLowerAscii(locale.substr(0, 2));
        for (const auto& [k, v] : changelog_by_locale) {
            if (toLowerAscii(k).rfind(prefix, 0) == 0) return v;
        }
    }
    if (auto it = changelog_by_locale.find("en-US"); it != changelog_by_locale.end()) return it->second;
    if (auto it = changelog_by_locale.find("en"); it != changelog_by_locale.end()) return it->second;
    return changelog_by_locale.begin()->second;
}

UpdateManager::UpdateManager(ApplicationContext& app) : app_(app) {}

UpdateManager::~UpdateManager() {
    if (alive_) alive_->store(false, std::memory_order_release);
    active_task_.cancel();
}

void UpdateManager::setConfig(UpdateConfig cfg) {
    cfg_ = std::move(cfg);
}

void UpdateManager::transitionState(UpdateState s) {
    state_ = s;
    onStateChanged.emit(state_);
}

float UpdateManager::downloadProgress01() const noexcept {
    if (bytes_total_ == 0) return 0.0f;
    return std::clamp(static_cast<float>(bytes_downloaded_) / static_cast<float>(bytes_total_), 0.0f, 1.0f);
}

bool UpdateManager::isFlatpakUpdateFlow() const noexcept {
#if defined(__linux__)
    return Platform::isRunningInFlatpak() || !cfg_.flatpak_app_id.empty();
#else
    return false;
#endif
}

std::string UpdateManager::flatpakUpdateCommand() const {
    std::string id = Platform::flatpakAppId();
    if (id.empty() && manifest_ && !manifest_->linux_flatpak.flathub_id.empty()) {
        id = manifest_->linux_flatpak.flathub_id;
    }
    if (id.empty()) id = cfg_.flatpak_app_id;
    return id.empty() ? std::string("flatpak update") : ("flatpak update " + id);
}

std::string UpdateManager::flathubUrl() const {
    if (manifest_ && !manifest_->linux_flatpak.url.empty()) return manifest_->linux_flatpak.url;
    if (!cfg_.flatpak_app_id.empty()) return "https://flathub.org/apps/" + cfg_.flatpak_app_id;
    if (manifest_ && !manifest_->release_notes_url.empty()) return manifest_->release_notes_url;
    return {};
}

const UpdateAssetInfo* UpdateManager::currentPlatformAsset() const noexcept {
    if (!manifest_) return nullptr;
#if defined(_WIN32)
    return &manifest_->windows_x64;
#elif defined(__APPLE__)
    return &manifest_->macos_universal;
#else
    return &manifest_->linux_flatpak;
#endif
}

void UpdateManager::cancelActiveTask() {
    active_task_.cancel();
    if (isBusy()) {
        if (manifest_.has_value()) {
            const auto cur = SemVer::parse(cfg_.current_version);
            const auto lat = SemVer::parse(manifest_->version);
            if (cur && lat && *lat > *cur) {
                transitionState(UpdateState::Available);
                return;
            }
        }
        transitionState(UpdateState::Idle);
    }
}

void UpdateManager::skipAvailableVersion() {
    if (manifest_ && cfg_.set_skipped_version) {
        cfg_.set_skipped_version(manifest_->version);
    }
    transitionState(UpdateState::Idle);
}

void UpdateManager::checkForUpdates(bool silent) {
    if (isBusy()) return;
    if (cfg_.manifest_url.empty()) {
        if (!silent) {
            last_error_ = "Update manifest URL is not configured";
            transitionState(UpdateState::Error);
        }
        return;
    }
    if (!isAllowedUpdateUrl(cfg_.manifest_url)) {
        if (!silent) {
            last_error_ = "Update manifest URL must use HTTPS";
            transitionState(UpdateState::Error);
        }
        return;
    }

    last_error_.clear();
    transitionState(UpdateState::Checking);

    const std::string url = cfg_.manifest_url;
    const std::string curVerStr = cfg_.current_version;
    const std::string skippedVer = cfg_.get_skipped_version ? cfg_.get_skipped_version() : std::string{};
    const std::string ua = cfg_.user_agent.empty() ? "GauderioUIKit/1.0" : cfg_.user_agent;
    auto alive = alive_;

    active_task_ = app_.taskPool().submitTask(
        TaskPriority::Low,
        "UpdateManager::checkForUpdates",
        [this, alive, url, curVerStr, skippedVer, ua, silent](
            const CancellationToken& cancel, std::function<void(TaskProgress)>) {
            HttpRequestOptions opts;
            opts.user_agent = ua;
            opts.timeout_ms = 12000;
            const HttpResponse resp = httpGet(url, opts);

            app_.post([this, alive, resp = std::move(resp), curVerStr, skippedVer, silent, cancelled = cancel.isCancelled()]() {
            if (!alive || !alive->load(std::memory_order_acquire) || cancelled) return;
            if (!resp.ok()) {
                if (silent) {
                    transitionState(UpdateState::Idle);
                    return;
                }
                last_error_ = resp.error.empty() ? ("HTTP " + std::to_string(resp.status_code)) : resp.error;
                transitionState(UpdateState::Error);
                return;
            }

            std::string parseErr;
            const std::string_view jsonText(reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
            auto parsed = UpdateManifest::parseJson(jsonText, &parseErr);
            if (!parsed) {
                if (silent) {
                    transitionState(UpdateState::Idle);
                    return;
                }
                last_error_ = parseErr.empty() ? "Invalid update manifest" : parseErr;
                transitionState(UpdateState::Error);
                return;
            }

            const auto curVer = SemVer::parse(curVerStr);
            const auto newVer = SemVer::parse(parsed->version);
            if (!curVer || !newVer || !(*newVer > *curVer)) {
                manifest_ = std::move(parsed);
                transitionState(UpdateState::UpToDate);
                return;
            }

            if (silent && !skippedVer.empty() && parsed->version == skippedVer) {
                manifest_ = std::move(parsed);
                transitionState(UpdateState::Idle);
                return;
            }

            manifest_ = std::move(parsed);
            transitionState(UpdateState::Available);
            onUpdateAvailable.emit(*manifest_);
        });
    });
}

void UpdateManager::startDownloadAndInstall() {
    if (isBusy() || !manifest_.has_value()) return;

    if (isFlatpakUpdateFlow()) {
        const std::string url = flathubUrl();
        if (!url.empty()) Platform::openUrl(url);
        return;
    }

    const UpdateAssetInfo* asset = currentPlatformAsset();
    if (!asset || asset->url.empty()) {
        last_error_ = "No downloadable package available for this platform";
        transitionState(UpdateState::Error);
        return;
    }
    if (!isAllowedUpdateUrl(asset->url)) {
        last_error_ = "Update package URL must use HTTPS";
        transitionState(UpdateState::Error);
        return;
    }
    if (!isValidSha256Hex(asset->sha256)) {
        last_error_ = "Update manifest is missing a valid SHA-256 checksum";
        transitionState(UpdateState::Error);
        return;
    }

    const std::string tmpDir = Platform::tempDirectory();
    if (tmpDir.empty()) {
        last_error_ = "Unable to resolve temporary directory";
        transitionState(UpdateState::Error);
        return;
    }

    std::string ext;
#if defined(_WIN32)
    ext = ".exe";
#elif defined(__APPLE__)
    ext = (asset->url.find(".zip") != std::string::npos) ? ".zip" : ".dmg";
#else
    ext = ".bin";
#endif

    const std::filesystem::path destPath = utf8ToFsPath(tmpDir) /
        (sanitizeFilenameComponent(cfg_.app_slug) + "-update-" +
         sanitizeFilenameComponent(manifest_->version) + ext);
    const auto u8dest = destPath.u8string();
    const std::string destUtf8(reinterpret_cast<const char*>(u8dest.data()), u8dest.size());

    last_error_.clear();
    bytes_downloaded_ = 0;
    bytes_total_ = asset->size_bytes;
    transitionState(UpdateState::Downloading);

    const std::string dlUrl = asset->url;
    const std::string expectedSha = toLowerAscii(asset->sha256);
    const std::string instArgs = asset->installer_args;
    const std::string ua = cfg_.user_agent.empty() ? "GauderioUIKit/1.0" : cfg_.user_agent;
    auto alive = alive_;

    active_task_ = app_.taskPool().submitTask(
        TaskPriority::Normal,
        "UpdateManager::downloadAndInstall",
        [this, alive, dlUrl, destUtf8, expectedSha, instArgs, ua](
            const CancellationToken& cancel, std::function<void(TaskProgress)>) {
            HttpRequestOptions opts;
            opts.user_agent = ua;
            opts.timeout_ms = 60000;

        auto progressCb = [this, alive](uint64_t dl, uint64_t total) {
            app_.post([this, alive, dl, total]() {
                if (!alive || !alive->load(std::memory_order_acquire)) return;
                bytes_downloaded_ = dl;
                if (total > 0) bytes_total_ = total;
                onDownloadProgress.emit(bytes_downloaded_, bytes_total_);
            });
        };

        const HttpDownloadResult dlRes = httpDownloadFile(dlUrl, destUtf8, opts, progressCb, &cancel);
        if (dlRes.cancelled || cancel.isCancelled()) {
            app_.post([this, alive]() {
                if (!alive || !alive->load(std::memory_order_acquire)) return;
                transitionState(UpdateState::Available);
            });
            return;
        }
        if (!dlRes.ok()) {
            app_.post([this, alive, err = dlRes.error]() {
                if (!alive || !alive->load(std::memory_order_acquire)) return;
                last_error_ = err.empty() ? "Download failed" : err;
                transitionState(UpdateState::Error);
            });
            return;
        }

        app_.post([this, alive]() {
            if (!alive || !alive->load(std::memory_order_acquire)) return;
            transitionState(UpdateState::Verifying);
        });

        const std::string actualSha = sha256File(destUtf8, &cancel);
        if (cancel.isCancelled()) {
            std::error_code ec;
            std::filesystem::remove(utf8ToFsPath(destUtf8), ec);
            app_.post([this, alive]() {
                if (!alive || !alive->load(std::memory_order_acquire)) return;
                transitionState(UpdateState::Available);
            });
            return;
        }

        if (actualSha != expectedSha) {
            std::error_code ec;
            std::filesystem::remove(utf8ToFsPath(destUtf8), ec);
            app_.post([this, alive]() {
                if (!alive || !alive->load(std::memory_order_acquire)) return;
                last_error_ = "SHA-256 verification failed";
                transitionState(UpdateState::Error);
            });
            return;
        }

        app_.post([this, alive, destUtf8, instArgs]() {
            if (!alive || !alive->load(std::memory_order_acquire)) return;
            transitionState(UpdateState::Installing);
#if defined(_WIN32)
            const std::string effectiveArgs = sanitizeInstallerArgs(instArgs);
            if (!Platform::launchInstallerAndDetach(destUtf8, effectiveArgs)) {
                last_error_ = "Failed to launch installer";
                transitionState(UpdateState::Error);
                return;
            }
            if (cfg_.on_request_app_quit) {
                cfg_.on_request_app_quit();
            }
#else
            (void)instArgs;
            if (!Platform::launchInstallerAndDetach(destUtf8)) {
                last_error_ = "Failed to open update package";
                transitionState(UpdateState::Error);
                return;
            }
            transitionState(UpdateState::UpToDate);
#endif
        });
    });
}

} // namespace gauderio::ui
