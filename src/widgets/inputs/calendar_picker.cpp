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

// 71-73: CalendarPicker (Interactive Centered 7x6 Monthly Grid with Single & Range modes), WheelPicker, WheelDatePicker
CalendarPicker::CalendarPicker(ApplicationContext* ctx) : Picker(ctx) {
    style().min_width = 248.0f;
    style().height = 258.0f;
}

void CalendarPicker::applyStyleToYoga() {
    Picker::applyStyleToYoga();
    if (!yg_node_) return;
    if (parent_ && style_.width < 0.0f && style_.flex_grow <= 0.0f &&
        (parent_->style().direction == FlexDirection::Row ||
         parent_->style().direction == FlexDirection::RowReverse)) {
        YGNodeStyleSetFlexBasis(yg_node_, 276.0f);
    }
}

void CalendarPicker::setSelectionMode(CalendarSelectionMode mode) noexcept {
    if (selection_mode_ == mode) return;
    selection_mode_ = mode;
    active_endpoint_ = CalendarRangeEndpoint::Start;
    awaiting_range_end_ = false;
    dragging_range_ = false;
    drag_moved_cell_ = false;
    markVisualDirty();
}

void CalendarPicker::setActiveRangeEndpoint(CalendarRangeEndpoint endpoint, bool emit_signal) noexcept {
    const bool changed = (active_endpoint_ != endpoint);
    active_endpoint_ = endpoint;
    if (selection_mode_ == CalendarSelectionMode::Range) {
        awaiting_range_end_ = (active_endpoint_ == CalendarRangeEndpoint::End &&
                               range_start_.has_value() && !range_end_.has_value());
    }
    dragging_range_ = false;
    drag_moved_cell_ = false;
    markVisualDirty();
    if (emit_signal && changed) {
        onActiveEndpointChanged.emit(active_endpoint_);
    }
}

int CalendarPicker::daysInMonth(int year, int month) noexcept {
    static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 30;
    if (month == 2) {
        const bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
        return leap ? 29 : 28;
    }
    return kDays[month - 1];
}

int CalendarPicker::weekdayOf(int year, int month, int day) noexcept {
    // Sakamoto's algorithm: 0=Sunday .. 6=Saturday
    static constexpr int kT[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    int y = year;
    if (month < 3) --y;
    return (y + y / 4 - y / 100 + y / 400 + kT[std::clamp(month, 1, 12) - 1] + day) % 7;
}

void CalendarPicker::setYearMonthDay(int y, int m, int d, bool emit_signal) {
    m = std::clamp(m, 1, 12);
    d = std::clamp(d, 1, daysInMonth(y, m));
    sel_year_ = y;
    sel_month_ = m;
    sel_day_ = d;
    view_year_ = y;
    view_month_ = m;
    if (selection_mode_ == CalendarSelectionMode::Range) {
        range_start_ = CalendarDate{y, m, d};
        range_end_.reset();
        active_endpoint_ = CalendarRangeEndpoint::End;
        awaiting_range_end_ = true;
    }
    markVisualDirty();
    if (emit_signal) {
        onDateSelected.emit(sel_year_, sel_month_, sel_day_);
        if (selection_mode_ == CalendarSelectionMode::Range) {
            onDateRangeSelected.emit(range_start_, range_end_);
        }
    }
}

void CalendarPicker::setDateRange(std::optional<CalendarDate> start,
                                  std::optional<CalendarDate> end,
                                  bool emit_signal) {
    auto clampDate = [](std::optional<CalendarDate> d) -> std::optional<CalendarDate> {
        if (!d || !d->isValid()) return std::nullopt;
        const int m = std::clamp(d->month, 1, 12);
        const int day = std::clamp(d->day, 1, daysInMonth(d->year, m));
        return CalendarDate{d->year, m, day};
    };
    range_start_ = clampDate(start);
    range_end_ = clampDate(end);
    if (range_start_ && range_end_ && *range_end_ < *range_start_) {
        std::swap(range_start_, range_end_);
    }
    awaiting_range_end_ = range_start_.has_value() && !range_end_.has_value();
    active_endpoint_ = awaiting_range_end_ ? CalendarRangeEndpoint::End : CalendarRangeEndpoint::Start;
    dragging_range_ = false;
    drag_moved_cell_ = false;
    if (range_start_) {
        sel_year_ = range_start_->year;
        sel_month_ = range_start_->month;
        sel_day_ = range_start_->day;
        view_year_ = sel_year_;
        view_month_ = sel_month_;
    } else if (range_end_) {
        sel_year_ = range_end_->year;
        sel_month_ = range_end_->month;
        sel_day_ = range_end_->day;
        view_year_ = sel_year_;
        view_month_ = sel_month_;
    }
    markVisualDirty();
    if (emit_signal) {
        onDateRangeSelected.emit(range_start_, range_end_);
    }
}

void CalendarPicker::clearDateRange(bool emit_signal) {
    range_start_.reset();
    range_end_.reset();
    active_endpoint_ = CalendarRangeEndpoint::Start;
    awaiting_range_end_ = false;
    dragging_range_ = false;
    drag_moved_cell_ = false;
    markVisualDirty();
    if (emit_signal) {
        onDateRangeSelected.emit(range_start_, range_end_);
    }
}

void CalendarPicker::setViewMonth(int y, int m) {
    view_year_ = y;
    view_month_ = std::clamp(m, 1, 12);
    markVisualDirty();
    onMonthNavigated.emit(view_year_, view_month_);
}

void CalendarPicker::prevMonth() {
    if (view_month_ == 1) { --view_year_; view_month_ = 12; }
    else --view_month_;
    markVisualDirty();
    onMonthNavigated.emit(view_year_, view_month_);
}

void CalendarPicker::nextMonth() {
    if (view_month_ == 12) { ++view_year_; view_month_ = 1; }
    else ++view_month_;
    markVisualDirty();
    onMonthNavigated.emit(view_year_, view_month_);
}

void CalendarPicker::selectToday(bool emit_signal) {
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm_val{};
#if defined(_WIN32)
    localtime_s(&tm_val, &now);
#else
    localtime_r(&now, &tm_val);
#endif
    const CalendarDate today{tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday};
    if (selection_mode_ == CalendarSelectionMode::Range) {
        view_year_ = today.year;
        view_month_ = today.month;
        handleDatePicked(today, emit_signal);
        dragging_range_ = false;
        drag_moved_cell_ = false;
    } else {
        setYearMonthDay(today.year, today.month, today.day, emit_signal);
    }
}

void CalendarPicker::handleDatePicked(const CalendarDate& cd, bool emit_signal) {
    sel_year_ = cd.year;
    sel_month_ = cd.month;
    sel_day_ = cd.day;
    view_year_ = cd.year;
    view_month_ = cd.month;

    if (selection_mode_ == CalendarSelectionMode::Single) {
        markVisualDirty();
        if (emit_signal) onDateSelected.emit(sel_year_, sel_month_, sel_day_);
        return;
    }

    const CalendarRangeEndpoint prev_ep = active_endpoint_;
    if (active_endpoint_ == CalendarRangeEndpoint::Start) {
        range_start_ = cd;
        if (range_end_.has_value() && *range_end_ < cd) {
            range_end_.reset();
        }
        awaiting_range_end_ = !range_end_.has_value();
        active_endpoint_ = CalendarRangeEndpoint::End;
    } else {
        if (range_start_.has_value() && cd < *range_start_) {
            range_end_ = *range_start_;
            range_start_ = cd;
        } else {
            range_end_ = cd;
        }
        awaiting_range_end_ = false;
    }
    markVisualDirty();
    if (emit_signal) {
        if (active_endpoint_ != prev_ep) {
            onActiveEndpointChanged.emit(active_endpoint_);
        }
        onDateSelected.emit(sel_year_, sel_month_, sel_day_);
        onDateRangeSelected.emit(range_start_, range_end_);
    }
}

CalendarPicker::CalendarLayout CalendarPicker::computeLayout() const noexcept {
    CalendarLayout lo{};
    const float pad_x = 12.0f;
    const float avail_w = std::max(112.0f, bounds_.w - pad_x * 2.0f);
    lo.cell_w = std::floor(std::min(avail_w / 7.0f, 52.0f));
    lo.grid_w = lo.cell_w * 7.0f;
    lo.grid_x = bounds_.x + std::round((bounds_.w - lo.grid_w) * 0.5f);

    const float top_pad = 8.0f;
    const float hdr_h = 26.0f;
    const float wk_h = 18.0f;
    const float today_h = 24.0f;
    const float bot_pad = 8.0f;

    lo.prev_r = {lo.grid_x, bounds_.y + top_pad, 26.0f, hdr_h};
    lo.next_r = {lo.grid_x + lo.grid_w - 26.0f, bounds_.y + top_pad, 26.0f, hdr_h};
    lo.title_r = {lo.prev_r.right() + 4.0f, bounds_.y + top_pad,
                  std::max(40.0f, lo.grid_w - 60.0f), hdr_h};
    lo.weekday_y = bounds_.y + top_pad + hdr_h + 2.0f;
    lo.grid_y = lo.weekday_y + wk_h + 2.0f;

    const float avail_h = std::max(108.0f, bounds_.h - (lo.grid_y - bounds_.y) - today_h - bot_pad - 6.0f);
    lo.cell_h = std::max(18.0f, avail_h / 6.0f);
    lo.today_r = {lo.grid_x, bounds_.bottom() - bot_pad - today_h, lo.grid_w, today_h};
    return lo;
}

std::vector<CalendarPicker::CellDate> CalendarPicker::buildCells() const {
    std::vector<CellDate> cells;
    cells.reserve(42);
    const int first_wd = weekdayOf(view_year_, view_month_, 1);
    const int dim = daysInMonth(view_year_, view_month_);
    int prev_y = view_year_, prev_m = view_month_ - 1;
    if (prev_m < 1) { prev_m = 12; --prev_y; }
    const int prev_dim = daysInMonth(prev_y, prev_m);
    int next_y = view_year_, next_m = view_month_ + 1;
    if (next_m > 12) { next_m = 1; ++next_y; }

    for (int i = 0; i < 42; ++i) {
        const int day_num = i - first_wd + 1;
        if (day_num < 1) {
            cells.push_back({prev_y, prev_m, prev_dim + day_num, false});
        } else if (day_num > dim) {
            cells.push_back({next_y, next_m, day_num - dim, false});
        } else {
            cells.push_back({view_year_, view_month_, day_num, true});
        }
    }
    return cells;
}

void CalendarPicker::onPointerEvent(PointerEvent& ev) {
    Picker::onPointerEvent(ev);
    if (!enabled_) return;

    const CalendarLayout lo = computeLayout();
    auto hitCell = [&](Vec2F p) -> int {
        if (p.x < lo.grid_x || p.y < lo.grid_y ||
            p.x >= lo.grid_x + lo.grid_w || p.y >= lo.grid_y + lo.cell_h * 6.0f) {
            return -1;
        }
        const int c = static_cast<int>((p.x - lo.grid_x) / lo.cell_w);
        const int r = static_cast<int>((p.y - lo.grid_y) / lo.cell_h);
        return r * 7 + c;
    };

    if (ev.kind == PointerEventKind::Move) {
        int nav = -1;
        if (lo.prev_r.contains(ev.pos)) nav = 0;
        else if (lo.next_r.contains(ev.pos)) nav = 1;
        else if (lo.today_r.contains(ev.pos)) nav = 2;
        const int cell = hitCell(ev.pos);
        bool changed = (hovered_nav_ != nav || hovered_cell_ != cell);
        hovered_nav_ = nav;
        hovered_cell_ = cell;

        if (selection_mode_ == CalendarSelectionMode::Range && dragging_range_ && cell >= 0 && cell < 42) {
            const auto cells = buildCells();
            const auto& cd_raw = cells[static_cast<size_t>(cell)];
            const CalendarDate cur{cd_raw.y, cd_raw.m, cd_raw.d};
            if (cur != drag_anchor_) {
                drag_moved_cell_ = true;
            }
            if (drag_moved_cell_) {
                CalendarDate s = drag_anchor_;
                CalendarDate e = cur;
                if (e < s) std::swap(s, e);
                if (range_start_ != s || range_end_ != e) {
                    const bool ep_changed = (active_endpoint_ != CalendarRangeEndpoint::End);
                    range_start_ = s;
                    range_end_ = e;
                    active_endpoint_ = CalendarRangeEndpoint::End;
                    awaiting_range_end_ = false;
                    sel_year_ = cur.year;
                    sel_month_ = cur.month;
                    sel_day_ = cur.day;
                    changed = true;
                    if (ep_changed) onActiveEndpointChanged.emit(active_endpoint_);
                    onDateRangeSelected.emit(range_start_, range_end_);
                }
            }
        }
        if (changed) markVisualDirty();
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_nav_ != -1 || hovered_cell_ != -1) {
            hovered_nav_ = -1;
            hovered_cell_ = -1;
            markVisualDirty();
        }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (lo.prev_r.contains(ev.pos)) { prevMonth(); ev.consume(); return; }
        if (lo.next_r.contains(ev.pos)) { nextMonth(); ev.consume(); return; }
        if (lo.today_r.contains(ev.pos)) { selectToday(true); ev.consume(); return; }
        const int idx = hitCell(ev.pos);
        if (idx >= 0 && idx < 42) {
            const auto cells = buildCells();
            const auto& cd_raw = cells[static_cast<size_t>(idx)];
            const CalendarDate picked{cd_raw.y, cd_raw.m, cd_raw.d};
            const bool starting_new_drag = (selection_mode_ == CalendarSelectionMode::Range);
            handleDatePicked(picked, true);
            if (starting_new_drag) {
                dragging_range_ = true;
                drag_moved_cell_ = false;
                drag_anchor_ = picked;
            }
            ev.consume();
        }
    } else if (ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left) {
        if (dragging_range_) {
            dragging_range_ = false;
            if (drag_moved_cell_) {
                awaiting_range_end_ = false;
                drag_moved_cell_ = false;
                markVisualDirty();
            }
            ev.consume();
        }
    }
}

void CalendarPicker::onRender(DrawList& dl, const ThemeTokens& theme) {
    static constexpr const char* kMonthsEn[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    static constexpr const char* kMonthsPt[12] = {
        "Jan", "Fev", "Mar", "Abr", "Mai", "Jun",
        "Jul", "Ago", "Set", "Out", "Nov", "Dez"
    };
    static constexpr const char* kDaysEn[7] = {"S", "M", "T", "W", "T", "F", "S"};
    static constexpr const char* kDaysPt[7] = {"D", "S", "T", "Q", "Q", "S", "S"};

    const bool is_pt = (ctx_ && ctx_->i18n().locale().rfind("pt", 0) == 0);
    const char* const* kMonths = is_pt ? kMonthsPt : kMonthsEn;
    const char* const* kDays = is_pt ? kDaysPt : kDaysEn;
    const char* today_lbl = is_pt ? "Hoje" : "Today";

    dl.drawRoundedRect(bounds_, theme.radius.md, theme.color.bg.surface_elevated, theme.color.border.def, 1.0f);

    const CalendarLayout lo = computeLayout();
    if (hovered_nav_ == 0) dl.drawRoundedRect(lo.prev_r, theme.radius.xs, theme.color.bg.surface_hover);
    if (hovered_nav_ == 1) dl.drawRoundedRect(lo.next_r, theme.radius.xs, theme.color.bg.surface_hover);
    dl.drawSvgIcon(lo.prev_r.inset(Insets::all(7.0f)), "chevron_left", theme.color.text.primary);
    dl.drawSvgIcon(lo.next_r.inset(Insets::all(7.0f)), "chevron_right", theme.color.text.primary);

    const std::string title = std::string(kMonths[std::clamp(view_month_, 1, 12) - 1]) + " " + std::to_string(view_year_);
    dl.drawText(lo.title_r, title,
                theme.color.text.primary, theme.typography.size_md, FontFamilyKind::UiSans,
                theme.typography.weight_semibold, TextAlignH::Center, TextAlignV::Middle);

    for (int d = 0; d < 7; ++d) {
        dl.drawText({lo.grid_x + d * lo.cell_w, lo.weekday_y, lo.cell_w, 18.0f}, kDays[d],
                    theme.color.text.muted, theme.typography.size_xs, FontFamilyKind::UiSans,
                    theme.typography.weight_semibold, TextAlignH::Center, TextAlignV::Middle);
    }

    const auto now_t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm_now{};
#if defined(_WIN32)
    localtime_s(&tm_now, &now_t);
#else
    localtime_r(&now_t, &tm_now);
#endif
    const CalendarDate today_cd{tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday};

    const auto cells = buildCells();
    std::optional<CalendarDate> band_lo;
    std::optional<CalendarDate> band_hi;
    bool is_hover_preview = false;
    if (selection_mode_ == CalendarSelectionMode::Range && range_start_.has_value()) {
        if (range_end_.has_value()) {
            band_lo = std::min(*range_start_, *range_end_);
            band_hi = std::max(*range_start_, *range_end_);
        } else if (awaiting_range_end_ && hovered_cell_ >= 0 && hovered_cell_ < 42) {
            const auto& hcd_raw = cells[static_cast<size_t>(hovered_cell_)];
            const CalendarDate hcd{hcd_raw.y, hcd_raw.m, hcd_raw.d};
            band_lo = std::min(*range_start_, hcd);
            band_hi = std::max(*range_start_, hcd);
            is_hover_preview = true;
        }
    } else if (selection_mode_ == CalendarSelectionMode::Range && !range_start_.has_value() &&
               range_end_.has_value() && hovered_cell_ >= 0 && hovered_cell_ < 42) {
        const auto& hcd_raw = cells[static_cast<size_t>(hovered_cell_)];
        const CalendarDate hcd{hcd_raw.y, hcd_raw.m, hcd_raw.d};
        band_lo = std::min(hcd, *range_end_);
        band_hi = std::max(hcd, *range_end_);
        is_hover_preview = true;
    }

    for (int i = 0; i < 42; ++i) {
        const auto& cd_raw = cells[static_cast<size_t>(i)];
        const CalendarDate cd{cd_raw.y, cd_raw.m, cd_raw.d};
        const int r = i / 7;
        const int c = i % 7;
        const RectF cr{lo.grid_x + c * lo.cell_w, lo.grid_y + r * lo.cell_h, lo.cell_w, lo.cell_h};
        const float rad = std::min(cr.w, cr.h) * 0.43f;

        const bool is_range_start = (selection_mode_ == CalendarSelectionMode::Range && range_start_ && cd == *range_start_);
        const bool is_range_end = (selection_mode_ == CalendarSelectionMode::Range && range_end_ && cd == *range_end_);
        const bool in_band = (band_lo && band_hi && *band_lo <= cd && cd <= *band_hi && *band_lo != *band_hi);

        if (in_band) {
            const float bh = rad * 1.92f;
            const float by = cr.center().y - bh * 0.5f;
            Color band_col = is_hover_preview
                ? theme.color.accent.primary.withAlpha(theme.is_dark ? 0.14f : 0.10f)
                : theme.color.accent.primary_subtle;
            if (cd == *band_lo) {
                dl.drawRoundedRect({cr.center().x, by, cr.w * 0.5f, bh}, 0.0f, band_col);
            } else if (cd == *band_hi) {
                dl.drawRoundedRect({cr.x, by, cr.w * 0.5f, bh}, 0.0f, band_col);
            } else {
                const float r_left = (c == 0) ? 4.0f : 0.0f;
                const float r_right = (c == 6) ? 4.0f : 0.0f;
                dl.drawRoundedRect({cr.x, by, cr.w, bh},
                                   CornerRadii{r_left, r_right, r_right, r_left}, band_col);
            }
        }

        const bool sel = (selection_mode_ == CalendarSelectionMode::Range)
            ? (is_range_start || is_range_end)
            : (cd.year == sel_year_ && cd.month == sel_month_ && cd.day == sel_day_);
        const bool hov = (!sel && i == hovered_cell_);
        const bool is_today = (cd == today_cd);

        if (sel) {
            dl.drawCircle(cr.center(), rad, theme.color.accent.primary);
        } else if (hov) {
            dl.drawCircle(cr.center(), rad, theme.color.bg.surface_hover);
        } else if (is_today) {
            dl.drawCircle(cr.center(), rad, Color::transparent(), theme.color.border.accent_subtle, 1.0f);
        }

        const Color col = sel ? theme.color.accent.on_primary
                              : (cd_raw.in_month ? theme.color.text.primary : theme.color.text.muted.withAlpha(0.45f));
        dl.drawText(cr, std::to_string(cd.day), col, theme.typography.size_sm, FontFamilyKind::UiSans,
                    sel ? theme.typography.weight_semibold : (cd_raw.in_month ? theme.typography.weight_medium : theme.typography.weight_regular),
                    TextAlignH::Center, TextAlignV::Middle);
    }

    dl.drawRoundedRect(lo.today_r, theme.radius.xs,
                       hovered_nav_ == 2 ? theme.color.bg.surface_hover : theme.color.bg.surface_subtle,
                       theme.color.border.subtle, 1.0f);
    dl.drawText(lo.today_r, today_lbl, theme.color.text.primary, theme.typography.size_sm,
                FontFamilyKind::UiSans, theme.typography.weight_medium, TextAlignH::Center, TextAlignV::Middle);
}

} // namespace gauderio::ui
