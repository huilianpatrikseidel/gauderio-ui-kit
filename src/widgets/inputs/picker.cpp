#include "guik/widgets/inputs/input_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/text_layout.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

// 61. Picker (Concrete Base)
void Picker::setOpen(bool open) {
    if (open_ == open) return;
    open_ = open;
    markVisualDirty();
    onOpenChanged.emit(open_);
}

} // namespace gauderio::ui
