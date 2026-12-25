#include "guik/platform/file_dialogs.hpp"
#include "guik/core/application.hpp"
#include "guik/core/window/window_components.hpp"

#include <SDL3/SDL_dialog.h>
#include <memory>

namespace gauderio::ui {

namespace {

struct FolderDialogContext {
    ApplicationContext* ctx{nullptr};
    std::shared_ptr<std::atomic<bool>> alive;
    std::function<void(std::string)> callback;
};

struct FilesDialogContext {
    ApplicationContext* ctx{nullptr};
    std::shared_ptr<std::atomic<bool>> alive;
    std::function<void(std::vector<std::string>)> callback;
    std::vector<FileDialogFilter> owned_filters;
    std::vector<SDL_DialogFileFilter> sdl_filters;
};

struct SaveFileDialogContext {
    ApplicationContext* ctx{nullptr};
    std::shared_ptr<std::atomic<bool>> alive;
    std::function<void(std::string)> callback;
    std::vector<FileDialogFilter> owned_filters;
    std::vector<SDL_DialogFileFilter> sdl_filters;
};

void SDLCALL folderDialogCallback(void* userdata, const char* const* filelist, int /*filter*/) {
    std::unique_ptr<FolderDialogContext> data(static_cast<FolderDialogContext*>(userdata));
    if (!data || !data->ctx || !data->callback) return;
    if (!data->alive || !data->alive->load(std::memory_order_acquire)) return;
    if (!filelist || !filelist[0] || filelist[0][0] == '\0') return;
    std::string chosen(filelist[0]);
    auto cb = std::move(data->callback);
    auto alive = data->alive;
    data->ctx->post([alive = std::move(alive), cb = std::move(cb), chosen = std::move(chosen)]() mutable {
        if (!alive || !alive->load(std::memory_order_acquire)) return;
        cb(std::move(chosen));
    });
}

void SDLCALL filesDialogCallback(void* userdata, const char* const* filelist, int /*filter*/) {
    std::unique_ptr<FilesDialogContext> data(static_cast<FilesDialogContext*>(userdata));
    if (!data || !data->ctx || !data->callback) return;
    if (!data->alive || !data->alive->load(std::memory_order_acquire)) return;
    if (!filelist || !filelist[0]) return;
    std::vector<std::string> chosen;
    for (int i = 0; filelist[i] != nullptr; ++i) {
        if (filelist[i][0] != '\0') {
            chosen.emplace_back(filelist[i]);
        }
    }
    if (chosen.empty()) return;
    auto cb = std::move(data->callback);
    auto alive = data->alive;
    data->ctx->post([alive = std::move(alive), cb = std::move(cb), chosen = std::move(chosen)]() mutable {
        if (!alive || !alive->load(std::memory_order_acquire)) return;
        cb(std::move(chosen));
    });
}

void SDLCALL saveFileDialogCallback(void* userdata, const char* const* filelist, int /*filter*/) {
    std::unique_ptr<SaveFileDialogContext> data(static_cast<SaveFileDialogContext*>(userdata));
    if (!data || !data->ctx || !data->callback) return;
    if (!data->alive || !data->alive->load(std::memory_order_acquire)) return;
    if (!filelist || !filelist[0] || filelist[0][0] == '\0') return;
    std::string chosen(filelist[0]);
    auto cb = std::move(data->callback);
    auto alive = data->alive;
    data->ctx->post([alive = std::move(alive), cb = std::move(cb), chosen = std::move(chosen)]() mutable {
        if (!alive || !alive->load(std::memory_order_acquire)) return;
        cb(std::move(chosen));
    });
}

} // namespace

void FileDialogs::openFolder(ApplicationContext& ctx,
                             Window* parent,
                             std::string default_location,
                             std::function<void(std::string)> on_selected) {
    if (!on_selected || ctx.config().headless) return;
    auto data = std::make_unique<FolderDialogContext>();
    data->ctx = &ctx;
    data->alive = ctx.aliveToken();
    data->callback = std::move(on_selected);
    SDL_Window* sdl_win = parent ? parent->sdlWindow() : nullptr;
    const char* loc = default_location.empty() ? nullptr : default_location.c_str();
    SDL_ShowOpenFolderDialog(folderDialogCallback, data.release(), sdl_win, loc, false);
}

void FileDialogs::openFiles(ApplicationContext& ctx,
                            Window* parent,
                            std::vector<FileDialogFilter> filters,
                            bool allow_many,
                            std::string default_location,
                            std::function<void(std::vector<std::string>)> on_selected) {
    if (!on_selected || ctx.config().headless) return;
    auto data = std::make_unique<FilesDialogContext>();
    data->ctx = &ctx;
    data->alive = ctx.aliveToken();
    data->callback = std::move(on_selected);
    data->owned_filters = std::move(filters);
    data->sdl_filters.reserve(data->owned_filters.size());
    for (const auto& f : data->owned_filters) {
        data->sdl_filters.push_back({f.name.c_str(), f.pattern.c_str()});
    }
    SDL_Window* sdl_win = parent ? parent->sdlWindow() : nullptr;
    const char* loc = default_location.empty() ? nullptr : default_location.c_str();
    SDL_ShowOpenFileDialog(filesDialogCallback, data.release(), sdl_win,
                           data->sdl_filters.empty() ? nullptr : data->sdl_filters.data(),
                           static_cast<int>(data->sdl_filters.size()),
                           loc, allow_many);
}

void FileDialogs::saveFile(ApplicationContext& ctx,
                           Window* parent,
                           std::vector<FileDialogFilter> filters,
                           std::string default_location,
                           std::function<void(std::string)> on_selected) {
    if (!on_selected || ctx.config().headless) return;
    auto data = std::make_unique<SaveFileDialogContext>();
    data->ctx = &ctx;
    data->alive = ctx.aliveToken();
    data->callback = std::move(on_selected);
    data->owned_filters.reserve(filters.size());
    for (auto& f : filters) {
        if (f.pattern.empty()) continue;
        if (f.name.empty()) f.name = "Files";
        data->owned_filters.push_back(std::move(f));
    }
    data->sdl_filters.reserve(data->owned_filters.size());
    for (const auto& f : data->owned_filters) {
        data->sdl_filters.push_back({f.name.c_str(), f.pattern.c_str()});
    }
    SDL_Window* sdl_win = parent ? parent->sdlWindow() : nullptr;
    const char* loc = default_location.empty() ? nullptr : default_location.c_str();
    const SDL_DialogFileFilter* filters_ptr =
        data->sdl_filters.empty() ? nullptr : data->sdl_filters.data();
    const int filters_count = static_cast<int>(data->sdl_filters.size());
    SDL_ShowSaveFileDialog(saveFileDialogCallback, data.release(), sdl_win,
                           filters_ptr, filters_count, loc);
}

} // namespace gauderio::ui
