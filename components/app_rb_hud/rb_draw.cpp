// SPDX-License-Identifier: Apache-2.0
// See rb_draw.h. Coverage composes over what the layer holds: a pill first,
// then its words over it.
#include "rb_draw.h"

#include <string.h>

#include <algorithm>

#include "rb_font_data.h"

namespace {
inline uint16_t to565(uint32_t rgb)
{
    return uint16_t(((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x1F));
}
inline uint16_t mix(uint16_t a, uint16_t b, int k)  // k 0..32: a to b
{
    uint32_t x = (a | uint32_t(a) << 16) & 0x07E0F81Fu, y = (b | uint32_t(b) << 16) & 0x07E0F81Fu;
    const uint32_t r = ((x * uint32_t(32 - k) + y * uint32_t(k)) >> 5) & 0x07E0F81Fu;
    return uint16_t(r | r >> 16);
}
// One pixel of coverage cov (0..255) of colour c over the layer.
inline void plot(rb_overlay_t *o, int x, int y, uint16_t c, int cov)
{
    if (cov <= 0 || unsigned(x) >= RB_OVERLAY_W || unsigned(y) >= RB_OVERLAY_H) {
        return;
    }
    const size_t i = size_t(y) * RB_OVERLAY_W + x;
    const int a = o->alpha[i];
    if (a == 0 || cov >= 255) {
        o->color[i] = c;
    } else {
        o->color[i] = mix(o->color[i], c, cov >> 3);
    }
    o->alpha[i] = uint8_t(std::min(255, a + cov - a * cov / 255));
    o->blocks[y] |= uint16_t(1u << (x / RB_OVERLAY_BLOCK));
}

const rb_font_t &font(rb_text_size_t s)
{
    return RB_FONTS[std::clamp<int>(s, 0, RB_FONT_COUNT - 1)];
}

// The next code point of a UTF-8 string (0 at its end).
uint32_t next_cp(const char * &p)
{
    const uint8_t c = uint8_t(*p);
    if (!c) {
        return 0;
    }
    if (c < 0x80) {
        ++p;
        return c;
    }
    int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
    uint32_t cp = c & (0x3F >> n);
    ++p;
    while (n-- && (uint8_t(*p) & 0xC0) == 0x80) {
        cp = cp << 6 | (uint8_t(*p++) & 0x3F);
    }
    return cp;
}
int glyph_index(uint32_t cp)  // -1: none (a space, or not in the font)
{
    if (cp >= RB_FONT_FIRST && cp < RB_FONT_ASCII_END) {
        return int(cp - RB_FONT_FIRST);
    }
    for (size_t k = 0; k < sizeof(RB_FONT_EXTRA) / sizeof(RB_FONT_EXTRA[0]); ++k) {
        if (RB_FONT_EXTRA[k] == cp) {
            return int(RB_FONT_ASCII_END - RB_FONT_FIRST + k);
        }
    }
    return -1;
}
int advance(const rb_font_t &f, uint32_t cp)
{
    const int g = glyph_index(cp);
    return g < 0 ? f.space : int(f.glyphs[g][1]);
}
int width_of(const rb_font_t &f, const char *s, const char *end)
{
    int w = 0;
    while (s < end && *s) {
        w += advance(f, next_cp(s));
    }
    return w;
}
void draw_run(rb_overlay_t *o, const rb_font_t &f, int x, int y, uint16_t c, int alpha, const char *s, const char *end)
{
    while (s < end && *s) {
        const uint32_t cp = next_cp(s);
        const int g = glyph_index(cp);
        if (g < 0) {
            x += f.space;
            continue;
        }
        const int w = int(f.glyphs[g][1]);
        const uint8_t *bits = f.bits + f.glyphs[g][0];
        for (int gy = 0; gy < f.height; ++gy) {
            for (int gx = 0; gx < w; ++gx) {
                const int cov = bits[gy * w + gx];
                if (cov) {
                    plot(o, x + gx, y + gy, c, cov * alpha / 255);
                }
            }
        }
        x += w;
    }
}
}  // namespace

void rb_fill_round(rb_overlay_t *o, int x, int y, int w, int h, int r, uint32_t rgb, int alpha)
{
    const uint16_t c = to565(rgb);
    r = std::min({r, w / 2, h / 2});
    for (int j = 0; j < h; ++j) {
        const int py = y + j;
        if (unsigned(py) >= RB_OVERLAY_H) {
            continue;
        }
        // the corners: distance from the corner circle's centre, with a soft edge
        const int dy = j < r ? r - j : j >= h - r ? j - (h - r - 1) : 0;
        if (alpha >= 255 && dy == 0) {  // (opaque, between the corners: the whole row written straight)
            const int x0 = std::max(0, x), x1 = std::min(RB_OVERLAY_W, x + w);
            if (x1 > x0) {
                uint16_t *pc = o->color + size_t(py) * RB_OVERLAY_W;
                uint8_t *pa = o->alpha + size_t(py) * RB_OVERLAY_W;
                for (int i = x0; i < x1; ++i) {
                    pc[i] = c, pa[i] = 255;
                }
                for (int b = x0 / RB_OVERLAY_BLOCK; b <= (x1 - 1) / RB_OVERLAY_BLOCK; ++b) {
                    o->blocks[py] |= uint16_t(1u << b);
                }
            }
            continue;
        }
        for (int i = 0; i < w; ++i) {
            const int dx = i < r ? r - i : i >= w - r ? i - (w - r - 1) : 0;
            int cov = alpha;
            if (dx && dy) {
                const int d2 = dx * dx + dy * dy, r2 = r * r;
                if (d2 > r2 + r) {
                    continue;
                }
                if (d2 > r2 - r) {
                    cov = alpha * (r2 + r - d2) / (2 * r);
                }
            }
            plot(o, x + i, py, c, cov);
        }
    }
}

void rb_fill_fade(rb_overlay_t *o, int y, int h, int dark_top, int dark_bottom)
{
    for (int j = 0; j < h; ++j) {  // the game's rows darkened as they are sent (no pixels drawn)
        const float t = float(j) / float(std::max(1, h - 1)), e = t * t * (3 - 2 * t);
        const int dark = int(float(dark_top) + float(dark_bottom - dark_top) * e);
        if (unsigned(y + j) < RB_OVERLAY_H) {
            o->shade[y + j] = uint8_t(std::min<int>(o->shade[y + j], std::clamp(32 - dark * 32 / 255, 0, 32)));
        }
    }
}

void rb_fill_circle(rb_overlay_t *o, int cx, int cy, int r, uint32_t rgb, int alpha)
{
    rb_fill_round(o, cx - r, cy - r, 2 * r, 2 * r, r, rgb, alpha);
}

void rb_bitmap_pal(rb_overlay_t *o, int x, int y, int scale, const char *const *rows, int n_rows, const char *keys, const uint32_t *colours, int alpha)
{
    for (int j = 0; j < n_rows; ++j) {
        for (int i = 0; rows[j][i]; ++i) {
            const char *k = strchr(keys, rows[j][i]);
            if (!k || !rows[j][i]) {
                continue;
            }
            const uint16_t c = to565(colours[k - keys]);
            for (int v = 0; v < scale; ++v) {
                for (int u = 0; u < scale; ++u) {
                    plot(o, x + i * scale + u, y + j * scale + v, c, alpha);
                }
            }
        }
    }
}

void rb_bitmap(rb_overlay_t *o, int x, int y, int scale, const char *const *rows, int n_rows, uint32_t rgb, uint32_t rgb2, int alpha)
{
    const uint16_t c = to565(rgb), c2 = to565(rgb2);
    for (int j = 0; j < n_rows; ++j) {
        for (int i = 0; rows[j][i]; ++i) {
            const char ch = rows[j][i];
            if (ch != '#' && ch != '+') {
                continue;
            }
            for (int v = 0; v < scale; ++v) {
                for (int u = 0; u < scale; ++u) {
                    plot(o, x + i * scale + u, y + j * scale + v, ch == '#' ? c : c2, alpha);
                }
            }
        }
    }
}

int rb_text_width(rb_text_size_t size, const char *utf8)
{
    return width_of(font(size), utf8, utf8 + strlen(utf8));
}

int rb_text_height(rb_text_size_t size)
{
    return font(size).height;
}

int rb_text(rb_overlay_t *o, rb_text_size_t size, int x, int y, int w, rb_align_t align, uint32_t rgb, int alpha, int wrap,
            int max_lines, const char *utf8)
{
    const rb_font_t &f = font(size);
    const uint16_t c = to565(rgb);
    const char *p = utf8;
    int lines = 0;
    while (*p && lines < std::max(1, max_lines)) {
        // the longest run that fits (breaking at a space or a newline)
        const char *end = p, *fit = nullptr;
        while (*end && *end != '\n') {
            const char *q = end;
            next_cp(q);
            if (width_of(f, p, q) > w && wrap) {
                break;
            }
            if (*q == ' ' || *q == '\n' || !*q) {
                fit = q;
            }
            end = q;
        }
        const bool last = lines + 1 >= std::max(1, max_lines);
        const char *stop = (*end == '\n' || !*end || !wrap) ? end : (fit ? fit : end);
        const char *dots = nullptr;
        if (last && *stop && *stop != '\n' && wrap) {  // more than fits: an ellipsis
            dots = "\xE2\x80\xA6";
        }
        int tw = width_of(f, p, stop) + (dots ? width_of(f, dots, dots + 3) : 0);
        const int tx = align == RB_ALIGN_CENTER ? x + (w - tw) / 2 : align == RB_ALIGN_RIGHT ? x + w - tw : x;
        if (o) {  // (none: only measured)
            draw_run(o, f, tx, y, c, alpha, p, stop);
            if (dots) {
                draw_run(o, f, tx + width_of(f, p, stop), y, c, alpha, dots, dots + 3);
            }
        }
        ++lines;
        y += f.height;
        p = stop;
        while (*p == ' ' || *p == '\n') {
            ++p;
        }
        if (!wrap) {
            break;
        }
    }
    return lines;
}
