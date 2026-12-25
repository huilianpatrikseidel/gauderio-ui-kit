#include "guik/core/text_layout.hpp"
#include "guik/core/application.hpp"

#include <algorithm>
#include <sstream>

namespace gauderio::ui {

float measureLayoutTextWidth(ApplicationContext* ctx,
                             std::string_view text,
                             FontFamilyKind fam,
                             float size_px,
                             int weight) {
    if (text.empty()) return 0.0f;
    if (ctx && ctx->renderer()) {
        const auto m = ctx->renderer()->measureText(text, fam, size_px, weight);
        if (m.x > 0.5f) return m.x;
    }
    return static_cast<float>(text.size()) *
           (size_px * (fam == FontFamilyKind::DisplayMono ? 0.60f : 0.54f));
}

size_t utf8PrevCharBoundary(std::string_view s, size_t pos) noexcept {
    if (pos == 0) return 0;
    size_t p = std::min(pos, s.size());
    --p;
    while (p > 0 && (static_cast<uint8_t>(s[p]) & 0xC0u) == 0x80u) {
        --p;
    }
    return p;
}

size_t utf8NextCharBoundary(std::string_view s, size_t pos) noexcept {
    if (pos >= s.size()) return s.size();
    size_t p = pos + 1;
    while (p < s.size() && (static_cast<uint8_t>(s[p]) & 0xC0u) == 0x80u) {
        ++p;
    }
    return p;
}

std::string toLowerBrandUtf8(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        const uint8_t b0 = static_cast<uint8_t>(text[i]);
        if (b0 >= 'A' && b0 <= 'Z') {
            out.push_back(static_cast<char>(b0 + ('a' - 'A')));
            continue;
        }
        // UTF-8 Latin-1 Supplement uppercase: U+00C0..U+00D6 and U+00D8..U+00DE (0xC3 0x80..0x9E except 0x97 '×')
        if (b0 == 0xC3u && i + 1 < text.size()) {
            const uint8_t b1 = static_cast<uint8_t>(text[i + 1]);
            if ((b1 >= 0x80u && b1 <= 0x96u) || (b1 >= 0x98u && b1 <= 0x9Eu)) {
                out.push_back(static_cast<char>(0xC3u));
                out.push_back(static_cast<char>(b1 + 0x20u));
                ++i;
                continue;
            }
        }
        // UTF-8 U+0178 ('Ÿ' = 0xC5 0xB8) -> U+00FF ('ÿ' = 0xC3 0xBF)
        if (b0 == 0xC5u && i + 1 < text.size() && static_cast<uint8_t>(text[i + 1]) == 0xB8u) {
            out.push_back(static_cast<char>(0xC3u));
            out.push_back(static_cast<char>(0xBFu));
            ++i;
            continue;
        }
        out.push_back(static_cast<char>(b0));
    }
    return out;
}

std::string elideLayoutTextTail(ApplicationContext* ctx,
                                std::string_view text,
                                float max_w,
                                FontFamilyKind fam,
                                float size_px,
                                int weight) {
    if (text.empty() || max_w <= 4.0f) return {};
    if (measureLayoutTextWidth(ctx, text, fam, size_px, weight) <= max_w) {
        return std::string(text);
    }
    const float dots_w = measureLayoutTextWidth(ctx, "...", fam, size_px, weight);
    const float target_w = std::max(0.0f, max_w - dots_w);
    std::vector<size_t> bounds;
    bounds.push_back(0);
    for (size_t p = 0; p < text.size(); ) {
        p = utf8NextCharBoundary(text, p);
        bounds.push_back(p);
    }
    size_t lo = 0;
    size_t hi = bounds.size() - 1;
    while (lo < hi) {
        const size_t mid = lo + (hi - lo + 1) / 2;
        if (measureLayoutTextWidth(ctx, text.substr(0, bounds[mid]), fam, size_px, weight) <= target_w) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    return std::string(text.substr(0, bounds[lo])) + "...";
}

std::string elideLayoutTextMiddle(ApplicationContext* ctx,
                                  std::string_view text,
                                  float max_w,
                                  FontFamilyKind fam,
                                  float size_px,
                                  int weight) {
    if (text.empty() || max_w <= 4.0f) return {};
    if (measureLayoutTextWidth(ctx, text, fam, size_px, weight) <= max_w) {
        return std::string(text);
    }
    const float dots_w = measureLayoutTextWidth(ctx, "...", fam, size_px, weight);
    if (max_w <= dots_w + 8.0f) {
        return elideLayoutTextTail(ctx, text, max_w, fam, size_px, weight);
    }
    const float budget = max_w - dots_w;
    std::vector<size_t> bounds;
    bounds.push_back(0);
    for (size_t p = 0; p < text.size(); ) {
        p = utf8NextCharBoundary(text, p);
        bounds.push_back(p);
    }
    const size_t n = bounds.size() - 1;
    // Keep ~45% at the end so file extensions remain visible (binary search suffix).
    const float right_budget = budget * 0.45f;
    size_t r_lo = 0;
    size_t r_hi = n;
    while (r_lo < r_hi) {
        const size_t mid = r_lo + (r_hi - r_lo) / 2;
        if (measureLayoutTextWidth(ctx, text.substr(bounds[mid]), fam, size_px, weight) <= right_budget) {
            r_hi = mid;
        } else {
            r_lo = mid + 1;
        }
    }
    const size_t right_idx = r_lo;
    const size_t right_start = bounds[right_idx];
    const float right_w = measureLayoutTextWidth(ctx, text.substr(right_start), fam, size_px, weight);
    const float left_budget = std::max(0.0f, budget - right_w);
    size_t l_lo = 0;
    size_t l_hi = right_idx;
    while (l_lo < l_hi) {
        const size_t mid = l_lo + (l_hi - l_lo + 1) / 2;
        if (measureLayoutTextWidth(ctx, text.substr(0, bounds[mid]), fam, size_px, weight) <= left_budget) {
            l_lo = mid;
        } else {
            l_hi = mid - 1;
        }
    }
    const size_t left_end = bounds[l_lo];
    if (left_end == 0 && right_start == text.size()) {
        return elideLayoutTextTail(ctx, text, max_w, fam, size_px, weight);
    }
    return std::string(text.substr(0, left_end)) + "..." + std::string(text.substr(right_start));
}

std::vector<std::string> wrapTextLines(ApplicationContext* ctx,
                                       std::string_view text,
                                       float max_w,
                                       bool word_wrap,
                                       FontFamilyKind fam,
                                       float size_px,
                                       int weight) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t nl = text.find('\n', start);
        std::string para(nl == std::string_view::npos ? text.substr(start) : text.substr(start, nl - start));
        if (!word_wrap || max_w <= 20.0f || measureLayoutTextWidth(ctx, para, fam, size_px, weight) <= max_w) {
            lines.push_back(std::move(para));
        } else {
            std::istringstream iss(para);
            std::string word, cur;
            while (iss >> word) {
                std::string candidate = cur.empty() ? word : (cur + " " + word);
                if (!cur.empty() && measureLayoutTextWidth(ctx, candidate, fam, size_px, weight) > max_w) {
                    lines.push_back(std::move(cur));
                    cur = std::move(word);
                } else {
                    cur = std::move(candidate);
                }
            }
            if (!cur.empty() || para.empty()) {
                lines.push_back(std::move(cur));
            }
        }
        if (nl == std::string_view::npos) break;
        start = nl + 1;
    }
    return lines;
}

void drawTooltipBox(DrawList& dl,
                    const ThemeTokens& theme,
                    ApplicationContext* ctx,
                    const std::string& tip,
                    Vec2F anchor_pos,
                    RectF bounds) {
    if (tip.empty() || bounds.empty()) return;

    std::vector<std::string> lines;
    float max_w = 80.0f;
    size_t pos = 0;
    while (pos <= tip.size()) {
        const size_t nl = tip.find('\n', pos);
        std::string ln = (nl == std::string::npos) ? tip.substr(pos) : tip.substr(pos, nl - pos);
        max_w = std::max(max_w, measureLayoutTextWidth(ctx, ln, FontFamilyKind::UiSans, theme.typography.size_xs, 500));
        lines.push_back(std::move(ln));
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }

    const float max_box_w = std::max(96.0f, std::min(520.0f, bounds.w - 16.0f));
    const float bw = std::clamp(max_w + 20.0f, 96.0f, max_box_w);
    const float line_h = 16.0f;
    const float bh = static_cast<float>(lines.size()) * line_h + 12.0f;
    const float bx = std::clamp(anchor_pos.x + 12.0f, bounds.x + 8.0f,
                                std::max(bounds.x + 8.0f, bounds.right() - bw - 8.0f));
    float by = anchor_pos.y + 18.0f;
    if (by + bh > bounds.bottom() - 8.0f) {
        by = std::max(bounds.y + 8.0f, anchor_pos.y - bh - 10.0f);
    }

    const RectF box{bx, by, bw, bh};
    dl.drawShadow(box, CornerRadii::all(theme.radius.sm), theme.elevation.md_blur,
                  {0.0f, 4.0f}, theme.elevation.shadow_color);
    dl.drawRoundedRect(box, theme.radius.sm, theme.color.bg.tooltip, theme.color.border.strong, 1.0f);
    dl.pushClip(box);
    float ly = box.y + 6.0f;
    const float line_avail_w = std::max(20.0f, box.w - 20.0f);
    for (const auto& ln : lines) {
        const bool is_path = (ln.find('/') != std::string::npos || ln.find('\\') != std::string::npos);
        const std::string elided_ln = is_path
            ? elideLayoutTextMiddle(ctx, ln, line_avail_w, FontFamilyKind::UiSans, theme.typography.size_xs, 500)
            : elideLayoutTextTail(ctx, ln, line_avail_w, FontFamilyKind::UiSans, theme.typography.size_xs, 500);
        dl.drawText({box.x + 10.0f, ly, line_avail_w, line_h}, elided_ln, Color::white(),
                    theme.typography.size_xs, FontFamilyKind::UiSans, 500,
                    TextAlignH::Left, TextAlignV::Middle);
        ly += line_h;
    }
    dl.popClip();
}

} // namespace gauderio::ui
