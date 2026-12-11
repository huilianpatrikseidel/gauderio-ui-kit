#include "guik/render/svg_cache.hpp"
#include "guik_embedded_assets.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

namespace gauderio::ui {

namespace {

constexpr float kPi = 3.14159265358979323846f;

std::string_view canonicalIconName(std::string_view name) noexcept {
    if (name == "x" || name == "dismiss") return "close";
    return name;
}

float sdSegment(Vec2F p, Vec2F a, Vec2F b) noexcept {
    const Vec2F pa = p - a;
    const Vec2F ba = b - a;
    const float denom = ba.x * ba.x + ba.y * ba.y;
    const float h = (denom > 1e-6f) ? std::clamp((pa.x * ba.x + pa.y * ba.y) / denom, 0.0f, 1.0f) : 0.0f;
    const Vec2F diff = {pa.x - ba.x * h, pa.y - ba.y * h};
    return std::sqrt(diff.x * diff.x + diff.y * diff.y);
}

struct SvgSubpath {
    std::vector<Vec2F> pts;
    bool closed{false};
};

struct SvgShape {
    std::vector<SvgSubpath> subpaths;
    bool filled{false};
    bool stroked{true};
    float stroke_width{1.8f};
};

std::string_view trimView(std::string_view sv) noexcept {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) sv.remove_suffix(1);
    return sv;
}

std::string_view getAttr(std::string_view tag, std::string_view attrName) noexcept {
    size_t pos = 0;
    while (pos < tag.size()) {
        const size_t hit = tag.find(attrName, pos);
        if (hit == std::string_view::npos) return {};
        // Ensure attrName is a standalone attribute token
        if (hit > 0) {
            const char prev = tag[hit - 1];
            if (std::isalnum(static_cast<unsigned char>(prev)) || prev == '-' || prev == '_') {
                pos = hit + attrName.size();
                continue;
            }
        }
        size_t i = hit + attrName.size();
        while (i < tag.size() && std::isspace(static_cast<unsigned char>(tag[i]))) ++i;
        if (i >= tag.size() || tag[i] != '=') {
            pos = hit + attrName.size();
            continue;
        }
        ++i;
        while (i < tag.size() && std::isspace(static_cast<unsigned char>(tag[i]))) ++i;
        if (i >= tag.size()) return {};
        const char quote = tag[i];
        if (quote != '"' && quote != '\'') {
            pos = i;
            continue;
        }
        const size_t start = i + 1;
        const size_t end = tag.find(quote, start);
        if (end == std::string_view::npos) return {};
        return tag.substr(start, end - start);
    }
    return {};
}

class NumReader {
public:
    explicit NumReader(std::string_view s) : src_(s) {}

    void skipSep() noexcept {
        while (pos_ < src_.size()) {
            const char c = src_[pos_];
            if (std::isspace(static_cast<unsigned char>(c)) || c == ',') ++pos_;
            else break;
        }
    }

    [[nodiscard]] bool eof() noexcept {
        skipSep();
        return pos_ >= src_.size();
    }

    [[nodiscard]] bool hasNumberNext() noexcept {
        skipSep();
        if (pos_ >= src_.size()) return false;
        const char c = src_[pos_];
        return std::isdigit(static_cast<unsigned char>(c)) || c == '+' || c == '-' || c == '.';
    }

    [[nodiscard]] char peekChar() noexcept {
        skipSep();
        return (pos_ < src_.size()) ? src_[pos_] : '\0';
    }

    char takeChar() noexcept {
        skipSep();
        return (pos_ < src_.size()) ? src_[pos_++] : '\0';
    }

    bool readFloat(float& out) noexcept {
        skipSep();
        if (pos_ >= src_.size()) return false;
        const size_t rem = src_.size() - pos_;
        const size_t copyLen = std::min<size_t>(rem, 63);
        char buf[64]{};
        for (size_t i = 0; i < copyLen; ++i) buf[i] = src_[pos_ + i];
        char* endPtr = nullptr;
        const float val = std::strtof(buf, &endPtr);
        if (!endPtr || endPtr == buf) return false;
        out = val;
        pos_ += static_cast<size_t>(endPtr - buf);
        return true;
    }

    bool readFlag(int& out) noexcept {
        skipSep();
        if (pos_ >= src_.size()) return false;
        if (src_[pos_] == '0' || src_[pos_] == '1') {
            out = (src_[pos_] - '0');
            ++pos_;
            return true;
        }
        float v = 0.0f;
        if (!readFloat(v)) return false;
        out = (v != 0.0f) ? 1 : 0;
        return true;
    }

private:
    std::string_view src_;
    size_t pos_{0};
};

void appendArcPoints(std::vector<Vec2F>& pts, Vec2F p0, float rx, float ry,
                     float phiDeg, int largeArc, int sweep, Vec2F p1) {
    if (std::abs(p0.x - p1.x) < 1e-5f && std::abs(p0.y - p1.y) < 1e-5f) return;
    if (rx == 0.0f || ry == 0.0f) {
        pts.push_back(p1);
        return;
    }
    rx = std::abs(rx);
    ry = std::abs(ry);

    const float phi = phiDeg * kPi / 180.0f;
    const float cosPhi = std::cos(phi);
    const float sinPhi = std::sin(phi);

    const float dx2 = (p0.x - p1.x) * 0.5f;
    const float dy2 = (p0.y - p1.y) * 0.5f;
    const float x1p = cosPhi * dx2 + sinPhi * dy2;
    const float y1p = -sinPhi * dx2 + cosPhi * dy2;

    float rx2 = rx * rx;
    float ry2 = ry * ry;
    const float x1p2 = x1p * x1p;
    const float y1p2 = y1p * y1p;

    const float lambda = x1p2 / rx2 + y1p2 / ry2;
    if (lambda > 1.0f) {
        const float s = std::sqrt(lambda);
        rx *= s;
        ry *= s;
        rx2 = rx * rx;
        ry2 = ry * ry;
    }

    const float num = std::max(0.0f, rx2 * ry2 - rx2 * y1p2 - ry2 * x1p2);
    const float den = rx2 * y1p2 + ry2 * x1p2;
    const float factor = (den > 1e-7f) ? std::sqrt(num / den) : 0.0f;
    const float sign = (largeArc == sweep) ? -1.0f : 1.0f;
    const float cxp = sign * factor * ((rx * y1p) / ry);
    const float cyp = sign * factor * (-(ry * x1p) / rx);

    const float cx = cosPhi * cxp - sinPhi * cyp + (p0.x + p1.x) * 0.5f;
    const float cy = sinPhi * cxp + cosPhi * cyp + (p0.y + p1.y) * 0.5f;

    auto vecAngle = [](float ux, float uy, float vx, float vy) -> float {
        const float dot = ux * vx + uy * vy;
        const float len = std::sqrt((ux * ux + uy * uy) * (vx * vx + vy * vy));
        const float ratio = (len > 1e-7f) ? std::clamp(dot / len, -1.0f, 1.0f) : 1.0f;
        float ang = std::acos(ratio);
        if (ux * vy - uy * vx < 0.0f) ang = -ang;
        return ang;
    };

    const float ux = (x1p - cxp) / rx;
    const float uy = (y1p - cyp) / ry;
    const float vx = (-x1p - cxp) / rx;
    const float vy = (-y1p - cyp) / ry;

    const float theta1 = vecAngle(1.0f, 0.0f, ux, uy);
    float dtheta = vecAngle(ux, uy, vx, vy);
    if (sweep == 0 && dtheta > 0.0f) dtheta -= 2.0f * kPi;
    else if (sweep != 0 && dtheta < 0.0f) dtheta += 2.0f * kPi;

    const int segs = std::max(6, static_cast<int>(std::ceil(std::abs(dtheta) / (kPi / 12.0f))));
    for (int i = 1; i <= segs; ++i) {
        const float th = theta1 + dtheta * (static_cast<float>(i) / static_cast<float>(segs));
        const float x = rx * std::cos(th);
        const float y = ry * std::sin(th);
        pts.push_back({
            cx + cosPhi * x - sinPhi * y,
            cy + sinPhi * x + cosPhi * y
        });
    }
}

void parsePathData(std::string_view d, std::vector<SvgSubpath>& out) {
    NumReader r(d);
    Vec2F cur{0.0f, 0.0f};
    Vec2F start{0.0f, 0.0f};
    Vec2F lastCtrl{0.0f, 0.0f};
    char prevCmd = 0;
    SvgSubpath active;

    auto flush = [&]() {
        if (!active.pts.empty()) {
            out.push_back(std::move(active));
            active = {};
        }
    };

    char cmd = 0;
    while (!r.eof()) {
        const char ch = r.peekChar();
        if (std::isalpha(static_cast<unsigned char>(ch))) {
            cmd = r.takeChar();
        } else if (cmd == 0) {
            break;
        } else if (cmd == 'M') {
            cmd = 'L';
        } else if (cmd == 'm') {
            cmd = 'l';
        }

        const bool rel = std::islower(static_cast<unsigned char>(cmd)) != 0;
        const char ucmd = static_cast<char>(std::toupper(static_cast<unsigned char>(cmd)));

        if (ucmd == 'M') {
            float x = 0, y = 0;
            if (!r.readFloat(x) || !r.readFloat(y)) break;
            flush();
            cur = rel ? Vec2F{cur.x + x, cur.y + y} : Vec2F{x, y};
            start = cur;
            active.pts.push_back(cur);
            lastCtrl = cur;
            prevCmd = cmd;
        } else if (ucmd == 'L') {
            float x = 0, y = 0;
            if (!r.readFloat(x) || !r.readFloat(y)) break;
            cur = rel ? Vec2F{cur.x + x, cur.y + y} : Vec2F{x, y};
            if (active.pts.empty()) active.pts.push_back(cur);
            else active.pts.push_back(cur);
            lastCtrl = cur;
            prevCmd = cmd;
        } else if (ucmd == 'H') {
            float x = 0;
            if (!r.readFloat(x)) break;
            cur.x = rel ? (cur.x + x) : x;
            active.pts.push_back(cur);
            lastCtrl = cur;
            prevCmd = cmd;
        } else if (ucmd == 'V') {
            float y = 0;
            if (!r.readFloat(y)) break;
            cur.y = rel ? (cur.y + y) : y;
            active.pts.push_back(cur);
            lastCtrl = cur;
            prevCmd = cmd;
        } else if (ucmd == 'C' || ucmd == 'S') {
            Vec2F c1 = cur;
            if (ucmd == 'C') {
                float x1 = 0, y1 = 0;
                if (!r.readFloat(x1) || !r.readFloat(y1)) break;
                c1 = rel ? Vec2F{cur.x + x1, cur.y + y1} : Vec2F{x1, y1};
            } else {
                const char pu = static_cast<char>(std::toupper(static_cast<unsigned char>(prevCmd)));
                if (pu == 'C' || pu == 'S') {
                    c1 = {2.0f * cur.x - lastCtrl.x, 2.0f * cur.y - lastCtrl.y};
                }
            }
            float x2 = 0, y2 = 0, x = 0, y = 0;
            if (!r.readFloat(x2) || !r.readFloat(y2) || !r.readFloat(x) || !r.readFloat(y)) break;
            const Vec2F c2 = rel ? Vec2F{cur.x + x2, cur.y + y2} : Vec2F{x2, y2};
            const Vec2F p3 = rel ? Vec2F{cur.x + x, cur.y + y} : Vec2F{x, y};
            const Vec2F p0 = cur;
            constexpr int kSteps = 12;
            for (int i = 1; i <= kSteps; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(kSteps);
                const float u = 1.0f - t;
                active.pts.push_back({
                    u * u * u * p0.x + 3.0f * u * u * t * c1.x + 3.0f * u * t * t * c2.x + t * t * t * p3.x,
                    u * u * u * p0.y + 3.0f * u * u * t * c1.y + 3.0f * u * t * t * c2.y + t * t * t * p3.y
                });
            }
            lastCtrl = c2;
            cur = p3;
            prevCmd = cmd;
        } else if (ucmd == 'Q' || ucmd == 'T') {
            Vec2F c1 = cur;
            if (ucmd == 'Q') {
                float x1 = 0, y1 = 0;
                if (!r.readFloat(x1) || !r.readFloat(y1)) break;
                c1 = rel ? Vec2F{cur.x + x1, cur.y + y1} : Vec2F{x1, y1};
            } else {
                const char pu = static_cast<char>(std::toupper(static_cast<unsigned char>(prevCmd)));
                if (pu == 'Q' || pu == 'T') {
                    c1 = {2.0f * cur.x - lastCtrl.x, 2.0f * cur.y - lastCtrl.y};
                }
            }
            float x = 0, y = 0;
            if (!r.readFloat(x) || !r.readFloat(y)) break;
            const Vec2F p2 = rel ? Vec2F{cur.x + x, cur.y + y} : Vec2F{x, y};
            const Vec2F p0 = cur;
            constexpr int kSteps = 10;
            for (int i = 1; i <= kSteps; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(kSteps);
                const float u = 1.0f - t;
                active.pts.push_back({
                    u * u * p0.x + 2.0f * u * t * c1.x + t * t * p2.x,
                    u * u * p0.y + 2.0f * u * t * c1.y + t * t * p2.y
                });
            }
            lastCtrl = c1;
            cur = p2;
            prevCmd = cmd;
        } else if (ucmd == 'A') {
            float rx = 0, ry = 0, rot = 0, x = 0, y = 0;
            int largeArc = 0, sweep = 0;
            if (!r.readFloat(rx) || !r.readFloat(ry) || !r.readFloat(rot) ||
                !r.readFlag(largeArc) || !r.readFlag(sweep) ||
                !r.readFloat(x) || !r.readFloat(y)) break;
            const Vec2F p1 = rel ? Vec2F{cur.x + x, cur.y + y} : Vec2F{x, y};
            appendArcPoints(active.pts, cur, rx, ry, rot, largeArc, sweep, p1);
            cur = p1;
            lastCtrl = cur;
            prevCmd = cmd;
        } else if (ucmd == 'Z') {
            active.closed = true;
            flush();
            cur = start;
            lastCtrl = cur;
            prevCmd = cmd;
            cmd = 0;
        } else {
            break;
        }
    }
    flush();
}

float sdPolygon(Vec2F p, const std::vector<Vec2F>& v) noexcept {
    if (v.size() < 3) return 100.0f;
    float d = 1e9f;
    bool inside = false;
    const size_t n = v.size();
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        d = std::min(d, sdSegment(p, v[j], v[i]));
        const bool cond = ((v[i].y > p.y) != (v[j].y > p.y)) &&
                          (p.x < (v[j].x - v[i].x) * (p.y - v[i].y) / ((v[j].y - v[i].y) + 1e-9f) + v[i].x);
        if (cond) inside = !inside;
    }
    return inside ? -d : d;
}

float parseFloatOr(std::string_view s, float def) noexcept {
    if (s.empty()) return def;
    char buf[48]{};
    const size_t len = std::min<size_t>(s.size(), 47);
    for (size_t i = 0; i < len; ++i) buf[i] = s[i];
    char* endPtr = nullptr;
    const float v = std::strtof(buf, &endPtr);
    return (endPtr != buf) ? v : def;
}

} // namespace

bool SvgAssetCache::hasIcon(std::string_view name) noexcept {
    const auto cname = canonicalIconName(name);
    if (!embedded::findEmbeddedIconSvg(cname).empty()) return true;
    return cname == "close" || cname == "check" || cname == "chevron_down" || cname == "chevron_up" ||
           cname == "chevron_left" || cname == "chevron_right" || cname == "settings" || cname == "calendar" ||
           cname == "video" || cname == "folder" || cname == "pin" || cname == "filter" ||
           cname == "trash" || cname == "edit" || cname == "search" || cname == "play" ||
           cname == "rewind" || cname == "stop" || cname == "record" || cname == "loop" ||
           cname == "metro" || cname == "plus" || cname == "minus";
}

std::span<const std::string_view> SvgAssetCache::availableIcons() noexcept {
    return embedded::embeddedIconNames();
}

RasterizedIcon SvgAssetCache::rasterizeSvgDocument(std::string_view svg, int32_t sz) {
    sz = std::clamp(sz, 8, 128);
    RasterizedIcon icon{};
    icon.width = sz;
    icon.height = sz;
    icon.rgba.assign(static_cast<size_t>(sz) * static_cast<size_t>(sz) * 4u, 0u);

    float vbX = 0.0f, vbY = 0.0f, vbW = 24.0f, vbH = 24.0f;
    bool rootFilled = false;
    bool rootStroked = true;
    float rootStrokeW = 1.8f;

    std::vector<SvgShape> shapes;

    size_t pos = 0;
    while (pos < svg.size()) {
        const size_t lt = svg.find('<', pos);
        if (lt == std::string_view::npos) break;
        const size_t gt = svg.find('>', lt + 1);
        if (gt == std::string_view::npos) break;
        pos = gt + 1;

        std::string_view tag = trimView(svg.substr(lt + 1, gt - lt - 1));
        if (tag.empty() || tag.front() == '/' || tag.front() == '?' || tag.front() == '!') continue;

        size_t sp = 0;
        while (sp < tag.size() && !std::isspace(static_cast<unsigned char>(tag[sp])) && tag[sp] != '/') ++sp;
        const std::string_view tagName = tag.substr(0, sp);

        if (tagName == "svg") {
            const auto vb = getAttr(tag, "viewBox");
            if (!vb.empty()) {
                NumReader nr(vb);
                float a = 0, b = 0, c = 24, d = 24;
                if (nr.readFloat(a) && nr.readFloat(b) && nr.readFloat(c) && nr.readFloat(d) && c > 0.0f && d > 0.0f) {
                    vbX = a; vbY = b; vbW = c; vbH = d;
                }
            }
            const auto fill = trimView(getAttr(tag, "fill"));
            if (!fill.empty()) rootFilled = (fill != "none");
            const auto stroke = trimView(getAttr(tag, "stroke"));
            if (!stroke.empty()) rootStroked = (stroke != "none");
            else if (fill == "currentColor") rootStroked = false;
            rootStrokeW = parseFloatOr(getAttr(tag, "stroke-width"), rootStrokeW);
            continue;
        }

        SvgShape shape;
        const auto fillAttr = trimView(getAttr(tag, "fill"));
        const auto strokeAttr = trimView(getAttr(tag, "stroke"));
        shape.filled = !fillAttr.empty() ? (fillAttr != "none") : rootFilled;
        shape.stroked = !strokeAttr.empty() ? (strokeAttr != "none") : rootStroked;
        if (!fillAttr.empty() && fillAttr != "none" && strokeAttr.empty() && getAttr(svg, "stroke").empty()) {
            shape.stroked = false;
        }
        shape.stroke_width = parseFloatOr(getAttr(tag, "stroke-width"), rootStrokeW);

        if (tagName == "path") {
            parsePathData(getAttr(tag, "d"), shape.subpaths);
        } else if (tagName == "line") {
            SvgSubpath sub;
            sub.pts.push_back({parseFloatOr(getAttr(tag, "x1"), 0.0f), parseFloatOr(getAttr(tag, "y1"), 0.0f)});
            sub.pts.push_back({parseFloatOr(getAttr(tag, "x2"), 0.0f), parseFloatOr(getAttr(tag, "y2"), 0.0f)});
            shape.subpaths.push_back(std::move(sub));
        } else if (tagName == "polyline" || tagName == "polygon") {
            SvgSubpath sub;
            sub.closed = (tagName == "polygon");
            NumReader nr(getAttr(tag, "points"));
            float x = 0, y = 0;
            while (nr.readFloat(x) && nr.readFloat(y)) sub.pts.push_back({x, y});
            if (!sub.pts.empty()) shape.subpaths.push_back(std::move(sub));
        } else if (tagName == "rect") {
            const float x = parseFloatOr(getAttr(tag, "x"), 0.0f);
            const float y = parseFloatOr(getAttr(tag, "y"), 0.0f);
            const float w = parseFloatOr(getAttr(tag, "width"), 0.0f);
            const float h = parseFloatOr(getAttr(tag, "height"), 0.0f);
            const float rx = std::min({parseFloatOr(getAttr(tag, "rx"), 0.0f), w * 0.5f, h * 0.5f});
            SvgSubpath sub;
            sub.closed = true;
            if (rx <= 0.05f) {
                sub.pts = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
            } else {
                auto addCorner = [&](float cx, float cy, float a0, float a1) {
                    for (int i = 0; i <= 4; ++i) {
                        const float a = a0 + (a1 - a0) * (static_cast<float>(i) / 4.0f);
                        sub.pts.push_back({cx + rx * std::cos(a), cy + rx * std::sin(a)});
                    }
                };
                addCorner(x + w - rx, y + rx, -kPi * 0.5f, 0.0f);
                addCorner(x + w - rx, y + h - rx, 0.0f, kPi * 0.5f);
                addCorner(x + rx, y + h - rx, kPi * 0.5f, kPi);
                addCorner(x + rx, y + rx, kPi, kPi * 1.5f);
            }
            if (!sub.pts.empty()) shape.subpaths.push_back(std::move(sub));
        } else if (tagName == "circle" || tagName == "ellipse") {
            const float cx = parseFloatOr(getAttr(tag, "cx"), 0.0f);
            const float cy = parseFloatOr(getAttr(tag, "cy"), 0.0f);
            const float rx = (tagName == "circle") ? parseFloatOr(getAttr(tag, "r"), 0.0f)
                                                   : parseFloatOr(getAttr(tag, "rx"), 0.0f);
            const float ry = (tagName == "circle") ? rx : parseFloatOr(getAttr(tag, "ry"), 0.0f);
            SvgSubpath sub;
            sub.closed = true;
            constexpr int kN = 32;
            for (int i = 0; i < kN; ++i) {
                const float a = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(kN);
                sub.pts.push_back({cx + rx * std::cos(a), cy + ry * std::sin(a)});
            }
            shape.subpaths.push_back(std::move(sub));
        }

        if (!shape.subpaths.empty()) shapes.push_back(std::move(shape));
    }

    if (shapes.empty()) {
        return rasterizeBuiltIn("fallback_ring", sz);
    }

    const float scaleX = vbW / static_cast<float>(sz);
    const float scaleY = vbH / static_cast<float>(sz);
    const float aa = 1.25f * std::max(scaleX, scaleY);

    for (int32_t y = 0; y < sz; ++y) {
        for (int32_t x = 0; x < sz; ++x) {
            const Vec2F p{vbX + (static_cast<float>(x) + 0.5f) * scaleX,
                          vbY + (static_cast<float>(y) + 0.5f) * scaleY};
            float minD = 1e6f;
            for (const auto& s : shapes) {
                const float halfW = s.stroke_width * 0.5f;
                for (const auto& sub : s.subpaths) {
                    if (s.filled && sub.pts.size() >= 3) {
                        minD = std::min(minD, sdPolygon(p, sub.pts));
                    }
                    if (s.stroked && !sub.pts.empty()) {
                        if (sub.pts.size() == 1) {
                            const float dx = p.x - sub.pts[0].x;
                            const float dy = p.y - sub.pts[0].y;
                            minD = std::min(minD, std::sqrt(dx * dx + dy * dy) - halfW);
                        } else {
                            for (size_t i = 1; i < sub.pts.size(); ++i) {
                                minD = std::min(minD, sdSegment(p, sub.pts[i - 1], sub.pts[i]) - halfW);
                            }
                            if (sub.closed && sub.pts.size() >= 2) {
                                minD = std::min(minD, sdSegment(p, sub.pts.back(), sub.pts.front()) - halfW);
                            }
                        }
                    }
                }
            }
            const float alpha = std::clamp(0.5f - minD / aa, 0.0f, 1.0f);
            const uint8_t a8 = static_cast<uint8_t>(std::round(alpha * 255.0f));
            const size_t off = (static_cast<size_t>(y) * static_cast<size_t>(sz) + static_cast<size_t>(x)) * 4u;
            icon.rgba[off + 0] = 255;
            icon.rgba[off + 1] = 255;
            icon.rgba[off + 2] = 255;
            icon.rgba[off + 3] = a8;
        }
    }
    return icon;
}

RasterizedIcon SvgAssetCache::rasterizeBuiltIn(std::string_view name, int32_t sz) {
    sz = std::clamp(sz, 8, 128);
    RasterizedIcon icon{};
    icon.width = sz;
    icon.height = sz;
    icon.rgba.assign(static_cast<size_t>(sz) * static_cast<size_t>(sz) * 4u, 0u);

    const float inv = 1.0f / static_cast<float>(sz);
    const float aa = 1.25f * inv;

    for (int32_t y = 0; y < sz; ++y) {
        for (int32_t x = 0; x < sz; ++x) {
            const Vec2F p{(static_cast<float>(x) + 0.5f) * inv, (static_cast<float>(y) + 0.5f) * inv};
            float d = 1.0f;

            if (name == "close" || name == "x" || name == "dismiss") {
                d = std::min(sdSegment(p, {0.22f, 0.22f}, {0.78f, 0.78f}),
                             sdSegment(p, {0.78f, 0.22f}, {0.22f, 0.78f})) - 0.06f;
            } else {
                const float r = std::sqrt((p.x - 0.5f) * (p.x - 0.5f) + (p.y - 0.5f) * (p.y - 0.5f));
                d = std::abs(r - 0.30f) - 0.06f;
            }

            const float alpha = std::clamp(0.5f - d / aa, 0.0f, 1.0f);
            const uint8_t a8 = static_cast<uint8_t>(std::round(alpha * 255.0f));
            const size_t off = (static_cast<size_t>(y) * sz + x) * 4u;
            icon.rgba[off + 0] = 255;
            icon.rgba[off + 1] = 255;
            icon.rgba[off + 2] = 255;
            icon.rgba[off + 3] = a8;
        }
    }
    return icon;
}

const RasterizedIcon& SvgAssetCache::getOrRasterize(std::string_view icon_name_or_svg, int32_t pixel_size) {
    const std::string key = std::string(icon_name_or_svg) + "@" + std::to_string(pixel_size);
    if (auto it = cache_.find(key); it != cache_.end()) {
        return it->second;
    }
    if (cache_.size() >= max_entries_) {
        cache_.clear();
    }

    RasterizedIcon result{};
    if (icon_name_or_svg.find('<') != std::string_view::npos) {
        result = rasterizeSvgDocument(icon_name_or_svg, pixel_size);
    } else if (const auto emb = embedded::findEmbeddedIconSvg(canonicalIconName(icon_name_or_svg)); !emb.empty()) {
        result = rasterizeSvgDocument(emb, pixel_size);
    } else {
        result = rasterizeBuiltIn(canonicalIconName(icon_name_or_svg), pixel_size);
    }

    auto [it, _] = cache_.emplace(key, std::move(result));
    return it->second;
}

} // namespace gauderio::ui
