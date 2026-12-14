#include "guik/widgets/layout/layout_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/render/offscreen_renderer.hpp"
#include "layout_internal.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

// 27. MapView (Interactive GPU Web Mercator Slippy Map)
namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kMaxMercatorLat = 85.05112878;
} // namespace

MapView::MapView(ApplicationContext* ctx) : Control(ctx) {
    clip_children_ = true;
}

Vec2D MapView::latLonToWorldPx(double lat, double lon, double zoom) noexcept {
    const double clamped_lat = std::clamp(lat, -kMaxMercatorLat, kMaxMercatorLat);
    const double world_size = 256.0 * std::pow(2.0, zoom);
    const double x = (lon + 180.0) / 360.0 * world_size;
    const double lat_rad = clamped_lat * kPi / 180.0;
    const double y = (1.0 - std::log(std::tan(lat_rad) + 1.0 / std::cos(lat_rad)) / kPi) * 0.5 * world_size;
    return {x, y};
}

Vec2D MapView::worldPxToLatLon(double wx, double wy, double zoom) noexcept {
    const double world_size = 256.0 * std::pow(2.0, zoom);
    const double lon = (wx / world_size) * 360.0 - 180.0;
    const double n = kPi - 2.0 * kPi * (wy / world_size);
    const double lat = 180.0 / kPi * std::atan(0.5 * (std::exp(n) - std::exp(-n)));
    return {std::clamp(lat, -kMaxMercatorLat, kMaxMercatorLat), std::clamp(lon, -180.0, 180.0)};
}

Vec2F MapView::latLonToScreen(double lat, double lon) const noexcept {
    const Vec2D c_world = latLonToWorldPx(lat_, lon_, zoom_);
    const Vec2D p_world = latLonToWorldPx(lat, lon, zoom_);
    const Vec2F ctr = bounds_.center();
    return {ctr.x + static_cast<float>(p_world.x - c_world.x),
            ctr.y + static_cast<float>(p_world.y - c_world.y)};
}

Vec2D MapView::screenToLatLon(Vec2F screen) const noexcept {
    const Vec2D c_world = latLonToWorldPx(lat_, lon_, zoom_);
    const Vec2F ctr = bounds_.center();
    const double wx = c_world.x + static_cast<double>(screen.x - ctr.x);
    const double wy = c_world.y + static_cast<double>(screen.y - ctr.y);
    return worldPxToLatLon(wx, wy, zoom_);
}

void MapView::setCenter(double lat, double lon, double zoom) {
    lat_ = std::clamp(lat, -kMaxMercatorLat, kMaxMercatorLat);
    lon_ = std::clamp(lon, -180.0, 180.0);
    zoom_ = std::clamp(zoom, 2.0, 19.0);
    markVisualDirty();
    onViewportChanged.emit(lat_, lon_, zoom_);
}

void MapView::setZoom(double zoom) {
    const double next = std::clamp(zoom, 2.0, 19.0);
    if (std::abs(next - zoom_) < 1e-4) return;
    zoom_ = next;
    markVisualDirty();
    onViewportChanged.emit(lat_, lon_, zoom_);
}

void MapView::fitToMarkers() {
    if (markers_.empty()) {
        if (drop_pin_) setCenter(drop_pin_->lat, drop_pin_->lon, 13.0);
        return;
    }
    if (markers_.size() == 1) {
        setCenter(markers_[0].lat, markers_[0].lon, 13.0);
        return;
    }
    double min_lat = 90.0, max_lat = -90.0, min_lon = 180.0, max_lon = -180.0;
    for (const auto& m : markers_) {
        min_lat = std::min(min_lat, m.lat);
        max_lat = std::max(max_lat, m.lat);
        min_lon = std::min(min_lon, m.lon);
        max_lon = std::max(max_lon, m.lon);
    }
    const double c_lat = (min_lat + max_lat) * 0.5;
    const double c_lon = (min_lon + max_lon) * 0.5;
    double best_z = 13.0;
    const double vw = std::max(120.0, static_cast<double>(bounds_.w) - 80.0);
    const double vh = std::max(100.0, static_cast<double>(bounds_.h) - 80.0);
    for (double z = 16.0; z >= 2.0; z -= 0.5) {
        const Vec2D p1 = latLonToWorldPx(max_lat, min_lon, z);
        const Vec2D p2 = latLonToWorldPx(min_lat, max_lon, z);
        if (std::abs(p2.x - p1.x) <= vw && std::abs(p2.y - p1.y) <= vh) {
            best_z = z;
            break;
        }
    }
    setCenter(c_lat, c_lon, best_z);
}

RectF MapView::zoomInButtonRect() const noexcept {
    if (bounds_.w < 80.0f || bounds_.h < 80.0f) return {};
    return {bounds_.right() - 38.0f, bounds_.y + 10.0f, 28.0f, 28.0f};
}

RectF MapView::zoomOutButtonRect() const noexcept {
    if (bounds_.w < 80.0f || bounds_.h < 80.0f) return {};
    return {bounds_.right() - 38.0f, bounds_.y + 42.0f, 28.0f, 28.0f};
}

void MapView::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (!enabled_) return;

    const RectF zin_r = zoomInButtonRect();
    const RectF zout_r = zoomOutButtonRect();

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (!zin_r.empty() && zin_r.contains(ev.pos)) {
            zoomIn();
            ev.consume();
            return;
        }
        if (!zout_r.empty() && zout_r.contains(ev.pos)) {
            zoomOut();
            ev.consume();
            return;
        }
        if (drop_pin_) {
            const Vec2F sp = latLonToScreen(drop_pin_->lat, drop_pin_->lon);
            const float dx = ev.pos.x - sp.x;
            const float dy = ev.pos.y - (sp.y - 20.0f);
            const bool hit_stem = std::abs(dx) <= 9.0f && ev.pos.y >= sp.y - 20.0f && ev.pos.y <= sp.y + 4.0f;
            if ((dx * dx + dy * dy <= 196.0f) || hit_stem) {
                dragging_pin_ = true;
                dragging_ = false;
                moved_during_drag_ = false;
                drag_start_pos_ = ev.pos;
                ev.consume();
                return;
            }
        }
        dragging_ = true;
        dragging_pin_ = false;
        moved_during_drag_ = false;
        drag_start_pos_ = ev.pos;
        drag_start_world_ = latLonToWorldPx(lat_, lon_, zoom_);
        ev.consume();
        return;
    }
    if (ev.kind == PointerEventKind::Move) {
        if (dragging_pin_ && drop_pin_) {
            const float dx = ev.pos.x - drag_start_pos_.x;
            const float dy = ev.pos.y - drag_start_pos_.y;
            if (dx * dx + dy * dy > 4.0f) moved_during_drag_ = true;
            const Vec2D ll = screenToLatLon({ev.pos.x, ev.pos.y + 20.0f});
            drop_pin_->lat = ll.x;
            drop_pin_->lon = ll.y;
            markVisualDirty();
            ev.consume();
            return;
        }
        int32_t next_zbtn = -1;
        if (!zin_r.empty() && zin_r.contains(ev.pos)) next_zbtn = 0;
        else if (!zout_r.empty() && zout_r.contains(ev.pos)) next_zbtn = 1;
        if (hovered_zoom_btn_ != next_zbtn) {
            hovered_zoom_btn_ = next_zbtn;
            markVisualDirty();
        }
        if (dragging_) {
            const float dx = ev.pos.x - drag_start_pos_.x;
            const float dy = ev.pos.y - drag_start_pos_.y;
            if (dx * dx + dy * dy > 16.0f) moved_during_drag_ = true;
            const double world_size = 256.0 * std::pow(2.0, zoom_);
            double nwx = std::fmod(drag_start_world_.x - static_cast<double>(dx), world_size);
            if (nwx < 0.0) nwx += world_size;
            const double nwy = std::clamp(drag_start_world_.y - static_cast<double>(dy), 0.0, world_size);
            const Vec2D ll = worldPxToLatLon(nwx, nwy, zoom_);
            lat_ = ll.x;
            lon_ = ll.y;
            markVisualDirty();
            onViewportChanged.emit(lat_, lon_, zoom_);
            ev.consume();
            return;
        }
        int32_t hov = -1;
        for (size_t i = 0; i < markers_.size(); ++i) {
            const Vec2F sp = latLonToScreen(markers_[i].lat, markers_[i].lon);
            const float dx = ev.pos.x - sp.x, dy = ev.pos.y - sp.y;
            if (dx * dx + dy * dy <= 144.0f) { hov = static_cast<int32_t>(i); break; }
        }
        if (hovered_marker_ != hov) { hovered_marker_ = hov; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_marker_ != -1 || hovered_zoom_btn_ != -1) {
            hovered_marker_ = -1;
            hovered_zoom_btn_ = -1;
            markVisualDirty();
        }
    } else if (ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left) {
        if (dragging_pin_) {
            const bool dragged = moved_during_drag_;
            dragging_pin_ = false;
            moved_during_drag_ = false;
            if (dragged && drop_pin_) {
                onDropPinDragged.emit(drop_pin_->lat, drop_pin_->lon);
            }
            ev.consume();
        } else if (dragging_) {
            const bool was_tap = !moved_during_drag_;
            dragging_ = false;
            moved_during_drag_ = false;
            if (was_tap && bounds_.contains(ev.pos) && !zin_r.contains(ev.pos) && !zout_r.contains(ev.pos)) {
                int32_t hit_m = -1;
                for (size_t i = 0; i < markers_.size(); ++i) {
                    const Vec2F sp = latLonToScreen(markers_[i].lat, markers_[i].lon);
                    const float dx = ev.pos.x - sp.x;
                    const float dy = ev.pos.y - sp.y;
                    if (dx * dx + dy * dy <= 144.0f) {
                        hit_m = static_cast<int32_t>(i);
                        break;
                    }
                }
                if (hit_m >= 0 && onMarkerClicked.slotCount() > 0) {
                    const auto& m = markers_[static_cast<size_t>(hit_m)];
                    onMarkerClicked.emit(m.lat, m.lon);
                } else {
                    const Vec2D ll = screenToLatLon(ev.pos);
                    onMapClicked.emit(ll.x, ll.y);
                }
            }
            ev.consume();
        }
    }
}

void MapView::onWheelEvent(WheelEvent& ev) {
    if (!enabled_ || !bounds_.contains(ev.pos)) return;
    const Vec2D anchor_ll = screenToLatLon(ev.pos);
    const double delta_z = (ev.scroll_delta.y > 0.0f) ? 0.5 : -0.5;
    const double next_z = std::clamp(zoom_ + delta_z, 2.0, 19.0);
    if (std::abs(next_z - zoom_) < 1e-4) { ev.consume(); return; }
    zoom_ = next_z;
    // Keep anchor_ll stationary under cursor
    const Vec2D anchor_world = latLonToWorldPx(anchor_ll.x, anchor_ll.y, zoom_);
    const Vec2F ctr = bounds_.center();
    const double cwx = anchor_world.x - static_cast<double>(ev.pos.x - ctr.x);
    const double cwy = anchor_world.y - static_cast<double>(ev.pos.y - ctr.y);
    const Vec2D new_ctr = worldPxToLatLon(cwx, cwy, zoom_);
    lat_ = new_ctr.x;
    lon_ = new_ctr.y;
    markVisualDirty();
    onViewportChanged.emit(lat_, lon_, zoom_);
    ev.consume();
}

void MapView::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    dl.pushClip(bounds_);

    // 1. Offline subtle graticule backdrop (always visible beneath or when offline)
    for (int i = 1; i < 6; ++i) {
        const float gx = bounds_.x + bounds_.w * (i / 6.0f);
        const float gy = bounds_.y + bounds_.h * (i / 6.0f);
        dl.drawLine({gx, bounds_.y}, {gx, bounds_.bottom()}, 1.0f, theme.color.border.subtle.withAlpha(0.35f));
        dl.drawLine({bounds_.x, gy}, {bounds_.right(), gy}, 1.0f, theme.color.border.subtle.withAlpha(0.35f));
    }

    // 2. Render visible 256x256 slippy-map raster tiles via pluggable IMapTileProvider
    if (provider_ && bounds_.w > 4.0f && bounds_.h > 4.0f) {
        const int z_int = std::clamp(static_cast<int>(std::floor(zoom_)), 2, 19);
        const double tile_scale = std::pow(2.0, zoom_ - static_cast<double>(z_int));
        const float tile_px = static_cast<float>(256.0 * tile_scale);
        const int max_tile = 1 << z_int;

        const Vec2D c_world = latLonToWorldPx(lat_, lon_, zoom_);
        const Vec2F ctr = bounds_.center();
        const double left_w = c_world.x - static_cast<double>(bounds_.w) * 0.5;
        const double top_w  = c_world.y - static_cast<double>(bounds_.h) * 0.5;
        const double right_w = left_w + static_cast<double>(bounds_.w);
        const double bot_w   = top_w + static_cast<double>(bounds_.h);

        const int tx_min = static_cast<int>(std::floor(left_w / tile_px));
        const int tx_max = static_cast<int>(std::floor(right_w / tile_px));
        const int ty_min = std::max(0, static_cast<int>(std::floor(top_w / tile_px)));
        const int ty_max = std::min(max_tile - 1, static_cast<int>(std::floor(bot_w / tile_px)));

        for (int ty = ty_min; ty <= ty_max; ++ty) {
            for (int tx = tx_min; tx <= tx_max; ++tx) {
                const int wrapped_x = ((tx % max_tile) + max_tile) % max_tile;
                const float sx = ctr.x + static_cast<float>(static_cast<double>(tx) * tile_px - c_world.x);
                const float sy = ctr.y + static_cast<float>(static_cast<double>(ty) * tile_px - c_world.y);
                const RectF tr{std::floor(sx), std::floor(sy), std::ceil(tile_px) + 0.5f, std::ceil(tile_px) + 0.5f};

                const TextureHandle tex = provider_->getTileTexture(z_int, wrapped_x, ty);
                if (tex != 0) {
                    dl.drawImage(tr, tex, 0.0f);
                } else {
                    provider_->requestTile(z_int, wrapped_x, ty);
                }
            }
        }
    }

    // 2b. Optional route polyline connecting anchors / GPX track
    if (route_path_.size() >= 2) {
        const Color route_col = theme.color.accent.primary.withAlpha(0.82f);
        for (size_t i = 1; i < route_path_.size(); ++i) {
            const Vec2F a = latLonToScreen(route_path_[i - 1].lat, route_path_[i - 1].lon);
            const Vec2F b = latLonToScreen(route_path_[i].lat, route_path_[i].lon);
            if (!route_dashed_) {
                dl.drawLine(a, b, 2.5f, route_col);
                continue;
            }
            const float dx = b.x - a.x;
            const float dy = b.y - a.y;
            const float len = std::hypot(dx, dy);
            if (len < 1.0f) continue;
            constexpr float kDash = 7.0f;
            constexpr float kGap = 5.0f;
            const float ux = dx / len;
            const float uy = dy / len;
            for (float d = 0.0f; d < len; d += (kDash + kGap)) {
                const float d1 = std::min(len, d + kDash);
                dl.drawLine({a.x + ux * d, a.y + uy * d},
                            {a.x + ux * d1, a.y + uy * d1},
                            2.25f, route_col);
            }
        }
    }

    // 3. Clustered file markers (SDF circles)
    for (size_t i = 0; i < markers_.size(); ++i) {
        const auto& m = markers_[i];
        const Vec2F sp = latLonToScreen(m.lat, m.lon);
        if (sp.x < bounds_.x - 16.0f || sp.x > bounds_.right() + 16.0f ||
            sp.y < bounds_.y - 16.0f || sp.y > bounds_.bottom() + 16.0f) {
            continue;
        }
        const bool hov = (static_cast<int32_t>(i) == hovered_marker_);
        const Color fill = m.pending ? theme.color.accent.primary : theme.color.status.info;
        const Color rim  = m.pending ? theme.color.accent.on_primary : theme.color.status.on_info;
        dl.drawCircle(sp, hov ? 9.5f : 7.5f, fill, rim, 2.0f);
    }

    // Legacy GeoPin list compatibility
    for (const auto& p : pins_) {
        const Vec2F sp = latLonToScreen(p.lat, p.lon);
        dl.drawCircle(sp, 6.5f, theme.color.accent.primary, Color::white(), 1.5f);
    }

    // 4. Interactive drop pin drawn above markers
    if (drop_pin_) {
        const Vec2F sp = latLonToScreen(drop_pin_->lat, drop_pin_->lon);
        dl.drawLine({sp.x, sp.y - 12.0f}, {sp.x, sp.y}, 3.0f, theme.color.status.danger);
        dl.drawCircle({sp.x, sp.y - 20.0f}, 9.5f, theme.color.status.danger, Color::white(), 2.5f);
    }

    // 5. Hovered marker tooltip
    if (hovered_marker_ >= 0 && static_cast<size_t>(hovered_marker_) < markers_.size()) {
        const auto& m = markers_[static_cast<size_t>(hovered_marker_)];
        const Vec2F sp = latLonToScreen(m.lat, m.lon);
        const bool is_pt = (ctx_ && ctx_->i18n().locale().rfind("pt", 0) == 0);
        const std::string unit_lbl = is_pt ? (m.count == 1 ? " arquivo" : " arquivos")
                                           : (m.count == 1 ? " file" : " files");
        std::string text = m.label.empty()
            ? (std::to_string(m.count) + unit_lbl)
            : (m.label + " — " + std::to_string(m.count) + unit_lbl);
        const float tw = std::clamp(static_cast<float>(text.size()) * 6.8f + 18.0f, 96.0f, 260.0f);
        const RectF tip{std::clamp(sp.x - tw * 0.5f, bounds_.x + 6.0f, bounds_.right() - tw - 6.0f),
                        std::max(bounds_.y + 6.0f, sp.y - 34.0f), tw, 24.0f};
        dl.drawRoundedRect(tip, theme.radius.xs, theme.color.bg.tooltip, theme.color.border.subtle, 1.0f);
        dl.drawText(tip, text, Color::white(), theme.typography.size_xs, FontFamilyKind::UiSans, 500,
                    TextAlignH::Center, TextAlignV::Middle);
    }

    // 5b. Floating visual zoom controls ([+] / [-]) in top-right corner
    const RectF zin_r = zoomInButtonRect();
    const RectF zout_r = zoomOutButtonRect();
    if (!zin_r.empty() && !zout_r.empty()) {
        dl.drawShadow(zin_r, CornerRadii::all(theme.radius.xs), theme.elevation.sm_blur, {0.0f, 2.0f}, theme.elevation.shadow_color);
        dl.drawRoundedRect(zin_r, theme.radius.xs,
                           hovered_zoom_btn_ == 0 ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated,
                           hovered_zoom_btn_ == 0 ? theme.color.accent.primary : theme.color.border.def, 1.0f);
        dl.drawSvgIcon(zin_r.inset(Insets::all(7.0f)), "plus",
                       hovered_zoom_btn_ == 0 ? theme.color.accent.primary : theme.color.text.primary);

        dl.drawShadow(zout_r, CornerRadii::all(theme.radius.xs), theme.elevation.sm_blur, {0.0f, 2.0f}, theme.elevation.shadow_color);
        dl.drawRoundedRect(zout_r, theme.radius.xs,
                           hovered_zoom_btn_ == 1 ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated,
                           hovered_zoom_btn_ == 1 ? theme.color.accent.primary : theme.color.border.def, 1.0f);
        dl.drawSvgIcon(zout_r.inset(Insets::all(7.0f)), "minus",
                       hovered_zoom_btn_ == 1 ? theme.color.accent.primary : theme.color.text.primary);
    }

    // 6. Coordinates + attribution bar
    std::ostringstream gps;
    gps << std::fixed << std::setprecision(4) << lat_ << ", " << lon_ << "  (z" << std::setprecision(1) << zoom_ << ")";
    const RectF coord_pill{bounds_.x + 8.0f, bounds_.bottom() - 26.0f, 196.0f, 20.0f};
    dl.drawRoundedRect(coord_pill, theme.radius.xs, theme.color.bg.canvas.withAlpha(0.82f), theme.color.border.subtle, 1.0f);
    dl.drawText(coord_pill, gps.str(), theme.color.text.secondary, 10.0f, FontFamilyKind::DisplayMono,
                400, TextAlignH::Center, TextAlignV::Middle);

    if (!attribution_.empty()) {
        const float aw = std::min(bounds_.w - 220.0f, static_cast<float>(attribution_.size()) * 6.0f + 16.0f);
        if (aw > 60.0f) {
            const RectF attr_pill{bounds_.right() - aw - 8.0f, bounds_.bottom() - 26.0f, aw, 20.0f};
            dl.drawRoundedRect(attr_pill, theme.radius.xs, theme.color.bg.canvas.withAlpha(0.82f),
                               theme.color.border.subtle, 1.0f);
            dl.drawText(attr_pill, attribution_, theme.color.text.muted, 9.5f, FontFamilyKind::UiSans,
                        400, TextAlignH::Center, TextAlignV::Middle);
        }
    }

    dl.popClip();
}

} // namespace gauderio::ui
