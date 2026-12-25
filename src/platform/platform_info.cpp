#include "guik/platform/platform_info.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <shellapi.h>
#elif defined(__APPLE__)
#  include <CoreFoundation/CoreFoundation.h>
#  include <sys/wait.h>
#  include <unistd.h>
#else
#  include <sys/wait.h>
#  include <unistd.h>
#endif

namespace gauderio::ui {

bool Platform::systemPrefersDark() noexcept {
#if defined(_WIN32)
    DWORD val = 0;
    DWORD sz = sizeof(val);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &val, &sz) == ERROR_SUCCESS) {
        return val == 0;
    }
    return true;
#elif defined(__APPLE__)
    CFPropertyListRef style = CFPreferencesCopyAppValue(
        CFSTR("AppleInterfaceStyle"), kCFPreferencesAnyApplication);
    bool dark = false;
    if (style) {
        if (CFGetTypeID(style) == CFStringGetTypeID()) {
            char buf[32] = {};
            if (CFStringGetCString(static_cast<CFStringRef>(style), buf, sizeof(buf), kCFStringEncodingUTF8)) {
                dark = (std::strcmp(buf, "Dark") == 0);
            }
        }
        CFRelease(style);
    }
    return dark;
#else
    using Clock = std::chrono::steady_clock;
    static Clock::time_point s_last_query{};
    static bool s_cached_dark = true;
    const auto now = Clock::now();
    if (s_last_query.time_since_epoch().count() != 0 &&
        std::chrono::duration_cast<std::chrono::milliseconds>(now - s_last_query).count() < 2000) {
        return s_cached_dark;
    }
    bool resolved = true;
    if (const char* gtk = std::getenv("GTK_THEME")) {
        if (std::strstr(gtk, ":dark") != nullptr || std::strstr(gtk, "-dark") != nullptr) {
            s_cached_dark = true;
            s_last_query = now;
            return true;
        }
    }
    // Query XDG Desktop Portal color-scheme (0 = no preference, 1 = prefer dark, 2 = prefer light)
    if (FILE* fp = ::popen(
            "dbus-send --session --print-reply=literal "
            "--dest=org.freedesktop.portal.Desktop /org/freedesktop/portal/desktop "
            "org.freedesktop.portal.Settings.Read string:'org.freedesktop.appearance' string:'color-scheme' 2>/dev/null",
            "r")) {
        char buf[256] = {};
        std::string out;
        while (std::fgets(buf, sizeof(buf), fp)) out += buf;
        const int rc = ::pclose(fp);
        if (rc == 0 && !out.empty()) {
            if (out.find("uint32 2") != std::string::npos) {
                s_cached_dark = false;
                s_last_query = now;
                return false;
            }
            if (out.find("uint32 1") != std::string::npos) {
                s_cached_dark = true;
                s_last_query = now;
                return true;
            }
        }
    }
    if (FILE* fp = ::popen("gsettings get org.gnome.desktop.interface color-scheme 2>/dev/null", "r")) {
        char buf[128] = {};
        std::string out;
        while (std::fgets(buf, sizeof(buf), fp)) out += buf;
        const int rc = ::pclose(fp);
        if (rc == 0 && !out.empty()) {
            if (out.find("prefer-light") != std::string::npos || out.find("default") != std::string::npos) {
                resolved = false;
            } else if (out.find("prefer-dark") != std::string::npos) {
                resolved = true;
            }
        }
    }
    s_cached_dark = resolved;
    s_last_query = now;
    return resolved;
#endif
}

const char* Platform::primaryModifierLabel() noexcept {
#if defined(__APPLE__)
    return "Cmd";
#else
    return "Ctrl";
#endif
}

const char* Platform::quitShortcutLabel() noexcept {
#if defined(__APPLE__)
    return "Cmd+Q";
#elif defined(_WIN32)
    return "Alt+F4";
#else
    return "Ctrl+Q";
#endif
}

std::string Platform::primaryShortcutLabel(std::string_view key, bool shift, bool alt) {
    std::string out = primaryModifierLabel();
    if (shift) out += "+Shift";
    if (alt) out += "+Alt";
    out.push_back('+');
    out.append(key);
    return out;
}

#if defined(_WIN32)
namespace {
std::wstring utf8ToWide(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
} // namespace
#endif

bool Platform::isRunningInFlatpak() noexcept {
#if defined(__linux__)
    std::error_code ec;
    if (std::filesystem::exists("/.flatpak-info", ec)) return true;
    if (const char* id = std::getenv("FLATPAK_ID")) {
        return id[0] != '\0';
    }
#endif
    return false;
}

std::string Platform::flatpakAppId() {
#if defined(__linux__)
    if (const char* id = std::getenv("FLATPAK_ID")) {
        if (id[0] != '\0') return std::string(id);
    }
#endif
    return {};
}

std::string Platform::tempDirectory() {
    std::error_code ec;
    const auto p = std::filesystem::temp_directory_path(ec);
    if (ec) return {};
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

#if !defined(_WIN32)
namespace {
bool spawnDetachedNoZombie(const char* prog, const char* arg) {
    const pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        const pid_t grandchild = fork();
        if (grandchild == 0) {
            execlp(prog, prog, arg, nullptr);
            _exit(127);
        }
        _exit(grandchild >= 0 ? 0 : 127);
    }
    int status = 0;
    (void)waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
} // namespace
#endif

bool Platform::openUrl(std::string_view url) {
    if (url.empty()) return false;
    if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0) return false;
#if defined(_WIN32)
    const std::wstring wurl = utf8ToWide(url);
    return reinterpret_cast<intptr_t>(ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
#elif defined(__APPLE__)
    const std::string s(url);
    return spawnDetachedNoZombie("open", s.c_str());
#else
    const std::string s(url);
    return spawnDetachedNoZombie("xdg-open", s.c_str());
#endif
}

bool Platform::launchInstallerAndDetach(const std::string& path_utf8, const std::string& args_utf8) {
    if (path_utf8.empty()) return false;
#if defined(_WIN32)
    const std::wstring wpath = utf8ToWide(path_utf8);
    const std::wstring wargs = utf8ToWide(args_utf8);
    return reinterpret_cast<intptr_t>(ShellExecuteW(
        nullptr, L"open", wpath.c_str(), wargs.empty() ? nullptr : wargs.c_str(), nullptr, SW_SHOWNORMAL)) > 32;
#elif defined(__APPLE__)
    (void)args_utf8;
    return spawnDetachedNoZombie("/usr/bin/open", path_utf8.c_str());
#else
    (void)args_utf8;
    return spawnDetachedNoZombie("xdg-open", path_utf8.c_str());
#endif
}

} // namespace gauderio::ui
