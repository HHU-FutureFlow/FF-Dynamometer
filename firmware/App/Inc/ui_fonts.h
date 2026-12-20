#ifndef UI_FONTS_H
#define UI_FONTS_H

#include <stdint.h>

#define FONT_BIG_W 20U
#define FONT_BIG_H 28U
#define FONT_CAP_W 12U
#define FONT_CAP_H 20U
#define FONT_MED_W 7U
#define FONT_MED_H 14U

const uint8_t *ui_font_big_glyph(char ch);
const uint8_t *ui_font_cap_glyph(char ch);
const uint8_t *ui_font_med_glyph(char ch);

#endif /* UI_FONTS_H */
