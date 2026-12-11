#include "guik/widgets/layout/node_graph_canvas.hpp"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <chrono>
#include <cmath>

namespace gauderio::ui {

namespace {

float distPointToSegment(Vec2F p, Vec2F a, Vec2F b) noexcept {
    const Vec2F ab{b.x - a.x, b.y - a.y};
    const Vec2F ap{p.x - a.x, p.y - a.y};
    const float denom = ab.x * ab.x + ab.y * ab.y;
    const float t = (denom > 1e-5f) ? std::clamp((ap.x * ab.x + ap.y * ab.y) / denom, 0.0f, 1.0f) : 0.0f;
    const float dx = p.x - (a.x + ab.x * t);
    const float dy = p.y - (a.y + ab.y * t);
    return std::sqrt(dx * dx + dy * dy);
}

Vec2F evalCubicBezier(Vec2F p0, Vec2F p1, Vec2F p2, Vec2F p3, float t) noexcept {
    const float u = 1.0f - t;
    const float tt = t * t;
    const float uu = u * u;
    const float uuu = uu * u;
    const float ttt = tt * t;
    return {
        uuu * p0.x + 3.0f * uu * t * p1.x + 3.0f * u * tt * p2.x + ttt * p3.x,
        uuu * p0.y + 3.0f * uu * t * p1.y + 3.0f * u * tt * p2.y + ttt * p3.y
    };
}

double nowSeconds() noexcept {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
}

} // namespace

NodeGraphCanvas::NodeGraphCanvas(ApplicationContext* ctx) : Control(ctx) {
    clip_children_ = true;
}

void NodeGraphCanvas::setNodes(std::vector<GraphNodeDesc> nodes) {
    nodes_ = std::move(nodes);
    markVisualDirty();
}

void NodeGraphCanvas::setEdges(std::vector<GraphEdgeDesc> edges) {
    edges_ = std::move(edges);
    markVisualDirty();
}

void NodeGraphCanvas::setSelectedNode(uint64_t node_id, bool emit_signal) {
    for (auto& n : nodes_) n.selected = (node_id != 0 && n.id == node_id);
    if (node_id != 0) {
        for (auto& e : edges_) e.selected = false;
    }
    markVisualDirty();
    if (emit_signal) onNodeSelected.emit(node_id);
}

uint64_t NodeGraphCanvas::selectedNodeId() const noexcept {
    for (const auto& n : nodes_) {
        if (n.selected) return n.id;
    }
    return 0;
}

std::vector<uint64_t> NodeGraphCanvas::selectedNodeIds() const {
    std::vector<uint64_t> out;
    for (const auto& n : nodes_) {
        if (n.selected) out.push_back(n.id);
    }
    return out;
}

uint64_t NodeGraphCanvas::selectedEdgeId() const noexcept {
    for (const auto& e : edges_) {
        if (e.selected) return e.id;
    }
    return 0;
}

void NodeGraphCanvas::fitToContent() {
    if (nodes_.empty()) {
        resetView();
        return;
    }
    float minX = nodes_.front().pos.x;
    float minY = nodes_.front().pos.y;
    float maxX = nodes_.front().pos.x + nodes_.front().size.x;
    float maxY = nodes_.front().pos.y + nodes_.front().size.y;
    for (const auto& n : nodes_) {
        minX = std::min(minX, n.pos.x);
        minY = std::min(minY, n.pos.y);
        maxX = std::max(maxX, n.pos.x + n.size.x);
        maxY = std::max(maxY, n.pos.y + n.size.y);
    }
    const float cw = std::max(100.0f, maxX - minX);
    const float ch = std::max(80.0f, maxY - minY);
    const float pad = 56.0f;
    const float vw = std::max(240.0f, bounds_.w);
    const float vh = std::max(180.0f, bounds_.h);
    const float availW = std::max(160.0f, vw - pad * 2.0f);
    const float availH = std::max(120.0f, vh - pad * 2.0f);
    zoom_ = std::clamp(std::min(availW / cw, availH / ch), 0.25f, 1.25f);
    const float cx = (minX + maxX) * 0.5f;
    const float cy = (minY + maxY) * 0.5f;
    pan_.x = vw * 0.5f - cx * zoom_;
    pan_.y = vh * 0.5f - cy * zoom_;
    markVisualDirty();
}

Vec2F NodeGraphCanvas::worldToScreen(Vec2F w) const noexcept {
    return {bounds_.x + pan_.x + w.x * zoom_, bounds_.y + pan_.y + w.y * zoom_};
}

Vec2F NodeGraphCanvas::screenToWorld(Vec2F s) const noexcept {
    const float inv = (zoom_ > 1e-4f) ? (1.0f / zoom_) : 1.0f;
    return {(s.x - bounds_.x - pan_.x) * inv, (s.y - bounds_.y - pan_.y) * inv};
}

RectF NodeGraphCanvas::nodeScreenRect(const GraphNodeDesc& n) const noexcept {
    const Vec2F sp = worldToScreen(n.pos);
    return {sp.x, sp.y, n.size.x * zoom_, n.size.y * zoom_};
}

Vec2F NodeGraphCanvas::portScreenPos(const GraphNodeDesc& n, size_t idx, bool is_output) const noexcept {
    const RectF nr = nodeScreenRect(n);
    const float header_h = 28.0f * zoom_;
    const float row_h = 19.0f * zoom_;
    const float y = nr.y + header_h + (static_cast<float>(idx) + 0.5f) * row_h;
    return {is_output ? nr.right() : nr.x, std::min(y, nr.bottom() - 10.0f * zoom_)};
}

std::optional<Vec2F> NodeGraphCanvas::findPortScreenPos(uint64_t node_id, std::string_view port_id, bool is_output) const noexcept {
    for (const auto& n : nodes_) {
        if (n.id != node_id) continue;
        const auto& ports = is_output ? n.outputs : n.inputs;
        for (size_t i = 0; i < ports.size(); ++i) {
            if (ports[i].id == port_id) {
                return portScreenPos(n, i, is_output);
            }
        }
        if (!ports.empty()) {
            return portScreenPos(n, 0, is_output);
        }
        const RectF nr = nodeScreenRect(n);
        return Vec2F{is_output ? nr.right() : nr.x, nr.center().y};
    }
    return std::nullopt;
}

std::optional<NodeGraphCanvas::PortHit> NodeGraphCanvas::hitPort(Vec2F p) const noexcept {
    const float r = std::max(8.5f, 9.5f * zoom_);
    const float r2 = r * r;
    for (auto it = nodes_.rbegin(); it != nodes_.rend(); ++it) {
        for (size_t i = 0; i < it->outputs.size(); ++i) {
            const Vec2F sp = portScreenPos(*it, i, true);
            const float dx = p.x - sp.x, dy = p.y - sp.y;
            if (dx * dx + dy * dy <= r2) {
                return PortHit{it->id, it->outputs[i].id, true, it->outputs[i].kind, sp};
            }
        }
        for (size_t i = 0; i < it->inputs.size(); ++i) {
            const Vec2F sp = portScreenPos(*it, i, false);
            const float dx = p.x - sp.x, dy = p.y - sp.y;
            if (dx * dx + dy * dy <= r2) {
                return PortHit{it->id, it->inputs[i].id, false, it->inputs[i].kind, sp};
            }
        }
    }
    return std::nullopt;
}

uint64_t NodeGraphCanvas::hitEdge(Vec2F p) const noexcept {
    constexpr int kSteps = 12;
    const float tol = 7.0f;
    for (const auto& e : edges_) {
        const auto a = findPortScreenPos(e.src_node, e.src_port, true);
        const auto b = findPortScreenPos(e.dst_node, e.dst_port, false);
        if (!a || !b) continue;
        const float dx = std::max(40.0f * zoom_, std::abs(b->x - a->x) * 0.45f);
        const Vec2F c1{a->x + dx, a->y};
        const Vec2F c2{b->x - dx, b->y};
        Vec2F prev = *a;
        for (int s = 1; s <= kSteps; ++s) {
            const Vec2F cur = evalCubicBezier(*a, c1, c2, *b, static_cast<float>(s) / kSteps);
            if (distPointToSegment(p, prev, cur) <= tol) return e.id;
            prev = cur;
        }
    }
    return 0;
}

Color NodeGraphCanvas::portColor(GraphPortKind kind, const ThemeTokens& theme) noexcept {
    switch (kind) {
        case GraphPortKind::Audio:      return theme.color.accent.primary;
        case GraphPortKind::Modulation: return theme.color.accent.secondary;
        case GraphPortKind::Control:    return theme.color.status.info;
        case GraphPortKind::Midi:       return theme.color.status.success;
    }
    return theme.color.accent.primary;
}

void NodeGraphCanvas::onWheelEvent(WheelEvent& ev) {
    if (!bounds_.contains(ev.pos)) return;
    const Vec2F before = screenToWorld(ev.pos);
    const float factor = (ev.scroll_delta.y > 0.0f) ? 1.12f : 0.89f;
    zoom_ = std::clamp(zoom_ * factor, 0.35f, 2.5f);
    pan_.x = (ev.pos.x - bounds_.x) - before.x * zoom_;
    pan_.y = (ev.pos.y - bounds_.y) - before.y * zoom_;
    markVisualDirty();
    ev.consume();
}

void NodeGraphCanvas::onKeyEvent(KeyEvent& ev) {
    if (!ev.pressed) return;
    if (ev.scancode == SDL_SCANCODE_DELETE || ev.scancode == SDL_SCANCODE_BACKSPACE) {
        uint64_t nid = selectedNodeId();
        if (nid != 0) {
            bool canDelete = true;
            for (const auto& n : nodes_) {
                if (n.id == nid) {
                    canDelete = n.deletable;
                    break;
                }
            }
            if (!canDelete) nid = 0;
        }
        const uint64_t eid = selectedEdgeId();
        if (nid != 0 || eid != 0) {
            onDeleteRequested.emit(nid, eid);
            ev.consume();
        }
    }
}

void NodeGraphCanvas::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (!enabled_) return;

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Right) {
        uint64_t hit_id = 0;
        for (auto it = nodes_.rbegin(); it != nodes_.rend(); ++it) {
            if (nodeScreenRect(*it).contains(ev.pos)) { hit_id = it->id; break; }
        }
        onContextMenuRequested.emit(hit_id, screenToWorld(ev.pos));
        ev.consume();
        return;
    }

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Middle) {
        panning_ = true;
        pan_drag_start_ = ev.pos;
        pan_origin_ = pan_;
        ev.consume();
        return;
    }

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        // 1. Port hit -> begin interactive typed Bezier cable drag
        if (auto ph = hitPort(ev.pos)) {
            cable_src_ = *ph;
            cable_pointer_screen_ = ev.pos;
            markVisualDirty();
            ev.consume();
            return;
        }

        // 2. Node hit -> select / multi-select (Shift) / double-click & begin drag
        for (auto it = nodes_.rbegin(); it != nodes_.rend(); ++it) {
            if (nodeScreenRect(*it).contains(ev.pos)) {
                const uint64_t nid = it->id;
                const bool shift_held = hasMod(ev.mods, KeyMod::Shift);
                if (shift_held) {
                    it->selected = !it->selected;
                } else if (!it->selected) {
                    for (auto& o : nodes_) o.selected = false;
                    it->selected = true;
                }
                for (auto& e : edges_) e.selected = false;

                dragging_node_id_ = nid;
                const Vec2F wp = screenToWorld(ev.pos);
                node_drag_offset_world_ = {wp.x - it->pos.x, wp.y - it->pos.y};
                multi_drag_starts_.clear();
                for (const auto& n : nodes_) {
                    if (n.selected) multi_drag_starts_.emplace_back(n.id, n.pos);
                }
                onNodeSelected.emit(nid);

                const double t = nowSeconds();
                const float d2 = (ev.pos.x - last_click_pos_.x) * (ev.pos.x - last_click_pos_.x) +
                                 (ev.pos.y - last_click_pos_.y) * (ev.pos.y - last_click_pos_.y);
                if (last_click_node_id_ == nid && (t - last_click_time_s_) < 0.38 && d2 < 64.0f && !shift_held) {
                    last_click_node_id_ = 0;
                    dragging_node_id_ = 0;
                    onNodeDoubleClicked.emit(nid);
                } else {
                    last_click_node_id_ = nid;
                    last_click_time_s_ = t;
                    last_click_pos_ = ev.pos;
                }

                markVisualDirty();
                ev.consume();
                return;
            }
        }

        // 3. Edge hit -> select edge
        if (const uint64_t eid = hitEdge(ev.pos); eid != 0) {
            for (auto& o : nodes_) o.selected = false;
            for (auto& e : edges_) e.selected = (e.id == eid);
            onEdgeSelected.emit(eid);
            markVisualDirty();
            ev.consume();
            return;
        }

        // 4. Background: Shift+Left -> marquee box select; plain Left -> pan & clear selection
        if (!hasMod(ev.mods, KeyMod::Shift)) {
            for (auto& o : nodes_) o.selected = false;
            for (auto& e : edges_) e.selected = false;
            onNodeSelected.emit(0);
            panning_ = true;
            pan_drag_start_ = ev.pos;
            pan_origin_ = pan_;
        } else {
            marquee_selecting_ = true;
            marquee_start_ = ev.pos;
            marquee_end_ = ev.pos;
        }
        markVisualDirty();
        ev.consume();
    } else if (ev.kind == PointerEventKind::Move) {
        if (cable_src_.has_value()) {
            cable_pointer_screen_ = ev.pos;
            markVisualDirty();
            ev.consume();
            return;
        }
        if (marquee_selecting_) {
            marquee_end_ = ev.pos;
            const RectF box{
                std::min(marquee_start_.x, marquee_end_.x),
                std::min(marquee_start_.y, marquee_end_.y),
                std::abs(marquee_end_.x - marquee_start_.x),
                std::abs(marquee_end_.y - marquee_start_.y)
            };
            for (auto& n : nodes_) {
                const RectF nr = nodeScreenRect(n);
                const bool hit = !(nr.right() < box.x || nr.x > box.right() ||
                                   nr.bottom() < box.y || nr.y > box.bottom());
                n.selected = hit;
            }
            markVisualDirty();
            ev.consume();
            return;
        }
        if (dragging_node_id_ != 0) {
            const Vec2F wp = screenToWorld(ev.pos);
            Vec2F anchorStart{};
            bool foundAnchor = false;
            for (const auto& [sid, spos] : multi_drag_starts_) {
                if (sid == dragging_node_id_) { anchorStart = spos; foundAnchor = true; break; }
            }
            if (foundAnchor) {
                const float snappedX = std::round((wp.x - node_drag_offset_world_.x) / 8.0f) * 8.0f;
                const float snappedY = std::round((wp.y - node_drag_offset_world_.y) / 8.0f) * 8.0f;
                const Vec2F delta{snappedX - anchorStart.x, snappedY - anchorStart.y};
                for (auto& n : nodes_) {
                    for (const auto& [sid, spos] : multi_drag_starts_) {
                        if (n.id == sid) {
                            n.pos = {spos.x + delta.x, spos.y + delta.y};
                            onNodeMoved.emit(n.id, n.pos);
                            break;
                        }
                    }
                }
                markVisualDirty();
                ev.consume();
                return;
            }
        }
        if (panning_) {
            pan_.x = pan_origin_.x + (ev.pos.x - pan_drag_start_.x);
            pan_.y = pan_origin_.y + (ev.pos.y - pan_drag_start_.y);
            markVisualDirty();
            ev.consume();
            return;
        }
        uint64_t next_hov = 0;
        for (auto it = nodes_.rbegin(); it != nodes_.rend(); ++it) {
            if (nodeScreenRect(*it).contains(ev.pos)) { next_hov = it->id; break; }
        }
        if (hovered_node_id_ != next_hov) { hovered_node_id_ = next_hov; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_node_id_ != 0) { hovered_node_id_ = 0; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Up) {
        if (cable_src_.has_value()) {
            if (auto dst = hitPort(ev.pos)) {
                const bool kindCompat = (dst->kind == cable_src_->kind) ||
                                        (dst->kind == GraphPortKind::Control && cable_src_->kind == GraphPortKind::Modulation) ||
                                        (dst->kind == GraphPortKind::Modulation && cable_src_->kind == GraphPortKind::Control);
                if (dst->node_id != cable_src_->node_id && dst->is_output != cable_src_->is_output && kindCompat) {
                    const auto& out_p = cable_src_->is_output ? *cable_src_ : *dst;
                    const auto& in_p  = cable_src_->is_output ? *dst : *cable_src_;
                    onConnectionRequested.emit(out_p.node_id, out_p.port_id, in_p.node_id, in_p.port_id);
                }
            }
            cable_src_.reset();
            markVisualDirty();
            ev.consume();
        }
        if (marquee_selecting_) {
            marquee_selecting_ = false;
            const auto sel = selectedNodeIds();
            onNodeSelected.emit(sel.empty() ? 0 : sel.front());
            markVisualDirty();
            ev.consume();
        }
        if (dragging_node_id_ != 0) {
            for (const auto& [sid, oldPos] : multi_drag_starts_) {
                for (const auto& n : nodes_) {
                    if (n.id == sid && (n.pos.x != oldPos.x || n.pos.y != oldPos.y)) {
                        onNodeMoveCommitted.emit(n.id, oldPos, n.pos);
                        break;
                    }
                }
            }
            dragging_node_id_ = 0;
            multi_drag_starts_.clear();
            ev.consume();
        }
        panning_ = false;
    }
}

void NodeGraphCanvas::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.canvas, theme.color.border.subtle, 1.0f);
    dl.pushClip(bounds_);

    // Infinite pan/zoom studio dot/line grid
    const float step = std::max(12.0f, 32.0f * zoom_);
    const float ox = std::fmod(pan_.x, step);
    const float oy = std::fmod(pan_.y, step);
    for (float x = bounds_.x + ox; x < bounds_.right(); x += step) {
        if (x >= bounds_.x) dl.drawLine({x, bounds_.y}, {x, bounds_.bottom()}, 1.0f, theme.color.music.grid_beat);
    }
    for (float y = bounds_.y + oy; y < bounds_.bottom(); y += step) {
        if (y >= bounds_.y) dl.drawLine({bounds_.x, y}, {bounds_.right(), y}, 1.0f, theme.color.music.grid_beat);
    }

    // 1. Connections (typed Bezier patch cables)
    for (const auto& e : edges_) {
        const auto a = findPortScreenPos(e.src_node, e.src_port, true);
        const auto b = findPortScreenPos(e.dst_node, e.dst_port, false);
        if (!a || !b) continue;
        const float dx = std::max(40.0f * zoom_, std::abs(b->x - a->x) * 0.45f);
        const Color baseCol = portColor(e.kind, theme);
        const Color col = e.selected ? theme.color.text.primary : baseCol.withAlpha(0.82f);
        dl.drawBezier(*a, {a->x + dx, a->y}, {b->x - dx, b->y}, *b,
                      (e.selected ? 3.0f : 2.1f) * std::clamp(zoom_, 0.7f, 1.5f), col);
        if (!e.label.empty() && zoom_ > 0.65f) {
            const Vec2F mid = evalCubicBezier(*a, {a->x + dx, a->y}, {b->x - dx, b->y}, *b, 0.5f);
            const RectF pill{mid.x - 42.0f * zoom_, mid.y - 9.0f * zoom_, 84.0f * zoom_, 18.0f * zoom_};
            dl.drawRoundedRect(pill, theme.radius.xs, theme.color.bg.surface_elevated.withAlpha(0.92f),
                               e.selected ? theme.color.accent.primary : theme.color.border.subtle, 1.0f);
            dl.drawText(pill, e.label, theme.color.text.secondary,
                        std::max(7.5f, 10.0f * zoom_), FontFamilyKind::DisplayMono, 500,
                        TextAlignH::Center, TextAlignV::Middle);
        }
    }

    // Active drag cable preview
    if (cable_src_.has_value()) {
        const Vec2F a = cable_src_->screen_pos;
        const Vec2F b = cable_pointer_screen_;
        const float sign = cable_src_->is_output ? 1.0f : -1.0f;
        const float dx = std::max(40.0f * zoom_, std::abs(b.x - a.x) * 0.45f) * sign;
        dl.drawBezier(a, {a.x + dx, a.y}, {b.x - dx, b.y}, b, 2.4f, portColor(cable_src_->kind, theme));
    }

    // 2. Nodes
    const auto& pal = theme.color.music.curve_band_palette;
    for (const auto& n : nodes_) {
        const RectF nr = nodeScreenRect(n);
        if (nr.right() < bounds_.x || nr.x > bounds_.right() ||
            nr.bottom() < bounds_.y || nr.y > bounds_.bottom()) {
            continue;
        }
        const Color cat_col = n.accent_override.value_or(pal[n.category_index % pal.size()]);
        const bool hov = (n.id == hovered_node_id_);
        const float alpha = n.bypassed ? theme.effect.opacity_disabled : 1.0f;

        if (n.is_group_node) {
            dl.drawRoundedRect({nr.x - 3.0f * zoom_, nr.y - 3.0f * zoom_, nr.w + 6.0f * zoom_, nr.h + 6.0f * zoom_},
                               theme.radius.sm + 2.0f, Color::transparent(),
                               cat_col.withAlpha(0.35f * alpha), 1.2f);
        }

        dl.drawShadow(nr, CornerRadii::all(theme.radius.sm), theme.elevation.sm_blur,
                      {0.0f, 3.0f}, theme.elevation.shadow_color);
        dl.drawRoundedRect(nr, theme.radius.sm,
                           theme.color.bg.surface_elevated.withAlpha(alpha),
                           n.selected ? theme.color.accent.primary
                                      : (hov ? theme.color.border.strong : theme.color.border.subtle),
                           n.selected ? 2.0f : 1.0f);

        // Top category header bar
        const float hdr_h = 26.0f * zoom_;
        dl.drawRoundedRect({nr.x, nr.y, nr.w, hdr_h}, CornerRadii::top(theme.radius.sm),
                           cat_col.withAlpha(0.24f * alpha));
        dl.drawRoundedRect({nr.x, nr.y, nr.w, 3.0f}, CornerRadii::top(theme.radius.sm), cat_col.withAlpha(alpha));

        float titleLeft = nr.x + 8.0f * zoom_;
        if (!n.icon_name.empty()) {
            const float isz = 13.0f * zoom_;
            dl.drawSvgIcon({titleLeft, nr.y + 3.0f + (hdr_h - 3.0f - isz) * 0.5f, isz, isz},
                           n.icon_name, cat_col.withAlpha(alpha));
            titleLeft += isz + 6.0f * zoom_;
        }

        float titleRight = nr.right() - 8.0f * zoom_;
        if (n.is_group_node && n.child_count > 0) {
            const float bw = 28.0f * zoom_;
            const RectF badge{titleRight - bw, nr.y + 6.0f * zoom_, bw, 16.0f * zoom_};
            dl.drawRoundedRect(badge, theme.radius.xs, cat_col.withAlpha(0.28f), cat_col.withAlpha(0.6f), 1.0f);
            dl.drawText(badge, std::to_string(n.child_count), theme.color.text.primary,
                        std::max(7.5f, 9.5f * zoom_), FontFamilyKind::DisplayMono, 600,
                        TextAlignH::Center, TextAlignV::Middle);
            titleRight -= bw + 4.0f * zoom_;
        } else if (n.muted || n.soloed || n.bypassed) {
            const float bw = 22.0f * zoom_;
            const RectF badge{titleRight - bw, nr.y + 6.0f * zoom_, bw, 16.0f * zoom_};
            const Color bCol = n.soloed ? theme.color.status.warning
                                        : (n.muted ? theme.color.status.danger : theme.color.text.muted);
            dl.drawRoundedRect(badge, theme.radius.xs, bCol.withAlpha(0.24f), bCol, 1.0f);
            dl.drawText(badge, n.soloed ? "S" : (n.muted ? "M" : "BYP"), bCol,
                        std::max(7.0f, 8.5f * zoom_), FontFamilyKind::DisplayMono, 700,
                        TextAlignH::Center, TextAlignV::Middle);
            titleRight -= bw + 4.0f * zoom_;
        }

        dl.drawText({titleLeft, nr.y + 3.0f, std::max(24.0f, titleRight - titleLeft), hdr_h - 3.0f},
                    n.title, theme.color.text.primary.withAlpha(alpha),
                    std::max(8.5f, theme.typography.size_xs * zoom_), FontFamilyKind::UiSans,
                    theme.typography.weight_semibold, TextAlignH::Left, TextAlignV::Middle);

        // Input & output typed ports
        const float pr = std::max(3.8f, 5.0f * zoom_);
        for (size_t i = 0; i < n.inputs.size(); ++i) {
            const Vec2F sp = portScreenPos(n, i, false);
            const Color pCol = portColor(n.inputs[i].kind, theme);
            const bool compat = cable_src_.has_value() && cable_src_->is_output &&
                                cable_src_->node_id != n.id && cable_src_->kind == n.inputs[i].kind;
            if (compat) dl.drawCircle(sp, pr * 1.65f, pCol.withAlpha(0.25f));
            dl.drawCircle(sp, pr, theme.color.bg.surface, pCol, 1.7f);
            dl.drawText({nr.x + 10.0f * zoom_, sp.y - 8.0f * zoom_, nr.w * 0.44f, 16.0f * zoom_},
                        n.inputs[i].label, theme.color.text.secondary.withAlpha(alpha),
                        std::max(7.5f, (theme.typography.size_xs - 1.0f) * zoom_), FontFamilyKind::UiSans);
        }
        for (size_t i = 0; i < n.outputs.size(); ++i) {
            const Vec2F sp = portScreenPos(n, i, true);
            const Color pCol = portColor(n.outputs[i].kind, theme);
            const bool compat = cable_src_.has_value() && !cable_src_->is_output &&
                                cable_src_->node_id != n.id && cable_src_->kind == n.outputs[i].kind;
            if (compat) dl.drawCircle(sp, pr * 1.65f, pCol.withAlpha(0.25f));
            dl.drawCircle(sp, pr, pCol, theme.color.bg.surface, 1.5f);
            dl.drawText({nr.center().x, sp.y - 8.0f * zoom_, nr.w * 0.5f - 10.0f * zoom_, 16.0f * zoom_},
                        n.outputs[i].label, theme.color.text.secondary.withAlpha(alpha),
                        std::max(7.5f, (theme.typography.size_xs - 1.0f) * zoom_), FontFamilyKind::UiSans,
                        400, TextAlignH::Right, TextAlignV::Middle);
        }

        if (!n.summary.empty()) {
            dl.drawText({nr.x + 8.0f * zoom_, nr.bottom() - 32.0f * zoom_, nr.w - 16.0f * zoom_, 14.0f * zoom_},
                        n.summary, theme.color.text.secondary.withAlpha(alpha),
                        std::max(7.5f, (theme.typography.size_xs - 1.0f) * zoom_), FontFamilyKind::UiSans,
                        400, TextAlignH::Left, TextAlignV::Middle);
        }

        if (!n.subtitle.empty()) {
            dl.drawText({nr.x + 8.0f * zoom_, nr.bottom() - 17.0f * zoom_, nr.w - 16.0f * zoom_, 14.0f * zoom_},
                        n.subtitle, theme.color.text.muted.withAlpha(alpha),
                        std::max(7.0f, (theme.typography.size_xs - 1.5f) * zoom_), FontFamilyKind::DisplayMono,
                        400, TextAlignH::Left, TextAlignV::Middle);
        }
    }

    if (marquee_selecting_) {
        const RectF box{
            std::min(marquee_start_.x, marquee_end_.x),
            std::min(marquee_start_.y, marquee_end_.y),
            std::abs(marquee_end_.x - marquee_start_.x),
            std::abs(marquee_end_.y - marquee_start_.y)
        };
        dl.drawRoundedRect(box, 2.0f, theme.color.accent.primary.withAlpha(0.12f),
                           theme.color.accent.primary, 1.2f);
    }

    dl.popClip();
}

} // namespace gauderio::ui
