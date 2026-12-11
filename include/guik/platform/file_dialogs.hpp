#pragma once

#include <functional>
#include <string>
#include <vector>

namespace gauderio::ui {

class ApplicationContext;
class Window;

struct FileDialogFilter {
    std::string name;
    /// Semicolon-separated extensions without dots, e.g. "jpg;jpeg;png;mp4" or "*"
    std::string pattern;
};

/// Cross-platform native OS file & folder dialogs backed by SDL3 (Windows IFileDialog,
/// macOS NSOpenPanel, Linux xdg-desktop-portal / Zenity). Results are always marshaled
/// back onto ApplicationContext's main thread executor!
class FileDialogs {
public:
    static void openFolder(ApplicationContext& ctx,
                           Window* parent,
                           std::string default_location,
                           std::function<void(std::string)> on_selected);

    static void openFiles(ApplicationContext& ctx,
                          Window* parent,
                          std::vector<FileDialogFilter> filters,
                          bool allow_many,
                          std::string default_location,
                          std::function<void(std::vector<std::string>)> on_selected);

    static void saveFile(ApplicationContext& ctx,
                         Window* parent,
                         std::vector<FileDialogFilter> filters,
                         std::string default_location,
                         std::function<void(std::string)> on_selected);
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
