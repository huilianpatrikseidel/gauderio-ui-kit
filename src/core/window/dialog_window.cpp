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
// DialogWindow
// ============================================================================
DialogWindow::DialogWindow(ApplicationContext* ctx, const DialogWindowDesc& desc)
    : Window(ctx, WindowDesc{
          .title = desc.title,
          .size = desc.size,
          .min_size = desc.size,
          .chrome_mode = WindowChromeMode::CustomCompactDialog,
          .resizable = desc.resizable,
          .transparent = false,
          .always_on_top = (desc.modality != WindowModality::NonModal),
          .headless_offscreen = desc.headless_offscreen,
      }),
      dialog_desc_(desc) {}

void DialogWindow::finish(DialogResult result) {
    onResult.emit(result);
    forceClose();
}

} // namespace gauderio::ui
