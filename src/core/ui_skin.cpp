#include "ui_skin.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "glyphs.h"

#if defined(_MSC_VER)
#pragma warning(push, 0)
#pragma warning(disable : 4505)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "../../third_party/imgui/imstb_truetype.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace hvr::ui {
namespace {

constexpr float kCaps = 0.705f;  // a capital's height in ems, in both of Hytale's fonts

struct Loaded {
    Skin skin;
    stbtt_fontinfo info[kFonts] = {};
    bool ok[kFonts] = {};
};
Loaded& loaded() {
    static Loaded l;
    return l;
}

// The next character of UTF-8, and past it. Anything broken is a question mark.
int next_char(const std::string& s, size_t& at) {
    const auto byte = [&](size_t i) { return i < s.size() ? static_cast<uint8_t>(s[i]) : 0; };
    const int first = byte(at++);
    if (first < 0x80) return first;
    const int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
    int c = more == 3 ? first & 7 : more == 2 ? first & 15 : first & 31;
    for (int i = 0; i < more; ++i) {
        if ((byte(at) & 0xC0) != 0x80) return '?';
        c = c << 6 | (byte(at++) & 0x3F);
    }
    return more ? c : '?';
}

// Calls each(character, x) for every letter and returns how wide it all is, in units.
template <class Each>
float lay_out(const std::string& text, Font font, float size, const Each& each) {
    Loaded& l = loaded();
    const int f = static_cast<int>(font);
    float x = 0;
    if (!l.ok[f]) {
        const float pixel = size * kCaps / kGlyphRows;
        for (const char c : text)
            if (const Glyph* g = glyph(c)) each(static_cast<int>(static_cast<unsigned char>(c)), x), x += pixel * static_cast<float>(g->width + 1);
        return std::max(0.0f, x - pixel);
    }
    const stbtt_fontinfo* info = &l.info[f];
    const float k = stbtt_ScaleForMappingEmToPixels(info, size);
    int before = 0;
    for (size_t at = 0; at < text.size();) {
        const int g = stbtt_FindGlyphIndex(info, next_char(text, at));
        if (!g) continue;
        if (before) x += k * static_cast<float>(stbtt_GetGlyphKernAdvance(info, before, g));
        each(g, x);
        int advance = 0, bearing = 0;
        stbtt_GetGlyphHMetrics(info, g, &advance, &bearing);
        x += k * static_cast<float>(advance);
        before = g;
    }
    return x;
}

}  // namespace

void set_skin(Skin skin) {
    Loaded& l = loaded();
    l.skin = std::move(skin);
    for (int f = 0; f < kFonts; ++f) {
        const std::vector<uint8_t>& file = l.skin.fonts[f];
        l.ok[f] = file.size() > 12 && stbtt_GetFontOffsetForIndex(file.data(), 0) >= 0 &&
                  stbtt_InitFont(&l.info[f], file.data(), stbtt_GetFontOffsetForIndex(file.data(), 0)) != 0;
    }
}

const Skin& skin() { return loaded().skin; }

const Picture* picture(const std::string& name) {
    const auto& all = loaded().skin.pictures;
    const auto it = all.find(name);
    return it == all.end() || it->second.width <= 0 || it->second.height <= 0 ? nullptr : &it->second;
}

float text_width(const std::string& text, Font font, float size) {
    return lay_out(text, font, size, [](int, float) {});
}

Canvas::Canvas(float width, float height, float scale)
    : width_(std::max(1, static_cast<int>(std::lround(width * scale)))),
      height_(std::max(1, static_cast<int>(std::lround(height * scale)))),
      scale_(scale),
      rgba_(static_cast<size_t>(width_) * static_cast<size_t>(height_) * 4) {}

void Canvas::over(int x, int y, Color color, float cover) {
    if (x < 0 || y < 0 || x >= width_ || y >= height_ || cover <= 0) return;
    float* to = &rgba_[(static_cast<size_t>(y) * static_cast<size_t>(width_) + static_cast<size_t>(x)) * 4];
    const float a = std::min(cover, 1.0f) * static_cast<float>(color.a) / 255.0f;
    const float from[4] = {static_cast<float>(color.r) / 255.0f, static_cast<float>(color.g) / 255.0f, static_cast<float>(color.b) / 255.0f, 1};
    for (int c = 0; c < 4; ++c) to[c] = from[c] * a + to[c] * (1 - a);
}

void Canvas::rounded(float x, float y, float w, float h, Color color, float round) {
    x *= scale_, y *= scale_, w *= scale_, h *= scale_, round = std::min(round * scale_, 0.5f * std::min(w, h));
    if (w <= 0 || h <= 0) return;
    for (int py = static_cast<int>(std::floor(y)); py < static_cast<int>(std::ceil(y + h)); ++py)
        for (int px = static_cast<int>(std::floor(x)); px < static_cast<int>(std::ceil(x + w)); ++px) {
            // How far outside the shape the pixel's middle is.
            const float dx = std::fabs(static_cast<float>(px) + 0.5f - x - 0.5f * w) - 0.5f * w + round;
            const float dy = std::fabs(static_cast<float>(py) + 0.5f - y - 0.5f * h) - 0.5f * h + round;
            const float out = std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - round;
            over(px, py, color, std::clamp(0.5f - out, 0.0f, 1.0f));
        }
}

void Canvas::fill(float x, float y, float w, float h, Color color, float round) { rounded(x, y, w, h, color, round); }

void Canvas::frame(float x, float y, float w, float h, Color inside, Color edge, float thick, float round) {
    rounded(x, y, w, h, edge, round);
    rounded(x + thick, y + thick, w - 2 * thick, h - 2 * thick, inside, std::max(0.0f, round - thick));
}

void Canvas::disc(float x, float y, float radius, Color color) { rounded(x - radius, y - radius, 2 * radius, 2 * radius, color, radius); }

void Canvas::moon(float x, float y, float radius, Color color) {
    x *= scale_, y *= scale_, radius *= scale_;
    for (int py = static_cast<int>(y - radius) - 1; py <= static_cast<int>(y + radius) + 1; ++py)
        for (int px = static_cast<int>(x - radius) - 1; px <= static_cast<int>(x + radius) + 1; ++px) {
            const float dx = static_cast<float>(px) + 0.5f - x, dy = static_cast<float>(py) + 0.5f - y;
            const float bite = std::hypot(dx - 0.5f * radius, dy + 0.33f * radius) - 0.83f * radius;
            over(px, py, color, std::clamp(0.5f + radius - std::hypot(dx, dy), 0.0f, 1.0f) * std::clamp(0.5f + bite, 0.0f, 1.0f));
        }
}

bool Canvas::patch(const std::string& name, float x, float y, float w, float h, float border_x, float border_y) {
    return stretch(name, x, y, w, h, border_x, border_y, w);
}

bool Canvas::bar(const std::string& name, float x, float y, float w, float h, float all, float border_x) {
    return stretch(name, x, y, w, h, border_x, 0, all);
}

bool Canvas::shape(const std::string& name, float x, float y, float w, float h, Color color) {
    return stretch(name, x, y, w, h, 0, 0, w, &color);
}

bool Canvas::stretch(const std::string& name, float x, float y, float w, float h, float border_x, float border_y, float all,
                     const Color* tint) {
    const Picture* p = picture(name);
    if (!p) return false;
    // Where in the picture, in its pixels, a place that far along is.
    const auto along = [](float at, float size, float border, int pixels) {
        const float most = static_cast<float>(pixels), edge = std::min(border, 0.5f * size), kept = std::min(2 * border, 0.5f * most);
        if (edge <= 0) return at / size * most;
        if (at < edge) return at / edge * kept * (edge / border);
        if (at > size - edge) return most - (size - at) / edge * kept * (edge / border);
        return kept + (at - edge) / std::max(size - 2 * edge, 1e-4f) * (most - 2 * kept);
    };
    const auto texel = [&](int tx, int ty, float weight, float* sum) {
        tx = std::clamp(tx, 0, p->width - 1), ty = std::clamp(ty, 0, p->height - 1);
        const uint8_t* t = &p->rgba[(static_cast<size_t>(ty) * static_cast<size_t>(p->width) + static_cast<size_t>(tx)) * 4];
        const float a = weight * static_cast<float>(t[3]) / 255.0f;
        const uint8_t color[3] = {tint ? tint->r : t[0], tint ? tint->g : t[1], tint ? tint->b : t[2]};
        for (int c = 0; c < 3; ++c) sum[c] += a * static_cast<float>(color[c]) / 255.0f;
        sum[3] += a;
    };
    const int x0 = std::max(0, static_cast<int>(std::lround(x * scale_))), x1 = std::min(width_, static_cast<int>(std::lround((x + w) * scale_)));
    const int y0 = std::max(0, static_cast<int>(std::lround(y * scale_))), y1 = std::min(height_, static_cast<int>(std::lround((y + h) * scale_)));
    // Shrunk, a pixel takes in several of the picture's.
    const int taps = std::clamp(static_cast<int>(std::ceil(static_cast<float>(p->height) / std::max(h * scale_, 1.0f))), 1, 4);
    for (int py = y0; py < y1; ++py)
        for (int px = x0; px < x1; ++px) {
            float sum[4] = {};
            for (int i = 0; i < taps * taps; ++i) {
                const float ox = (static_cast<float>(i % taps) + 0.5f) / static_cast<float>(taps), oy = (static_cast<float>(i / taps) + 0.5f) / static_cast<float>(taps);
                const float u = along((static_cast<float>(px) + ox) / scale_ - x, all, border_x, p->width) - 0.5f;
                const float v = along((static_cast<float>(py) + oy) / scale_ - y, h, border_y, p->height) - 0.5f;
                const int tx = static_cast<int>(std::floor(u)), ty = static_cast<int>(std::floor(v));
                const float fx = u - static_cast<float>(tx), fy = v - static_cast<float>(ty), one = 1.0f / static_cast<float>(taps * taps);
                texel(tx, ty, one * (1 - fx) * (1 - fy), sum), texel(tx + 1, ty, one * fx * (1 - fy), sum);
                texel(tx, ty + 1, one * (1 - fx) * fy, sum), texel(tx + 1, ty + 1, one * fx * fy, sum);
            }
            float* to = &rgba_[(static_cast<size_t>(py) * static_cast<size_t>(width_) + static_cast<size_t>(px)) * 4];
            for (int c = 0; c < 4; ++c) to[c] = sum[c] + to[c] * (1 - sum[3]);
        }
    return true;
}

void Canvas::text(const std::string& text, float x, float y, Font font, float size, Color color, float outline) {
    std::vector<float> cover(static_cast<size_t>(width_) * static_cast<size_t>(height_));
    const auto add = [&](int px, int py, float much) {
        if (px < 0 || py < 0 || px >= width_ || py >= height_) return;
        float& c = cover[static_cast<size_t>(py) * static_cast<size_t>(width_) + static_cast<size_t>(px)];
        c = std::min(1.0f, c + much);
    };
    const Loaded& l = loaded();
    const int f = static_cast<int>(font);
    if (!l.ok[f]) {
        const float pixel = size * kCaps / kGlyphRows * scale_, top = y * scale_ - 0.5f * pixel * kGlyphRows;
        lay_out(text, font, size, [&](int c, float at) {
            const Glyph* g = glyph(static_cast<char>(c));
            const float left = (x + at) * scale_;
            for (int py = static_cast<int>(top); py < static_cast<int>(top + pixel * kGlyphRows) + 1; ++py)
                for (int px = static_cast<int>(left); px < static_cast<int>(left + pixel * static_cast<float>(g->width)) + 1; ++px) {
                    const int gx = static_cast<int>(std::floor((static_cast<float>(px) + 0.5f - left) / pixel));
                    const int gy = static_cast<int>(std::floor((static_cast<float>(py) + 0.5f - top) / pixel));
                    if (gx >= 0 && gx < g->width && gy >= 0 && gy < kGlyphRows && (g->rows[gy] >> (g->width - 1 - gx) & 1)) add(px, py, 1);
                }
        });
    } else {
        const stbtt_fontinfo* info = &l.info[f];
        const float k = stbtt_ScaleForMappingEmToPixels(info, size * scale_);
        const float base = (y + 0.5f * kCaps * size) * scale_;
        lay_out(text, font, size, [&](int g, float at) {
            const float left = (x + at) * scale_;
            const int whole_x = static_cast<int>(std::floor(left)), whole_y = static_cast<int>(std::floor(base));
            int w = 0, h = 0, ox = 0, oy = 0;
            uint8_t* bits = stbtt_GetGlyphBitmapSubpixel(info, k, k, left - static_cast<float>(whole_x), base - static_cast<float>(whole_y),
                                                        g, &w, &h, &ox, &oy);
            for (int py = 0; py < h; ++py)
                for (int px = 0; px < w; ++px) add(whole_x + ox + px, whole_y + oy + py, static_cast<float>(bits[py * w + px]) / 255.0f);
            stbtt_FreeBitmap(bits, nullptr);
        });
    }
    if (outline > 0) {
        const float reach = outline * scale_;
        const int most = static_cast<int>(std::ceil(reach));
        std::vector<float> edge(cover.size());
        for (int py = 0; py < height_; ++py)
            for (int px = 0; px < width_; ++px) {
                const float c = cover[static_cast<size_t>(py) * static_cast<size_t>(width_) + static_cast<size_t>(px)];
                if (c <= 0) continue;
                for (int dy = std::max(-most, -py); dy <= std::min(most, height_ - 1 - py); ++dy)
                    for (int dx = std::max(-most, -px); dx <= std::min(most, width_ - 1 - px); ++dx) {
                        const float near_it = c * std::clamp(reach + 0.5f - std::hypot(static_cast<float>(dx), static_cast<float>(dy)), 0.0f, 1.0f);
                        float& e = edge[static_cast<size_t>(py + dy) * static_cast<size_t>(width_) + static_cast<size_t>(px + dx)];
                        e = std::max(e, near_it);
                    }
            }
        for (int py = 0; py < height_; ++py)
            for (int px = 0; px < width_; ++px)
                over(px, py, {kDark.r, kDark.g, kDark.b, 225}, edge[static_cast<size_t>(py) * static_cast<size_t>(width_) + static_cast<size_t>(px)]);
    }
    for (int py = 0; py < height_; ++py)
        for (int px = 0; px < width_; ++px) over(px, py, color, cover[static_cast<size_t>(py) * static_cast<size_t>(width_) + static_cast<size_t>(px)]);
}

AmmoPicture Canvas::label() const {
    AmmoPicture out;
    out.width = width_, out.height = height_;
    out.rgba.resize(rgba_.size());
    const size_t row = static_cast<size_t>(width_) * 4;
    for (int y = 0; y < height_; ++y)
        for (size_t i = 0; i < row; ++i)
            out.rgba[static_cast<size_t>(height_ - 1 - y) * row + i] =
                static_cast<uint8_t>(std::clamp(rgba_[static_cast<size_t>(y) * row + i], 0.0f, 1.0f) * 255.0f + 0.5f);
    return out;
}

std::vector<uint8_t> Canvas::tile() const {
    std::vector<uint8_t> out(rgba_.size());
    for (size_t i = 0; i < rgba_.size(); i += 4) {
        const float a = rgba_[i + 3];
        for (size_t c = 0; c < 3; ++c) out[i + c] = static_cast<uint8_t>(std::clamp(a > 0 ? rgba_[i + c] / a : 0, 0.0f, 1.0f) * 255.0f + 0.5f);
        out[i + 3] = static_cast<uint8_t>(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f);
    }
    return out;
}

}  // namespace hvr::ui
