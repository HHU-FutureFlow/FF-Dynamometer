/**
 * @file st7789.h
 * @brief ST7789V 320x172 RGB565 LCD driver (bit-bang SPI + TIM2 PWM backlight).
 */
#ifndef ST7789_H
#define ST7789_H

#include <stdint.h>

#define LCD_WIDTH  320U
#define LCD_HEIGHT 172U

/* RGB565 palette */
#define COLOR_BLACK       0x0000U
#define COLOR_WHITE       0xFFFFU
#define COLOR_NAVY_FILL   0x08A4U /* Dark slate/navy capsule fill */
#define COLOR_CARD_FILL   0x0863U /* Subtle card fill for stats/set */
#define COLOR_TILE_FILL   0x1148U /* Deep steel-blue tile fill */
#define COLOR_TILE_EDGE   0x5C37U /* Steel-blue border */
#define COLOR_GRID_DARK   0x2145U /* Subtle oscilloscope grid */
#define COLOR_ORANGE      0xFCC0U /* U/V capsule border & hot temp */
#define COLOR_ORANGE_DIM  0x9300U /* Muted orange secondary label */
#define COLOR_GREEN       0x2F2DU /* I/A capsule border & RUN */
#define COLOR_BLUE        0x3CFFU /* P/W capsule border */
#define COLOR_CYAN        0x3E7FU /* USB active badge / avg */
#define COLOR_YELLOW      0xFEA0U /* CAU caution & ! alert */
#define COLOR_AMBER       0xFD20U /* HOLD freeze indicator */
#define COLOR_RED         0xF9E6U /* ERR / severe fault */
#define COLOR_PURPLE      0xB3DFU /* Soft violet for R LOAD card */
#define COLOR_DIM_GRAY    0xBDF7U /* Secondary label text */
#define COLOR_MUTED_GRAY  0x73AEU /* Subtle hint / inactive pip */

#ifndef UI_HOST_TEST
void st7789_init(uint8_t rotation, uint8_t invert, uint8_t bgr);
void st7789_set_backlight(uint8_t pct);
void st7789_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color565);
void st7789_draw_round_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                            uint8_t r, uint16_t border, uint16_t fill);
void st7789_draw_round_rect_bg(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                               uint8_t r, uint16_t border, uint16_t fill, uint16_t bg);
void st7789_draw_glyph_1bpp(uint16_t x, uint16_t y, uint8_t w, uint8_t h,
                            const uint8_t *bmp, uint16_t fg, uint16_t bg);
void st7789_draw_glyph_1bpp_hl(uint16_t x, int16_t y, uint8_t w, uint8_t h,
                               const uint8_t *bmp,
                               uint16_t fg, uint16_t bg,
                               uint16_t fg_hl, uint16_t bg_hl,
                               int16_t hl_y0, int16_t hl_y1,
                               int16_t clip_y0, int16_t clip_y1);
void st7789_draw_progress_bar(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                              uint8_t pct, uint16_t fg, uint16_t bg);
void st7789_blit_rect_rgb565(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                             const uint16_t *pixels);
void st7789_draw_rle_2bpp_fx(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                             const uint8_t *rle, uint32_t rle_len,
                             const uint16_t pal[4],
                             uint16_t clip_x1,
                             uint16_t hi_x0, uint16_t hi_x1,
                             const uint16_t hi_pal[4]);
void st7789_draw_tagged_rle_2bpp(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                 const uint8_t *rle, uint32_t rle_len,
                                 const uint16_t pal_a[4],
                                 const uint16_t pal_b[4]);
#endif

#endif /* ST7789_H */
