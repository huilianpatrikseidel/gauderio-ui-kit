#pragma once

#include <string>
#include <string_view>

namespace gauderio::ui {

/// Cross-platform OS metadata & theme preference queries.
class Platform {
public:
    /// Returns true if the host desktop prefers a dark color scheme.
    [[nodiscard]] static bool systemPrefersDark() noexcept;

    /// Returns true on macOS (Cmd-based primary shortcuts).
    [[nodiscard]] static constexpr bool isMacOS() noexcept {
#if defined(__APPLE__)
        return true;
#else
        return false;
#endif
    }

    /// Human-readable label for KeyMod::Primary ("Cmd" on macOS, "Ctrl" on Windows/Linux).
    [[nodiscard]] static const char* primaryModifierLabel() noexcept;

    /// Human-readable shortcut for quitting the application ("Cmd+Q", "Ctrl+Q", "Alt+F4").
    [[nodiscard]] static const char* quitShortcutLabel() noexcept;

    /// Formats a shortcut using the platform's primary modifier label (e.g. "O" -> "Ctrl+O" / "Cmd+O").
    [[nodiscard]] static std::string primaryShortcutLabel(std::string_view key, bool shift = false, bool alt = false);

    /// Returns true if running inside a Linux Flatpak sandbox (/.flatpak-info or FLATPAK_ID env var).
    [[nodiscard]] static bool isRunningInFlatpak() noexcept;

    /// Returns FLATPAK_ID when running inside Flatpak (or empty string otherwise).
    [[nodiscard]] static std::string flatpakAppId();

    /// Returns OS temp directory encoded as UTF-8.
    [[nodiscard]] static std::string tempDirectory();

    /// Opens an http(s):// URL in the default desktop browser.
    static bool openUrl(std::string_view url);

    /// Launches a downloaded installer (.exe on Windows, .dmg/.zip via Finder on macOS) without blocking.
    static bool launchInstallerAndDetach(const std::string& path_utf8, const std::string& args_utf8 = {});
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
