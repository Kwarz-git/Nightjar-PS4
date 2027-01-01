// Rectangles, text and the logo, drawn by the CPU.
#include <string.h>

#include "app.h"

extern const uint8_t font_data[];

typedef struct Glyph {
    uint32_t code, offset;
    int left, top, width, height, advance;
} Glyph;

static uint32_t read32(const uint8_t *at) {
    uint32_t value;
    memcpy(&value, at, 4);
    return value;
}

static int read16(const uint8_t *at) {
    int16_t value;
    memcpy(&value, at, 2);
    return value;
}

// The tables scripts/gen-assets.py writes, one a size; codes are in rising order.
static int find_glyph(int size, uint32_t code, Glyph *glyph) {
    const uint8_t *table = font_data;
    for (int i = 0; i < size; i++)
        table += 4 + read32(table) * 18;
    int low = 0, high = (int)read32(table) - 1;
    while (low <= high) {
        int middle = (low + high) / 2;
        const uint8_t *entry = table + 4 + middle * 18;
        uint32_t found = read32(entry);
        if (found < code)
            low = middle + 1;
        else if (found > code)
            high = middle - 1;
        else {
            glyph->code = code;
            glyph->left = read16(entry + 4);
            glyph->top = read16(entry + 6);
            glyph->width = read16(entry + 8);
            glyph->height = read16(entry + 10);
            glyph->advance = read16(entry + 12);
            glyph->offset = read32(entry + 14);
            return 1;
        }
    }
    return 0;
}

static uint32_t next_code(const char **text) {
    const uint8_t *at = (const uint8_t *)*text;
    uint32_t code = *at++;
    int more = code >= 0xf0 ? 3 : code >= 0xe0 ? 2 : code >= 0xc0 ? 1 : 0;
    if (more)
        code &= 0x3f >> more;
    for (; more && (*at & 0xc0) == 0x80; more--)
        code = code << 6 | (*at++ & 0x3f);
    *text = (const char *)at;
    return code;
}

static uint32_t mix(uint32_t under, uint32_t over, int alpha) {
    uint32_t red_blue = ((over & 0xff00ff) * alpha + (under & 0xff00ff) * (255 - alpha)) >> 8;
    uint32_t green = ((over & 0x00ff00) * alpha + (under & 0x00ff00) * (255 - alpha)) >> 8;
    return 0xff000000u | (red_blue & 0xff00ff) | (green & 0x00ff00);
}

void gfx_fill(Canvas *canvas, int x, int y, int width, int height, uint32_t color) {
    for (int row = y < 0 ? 0 : y; row < y + height && row < canvas->height; row++) {
        uint32_t *line = canvas->pixels + (size_t)row * canvas->width;
        for (int column = x < 0 ? 0 : x; column < x + width && column < canvas->width; column++)
            line[column] = color;
    }
}

void gfx_round(Canvas *canvas, int x, int y, int width, int height, int radius, uint32_t color) {
    gfx_fill(canvas, x, y + radius, width, height - 2 * radius, color);
    for (int row = 0; row < radius; row++) {
        // How far the corner's circle pulls this row in, in sixteenths of a pixel.
        int dy = (radius - row) * 16 - 8, dx = 0;
        while ((dx + 1) * (dx + 1) + dy * dy <= radius * radius * 256)
            dx++;
        int inset = radius * 16 - dx, whole = inset / 16, cover = 255 - (inset % 16) * 16;
        for (int side = 0; side < 2; side++) {
            int line = side ? y + height - 1 - row : y + row;
            if (line < 0 || line >= canvas->height)
                continue;
            gfx_fill(canvas, x + whole + 1, line, width - 2 * whole - 2, 1, color);
            int ends[2] = {x + whole, x + width - 1 - whole};
            for (int i = 0; i < 2; i++)
                if (ends[i] >= 0 && ends[i] < canvas->width) {
                    uint32_t *pixel = canvas->pixels + (size_t)line * canvas->width + ends[i];
                    *pixel = mix(*pixel, color, cover);
                }
        }
    }
}

int gfx_text_width(int size, const char *text) {
    int width = 0;
    Glyph glyph;
    while (*text)
        if (find_glyph(size, next_code(&text), &glyph))
            width += glyph.advance;
    return width;
}

static int draw_glyph(Canvas *canvas, int x, int y, int size, uint32_t color, uint32_t code) {
    Glyph glyph;
    if (!find_glyph(size, code, &glyph))
        return 0;
    const uint8_t *coverage = font_data + glyph.offset;
    for (int row = 0; row < glyph.height; row++) {
        int line = y + glyph.top + row;
        if (line < 0 || line >= canvas->height)
            continue;
        for (int column = 0; column < glyph.width; column++) {
            int at = x + glyph.left + column, alpha = coverage[row * glyph.width + column];
            if (alpha && at >= 0 && at < canvas->width) {
                uint32_t *pixel = canvas->pixels + (size_t)line * canvas->width + at;
                *pixel = mix(*pixel, color, alpha);
            }
        }
    }
    return glyph.advance;
}

void gfx_text(Canvas *canvas, int x, int y, int size, uint32_t color, const char *text, int max) {
    int cut = max && gfx_text_width(size, text) > max;
    int end = x + max - (cut ? gfx_text_width(size, "…") : 0);
    while (*text) {
        uint32_t code = next_code(&text);
        Glyph glyph;
        if (cut && find_glyph(size, code, &glyph) && x + glyph.advance > end) {
            draw_glyph(canvas, x, y, size, color, 0x2026);
            return;
        }
        x += draw_glyph(canvas, x, y, size, color, code);
    }
}

void gfx_image(Canvas *canvas, int x, int y, int side, const uint8_t *bgra) {
    for (int row = 0; row < side && y + row < canvas->height; row++)
        memcpy(canvas->pixels + (size_t)(y + row) * canvas->width + x, bgra + (size_t)row * side * 4,
               (size_t)side * 4);
}
