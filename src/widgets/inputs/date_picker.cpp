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

// 70. DatePicker (with EXIF YYYY:MM:DD HH:MM:SS validator!)
DatePicker::DatePicker(bool exif_mode, ApplicationContext* ctx) : Picker(ctx), exif_mode_(exif_mode) {
    style().height = 32.0f;
}

bool DatePicker::validateExifDate(std::string_view s) noexcept {
    if (s.size() != 10 && s.size() != 19) return false;
    auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    if (!isDigit(s[0]) || !isDigit(s[1]) || !isDigit(s[2]) || !isDigit(s[3]) || s[4] != ':' ||
        !isDigit(s[5]) || !isDigit(s[6]) || s[7] != ':' || !isDigit(s[8]) || !isDigit(s[9])) {
        return false;
    }
    const int year  = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
    const int month = (s[5] - '0') * 10 + (s[6] - '0');
    const int day   = (s[8] - '0') * 10 + (s[9] - '0');
    if (year < 1 || month < 1 || month > 12) return false;
    const bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
    constexpr int kDaysInMonth[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const int max_day = (month == 2 && leap) ? 29 : kDaysInMonth[month - 1];
    if (day < 1 || day > max_day) return false;
    if (s.size() == 19) {
        if (s[10] != ' ' || !isDigit(s[11]) || !isDigit(s[12]) || s[13] != ':' ||
            !isDigit(s[14]) || !isDigit(s[15]) || s[16] != ':' || !isDigit(s[17]) || !isDigit(s[18])) {
            return false;
        }
        const int hh = (s[11] - '0') * 10 + (s[12] - '0');
        const int mm = (s[14] - '0') * 10 + (s[15] - '0');
        const int ss = (s[17] - '0') * 10 + (s[18] - '0');
        if (hh > 23 || mm > 59 || ss > 59) return false;
    }
    return true;
}

void DatePicker::setDateString(std::string s) {
    date_str_ = std::move(s);
    if (exif_mode_ && !validateExifDate(date_str_)) {
        setValidation(ValidationState::Error, "Formato EXIF inválido (esperado YYYY:MM:DD)");
    } else {
        setValidation(ValidationState::Valid, "");
    }
    onValueCommitted.emit(date_str_);
}

void DatePicker::onRender(DrawList& dl, const ThemeTokens& theme) {
    const bool err = (validation_state_ == ValidationState::Error);
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.input,
                       err ? theme.color.status.danger : theme.color.border.def, err ? 1.5f : 1.0f);
    dl.drawText({bounds_.x + 10.0f, bounds_.y, bounds_.w - 20.0f, bounds_.h}, date_str_,
                theme.color.text.primary, theme.typography.size_sm, FontFamilyKind::DisplayMono);
}

} // namespace gauderio::ui
