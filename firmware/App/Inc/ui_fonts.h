/**
 * @file ui_fonts.h
 * @brief Auto-generated baseline-aligned 1bpp bitmap font tables.
 */
#ifndef UI_FONTS_H
#define UI_FONTS_H

#include <stdint.h>

#define FONT_BIG_W 20U
#define FONT_BIG_H 28U
#define FONT_CAP_W 11U
#define FONT_CAP_H 18U
#define FONT_VAL_W 9U
#define FONT_VAL_H 16U
#define FONT_MED_W 8U
#define FONT_MED_H 14U

/* Single-byte special glyph codes (mapped inside FONT_VAL and FONT_MED) */
#define UI_CH_DEG  '~'
#define UI_CH_OHM  '\x7F'

extern uint8_t g_asset_ram[4688];
void ui_lz_unpack(const uint8_t *src, uint32_t src_len, uint8_t *dst);
void ui_fonts_init(void);

const uint8_t *ui_font_big_glyph(char ch);
const uint8_t *ui_font_cap_glyph(char ch);
const uint8_t *ui_font_val_glyph(char ch);
const uint8_t *ui_font_med_glyph(char ch);

#endif /* UI_FONTS_H */
