/* FONTS.CV: proportional 1-bit fonts.
 * u16 count; u16 offset[count]; for each font, 8 bytes before its glyph
 * data: first, last, bytes_per_row, first_row, last_row, hpad, vpad, 0;
 * before those, one width byte per character. Glyph data is row-major
 * across all characters: row 0 of every char, then row 1, ... MSB = left. */
#ifndef CA_FONT_H
#define CA_FONT_H
#include "../core/types.h"

typedef struct {
    int first, last;        /* character range */
    int bpr;                /* bytes per glyph row */
    int first_row, last_row;
    int height;             /* last_row - first_row + 1 */
    int hpad, vpad;         /* extra spacing after each char / line */
    u8 width[256];
    const u8 *rows;         /* points into CaFonts.data */
} CaFont;

typedef struct {
    u8 *data;
    size_t len;
    int count;
    CaFont font[8];
} CaFonts;

bool ca_fonts_load(CaFonts *f);
void ca_fonts_free(CaFonts *f);

/* Draw text into an 8-bit page (pitch = page width). Characters outside the
 * font's range are skipped. Returns the x position after the last char. */
int ca_font_draw(const CaFont *f, u8 *page, int pw, int ph, int x, int y,
                 const char *s, u8 colour);
int ca_font_text_width(const CaFont *f, const char *s);

#endif
