#include "st7789.h"
#include "board_pins.h"
#include "stm32f1xx_hal.h"
#include <stdbool.h>
#include <stddef.h>

#define LCD_COL_START 0U
#define LCD_ROW_START 34U

#define CS_LOW()   (LCD_CS_PORT->BRR = LCD_CS_PIN)
#define CS_HIGH()  (LCD_CS_PORT->BSRR = LCD_CS_PIN)
#define DC_CMD()   (LCD_DC_PORT->BRR = LCD_DC_PIN)
#define DC_DATA()  (LCD_DC_PORT->BSRR = LCD_DC_PIN)
#define RES_LOW()  (LCD_RES_PORT->BRR = LCD_RES_PIN)
#define RES_HIGH() (LCD_RES_PORT->BSRR = LCD_RES_PIN)

extern TIM_HandleTypeDef htim2;

#define SPI_BIT(b, mask)                                                       \
  do {                                                                         \
    GPIOA->BSRR = ((b) & (mask))                                               \
                      ? ((uint32_t)LCD_SDA_PIN | ((uint32_t)LCD_SCL_PIN << 16U)) \
                      : (((uint32_t)LCD_SDA_PIN | (uint32_t)LCD_SCL_PIN) << 16U); \
    __NOP();                                                                   \
    GPIOA->BSRR = LCD_SCL_PIN;                                                 \
    __NOP();                                                                   \
  } while (0)

static inline void spi_tx_byte(uint8_t b) {
  SPI_BIT(b, 0x80U);
  SPI_BIT(b, 0x40U);
  SPI_BIT(b, 0x20U);
  SPI_BIT(b, 0x10U);
  SPI_BIT(b, 0x08U);
  SPI_BIT(b, 0x04U);
  SPI_BIT(b, 0x02U);
  SPI_BIT(b, 0x01U);
  GPIOA->BRR = LCD_SCL_PIN;
}

static inline void spi_tx_u16(uint16_t c) {
  spi_tx_byte((uint8_t)(c >> 8U));
  spi_tx_byte((uint8_t)(c & 0xFFU));
}

static void write_cmd(uint8_t cmd) {
  DC_CMD();
  CS_LOW();
  spi_tx_byte(cmd);
  CS_HIGH();
}

static void write_data8(uint8_t d) {
  DC_DATA();
  CS_LOW();
  spi_tx_byte(d);
  CS_HIGH();
}

static void set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
  uint16_t xs = (uint16_t)(x0 + LCD_COL_START);
  uint16_t xe = (uint16_t)(x1 + LCD_COL_START);
  uint16_t ys = (uint16_t)(y0 + LCD_ROW_START);
  uint16_t ye = (uint16_t)(y1 + LCD_ROW_START);

  write_cmd(0x2AU);
  DC_DATA();
  CS_LOW();
  spi_tx_u16(xs);
  spi_tx_u16(xe);
  CS_HIGH();

  write_cmd(0x2BU);
  DC_DATA();
  CS_LOW();
  spi_tx_u16(ys);
  spi_tx_u16(ye);
  CS_HIGH();

  write_cmd(0x2CU);
}

void st7789_set_backlight(uint8_t pct) {
  if (pct > 100U) pct = 100U;
  /* Active-LOW P-MOSFET on TIM2_CH3 (ARR=999): pct=100 -> pulse=0 (always LOW) */
  uint32_t pulse = ((uint32_t)(100U - pct) * 999U) / 100U;
  __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_3, pulse);
}

void st7789_init(uint8_t rotation, uint8_t invert, uint8_t bgr) {
  CS_HIGH();
  GPIOA->BRR = LCD_SCL_PIN;

  RES_LOW();
  HAL_Delay(10U);
  RES_HIGH();
  HAL_Delay(120U);

  write_cmd(0x11U);
  HAL_Delay(120U);

  uint8_t mad = (rotation ? 0xA0U : 0x60U) | (bgr ? 0x08U : 0x00U);
  write_cmd(0x36U);
  write_data8(mad);

  write_cmd(0x3AU);
  write_data8(0x55U);

  write_cmd(0xB2U);
  write_data8(0x0CU);
  write_data8(0x0CU);
  write_data8(0x00U);
  write_data8(0x33U);
  write_data8(0x33U);

  write_cmd(0xB7U);
  write_data8(0x35U);

  write_cmd(0xBBU);
  write_data8(0x35U);

  write_cmd(0xC0U);
  write_data8(0x2CU);

  write_cmd(0xC2U);
  write_data8(0x01U);

  write_cmd(0xC3U);
  write_data8(0x13U);

  write_cmd(0xC4U);
  write_data8(0x20U);

  write_cmd(0xC6U);
  write_data8(0x0FU);

  write_cmd(0xD0U);
  write_data8(0xA4U);
  write_data8(0xA1U);

  write_cmd(invert ? 0x21U : 0x20U);
  write_cmd(0x29U);
  HAL_Delay(10U);

  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);
}

void st7789_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color565) {
  if (w == 0U || h == 0U || x >= LCD_WIDTH || y >= LCD_HEIGHT) return;
  if (x + w > LCD_WIDTH) w = (uint16_t)(LCD_WIDTH - x);
  if (y + h > LCD_HEIGHT) h = (uint16_t)(LCD_HEIGHT - y);

  set_window(x, y, (uint16_t)(x + w - 1U), (uint16_t)(y + h - 1U));
  uint32_t total = (uint32_t)w * (uint32_t)h;
  uint8_t hi = (uint8_t)(color565 >> 8U);
  uint8_t lo = (uint8_t)(color565 & 0xFFU);

  DC_DATA();
  CS_LOW();
  while (total-- > 0U) {
    spi_tx_byte(hi);
    spi_tx_byte(lo);
  }
  CS_HIGH();
}

void st7789_draw_round_rect_bg(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                               uint8_t r, uint16_t border, uint16_t fill, uint16_t bg) {
  if (w < 4U || h < 4U) return;
  set_window(x, y, (uint16_t)(x + w - 1U), (uint16_t)(y + h - 1U));

  uint16_t r_out2 = (uint16_t)r * (uint16_t)r;
  uint16_t r_in = (r > 2U) ? (uint16_t)(r - 2U) : 0U;
  uint16_t r_in2 = r_in * r_in;

  DC_DATA();
  CS_LOW();
  for (uint16_t py = 0U; py < h; py++) {
    uint16_t dy = 0U;
    if (py < r) dy = (uint16_t)(r - py);
    else if (py >= h - r) dy = (uint16_t)(py - (h - 1U - r));

    for (uint16_t px = 0U; px < w; px++) {
      uint16_t c = fill;
      uint16_t dx = 0U;
      if (px < r) dx = (uint16_t)(r - px);
      else if (px >= w - r) dx = (uint16_t)(px - (w - 1U - r));

      if (dx > 0U && dy > 0U) {
        uint16_t d2 = (uint16_t)(dx * dx + dy * dy);
        if (d2 > r_out2) {
          c = bg;
        } else if (d2 > r_in2) {
          c = border;
        }
      } else if (px < 2U || px >= w - 2U || py < 2U || py >= h - 2U) {
        c = border;
      }
      spi_tx_u16(c);
    }
  }
  CS_HIGH();
}

void st7789_draw_round_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                            uint8_t r, uint16_t border, uint16_t fill) {
  st7789_draw_round_rect_bg(x, y, w, h, r, border, fill, COLOR_BLACK);
}

void st7789_draw_progress_bar(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                              uint8_t pct, uint16_t fg, uint16_t bg) {
  if (pct > 100U) pct = 100U;
  uint16_t fill_w = (uint16_t)(((uint32_t)w * (uint32_t)pct) / 100U);
  if (fill_w > 0U) st7789_fill_rect(x, y, fill_w, h, fg);
  if (fill_w < w) st7789_fill_rect((uint16_t)(x + fill_w), y, (uint16_t)(w - fill_w), h, bg);
}

void st7789_blit_rect_rgb565(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                             const uint16_t *pixels) {
  if (!pixels || w == 0U || h == 0U || x >= LCD_WIDTH || y >= LCD_HEIGHT) return;
  if (x + w > LCD_WIDTH) w = (uint16_t)(LCD_WIDTH - x);
  if (y + h > LCD_HEIGHT) h = (uint16_t)(LCD_HEIGHT - y);

  set_window(x, y, (uint16_t)(x + w - 1U), (uint16_t)(y + h - 1U));
  uint32_t total = (uint32_t)w * (uint32_t)h;
  DC_DATA();
  CS_LOW();
  while (total-- > 0U) {
    spi_tx_u16(*pixels++);
  }
  CS_HIGH();
}

void st7789_draw_glyph_1bpp(uint16_t x, uint16_t y, uint8_t w, uint8_t h,
                            const uint8_t *bmp, uint16_t fg, uint16_t bg) {
  if (!bmp || w == 0U || h == 0U) return;
  set_window(x, y, (uint16_t)(x + w - 1U), (uint16_t)(y + h - 1U));

  uint8_t row_bytes = (uint8_t)((w + 7U) / 8U);
  DC_DATA();
  CS_LOW();
  for (uint8_t py = 0U; py < h; py++) {
    const uint8_t *row = bmp + (py * row_bytes);
    for (uint8_t px = 0U; px < w; px++) {
      uint8_t bit = (uint8_t)(row[px >> 3U] & (0x80U >> (px & 7U)));
      spi_tx_u16(bit ? fg : bg);
    }
  }
  CS_HIGH();
}

void st7789_draw_glyph_1bpp_hl(uint16_t x, int16_t y, uint8_t w, uint8_t h,
                               const uint8_t *bmp,
                               uint16_t fg, uint16_t bg,
                               uint16_t fg_hl, uint16_t bg_hl,
                               int16_t hl_y0, int16_t hl_y1,
                               int16_t clip_y0, int16_t clip_y1) {
  if (!bmp || w == 0U || h == 0U || x >= LCD_WIDTH) return;
  int16_t y0 = (y < clip_y0) ? clip_y0 : y;
  int16_t y1 = ((int16_t)(y + h) > clip_y1) ? clip_y1 : (int16_t)(y + h);
  if (y0 < 0) y0 = 0;
  if (y1 > (int16_t)LCD_HEIGHT) y1 = (int16_t)LCD_HEIGHT;
  if (y0 >= y1) return;

  uint16_t dw = (x + w > LCD_WIDTH) ? (uint16_t)(LCD_WIDTH - x) : (uint16_t)w;
  set_window(x, (uint16_t)y0, (uint16_t)(x + dw - 1U), (uint16_t)(y1 - 1));

  uint8_t row_bytes = (uint8_t)((w + 7U) / 8U);
  DC_DATA();
  CS_LOW();
  for (int16_t sy = y0; sy < y1; sy++) {
    uint8_t py = (uint8_t)(sy - y);
    const uint8_t *row = bmp + (py * row_bytes);
    bool in_hl = (sy >= hl_y0 && sy < hl_y1);
    uint16_t cfg = in_hl ? fg_hl : fg;
    uint16_t cbg = in_hl ? bg_hl : bg;
    uint8_t fg_hi = (uint8_t)(cfg >> 8U), fg_lo = (uint8_t)(cfg & 0xFFU);
    uint8_t bg_hi = (uint8_t)(cbg >> 8U), bg_lo = (uint8_t)(cbg & 0xFFU);
    for (uint8_t px = 0U; px < dw; px++) {
      if (row[px >> 3U] & (0x80U >> (px & 7U))) {
        spi_tx_byte(fg_hi);
        spi_tx_byte(fg_lo);
      } else {
        spi_tx_byte(bg_hi);
        spi_tx_byte(bg_lo);
      }
    }
  }
  CS_HIGH();
}

void st7789_draw_rle_2bpp_fx(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                             const uint8_t *rle, uint32_t rle_len,
                             const uint16_t pal[4],
                             uint16_t clip_x1,
                             uint16_t hi_x0, uint16_t hi_x1,
                             const uint16_t hi_pal[4]) {
  if (!rle || !pal || w == 0U || h == 0U) return;
  set_window(x, y, (uint16_t)(x + w - 1U), (uint16_t)(y + h - 1U));

  uint32_t total = (uint32_t)w * (uint32_t)h;
  uint32_t px_idx = 0U;
  uint16_t cx = 0U;
  uint16_t bg = pal[0];
  bool use_hi = (hi_pal != NULL && hi_x1 > hi_x0);

  DC_DATA();
  CS_LOW();
  for (uint32_t i = 0U; i < rle_len && px_idx < total; i++) {
    uint8_t code = rle[i];
    uint8_t lvl = (uint8_t)(code >> 6U);
    uint8_t cnt = (uint8_t)((code & 0x3FU) + 1U);
    uint16_t c_norm = pal[lvl];
    uint16_t c_hi = use_hi ? hi_pal[lvl] : c_norm;
    while (cnt-- > 0U && px_idx < total) {
      uint16_t c = bg;
      if (cx < clip_x1) {
        c = (use_hi && cx >= hi_x0 && cx < hi_x1) ? c_hi : c_norm;
      }
      spi_tx_u16(c);
      px_idx++;
      cx++;
      if (cx >= w) cx = 0U;
    }
  }
  CS_HIGH();
}

void st7789_draw_tagged_rle_2bpp(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                 const uint8_t *rle, uint32_t rle_len,
                                 const uint16_t pal_a[4],
                                 const uint16_t pal_b[4]) {
  if (!rle || !pal_a || !pal_b || w == 0U || h == 0U) return;
  set_window(x, y, (uint16_t)(x + w - 1U), (uint16_t)(y + h - 1U));

  uint32_t total = (uint32_t)w * (uint32_t)h;
  uint32_t px_idx = 0U;

  DC_DATA();
  CS_LOW();
  for (uint32_t i = 0U; i < rle_len && px_idx < total; i++) {
    uint8_t code = rle[i];
    uint8_t tag = (uint8_t)(code >> 7U);
    uint8_t lvl = (uint8_t)((code >> 5U) & 0x03U);
    uint8_t cnt = (uint8_t)((code & 0x1FU) + 1U);
    uint16_t c = tag ? pal_b[lvl] : pal_a[lvl];
    uint8_t hi = (uint8_t)(c >> 8U);
    uint8_t lo = (uint8_t)(c & 0xFFU);
    while (cnt-- > 0U && px_idx < total) {
      spi_tx_byte(hi);
      spi_tx_byte(lo);
      px_idx++;
    }
  }
  CS_HIGH();
}
