#include "ui_boot_logos.h"
#include "st7789.h"
#include "stm32f1xx_hal.h"
#include <stdbool.h>
#include <stddef.h>

#define BOOT_FF_BLUE      0x045CU /* #008AE0 brand blue */
#define BOOT_FF_CYAN      0x4F5FU /* #4CE8FF bright shimmer highlight */
#define BOOT_FF_WORD      0xEFDFU /* #EBFAFF crisp ice-white */
#define BOOT_TF_BRK       0x05FFU /* #00BFFF electric cyan brackets */
#define BOOT_TF_TXT       0xFFFFU /* #FFFFFF crisp white */

static uint16_t scale_rgb565(uint16_t c, uint8_t alpha_0_255) {
  uint32_t r = (((uint32_t)(c >> 11U) & 0x1FU) * alpha_0_255 + 127U) / 255U;
  uint32_t g = (((uint32_t)(c >> 5U) & 0x3FU) * alpha_0_255 + 127U) / 255U;
  uint32_t b = (((uint32_t)(c & 0x1FU)) * alpha_0_255 + 127U) / 255U;
  return (uint16_t)((r << 11U) | (g << 5U) | b);
}

static void make_pal(uint16_t fg, uint8_t alpha_0_255, uint16_t pal[4]) {
  pal[0] = COLOR_BLACK;
  pal[1] = scale_rgb565(fg, (uint8_t)(((uint32_t)alpha_0_255 * 1U) / 3U));
  pal[2] = scale_rgb565(fg, (uint8_t)(((uint32_t)alpha_0_255 * 2U) / 3U));
  pal[3] = scale_rgb565(fg, alpha_0_255);
}

static bool wait_skip(uint32_t ms, uint8_t (*read_keys)(void)) {
  uint32_t start = HAL_GetTick();
  while ((HAL_GetTick() - start) < ms) {
    if (read_keys && read_keys() != 0U) return true;
    HAL_Delay(5U);
  }
  return (read_keys && read_keys() != 0U);
}

static uint32_t boot_hold_ms(uint32_t base_ms, uint8_t hold_mode) {
  if (hold_mode == BOOT_HOLD_SHORT) return (base_ms + 1U) / 2U;
  if (hold_mode == BOOT_HOLD_LONG)  return (base_ms * 3U) / 2U;
  return base_ms;
}

void ui_boot_play(uint8_t target_bl_pct, uint8_t (*read_keys)(void)) {
  ui_boot_play_cfg(target_bl_pct, NULL, read_keys);
}

void ui_boot_play_cfg(uint8_t target_bl_pct, const DeviceConfig_t *cfg,
                      uint8_t (*read_keys)(void)) {
  if (target_bl_pct < 15U) target_bl_pct = 100U;

  uint8_t flags = cfg ? (cfg->boot_anim_flags & BOOT_ANIM_FLAGS_MASK) : 0U;
  uint8_t hold_mode = cfg ? cfg->boot_anim_hold : BOOT_HOLD_NORMAL;
  bool show_shimmer = ((flags & BOOT_ANIM_DIS_SHIMMER) == 0U);
  bool show_tf      = ((flags & BOOT_ANIM_DIS_TF_LOGO) == 0U);

  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);
  st7789_set_backlight(0U);

  const uint16_t ff_x = (uint16_t)((LCD_WIDTH - BOOT_FF_MARK_W) / 2U);
  const uint16_t ff_mark_y = 37U;
  const uint16_t ff_line_y = 113U;
  const uint16_t ff_word_y = 119U;

  uint16_t pal_ff[4], pal_hi[4], pal_word[4];
  make_pal(BOOT_FF_BLUE, 255U, pal_ff);
  make_pal(BOOT_FF_CYAN, 255U, pal_hi);

  /* ---- Act 1: FUTURE FLOW ---- */
  /* 1a. Left-to-right wipe reveal with glowing cyan edge + PWM backlight ramp */
  const uint16_t reveal_steps = 12U;
  for (uint16_t s = 1U; s <= reveal_steps; s++) {
    uint16_t clip_x = (uint16_t)(((uint32_t)BOOT_FF_MARK_W * s) / reveal_steps);
    uint16_t hi_x0 = (clip_x > 18U) ? (uint16_t)(clip_x - 18U) : 0U;
    uint8_t bl = (uint8_t)(((uint32_t)target_bl_pct * s) / reveal_steps);
    st7789_draw_rle_2bpp_fx(ff_x, ff_mark_y, BOOT_FF_MARK_W, BOOT_FF_MARK_H,
                            g_boot_ff_mark_rle, g_boot_ff_mark_rle_len,
                            pal_ff, clip_x, hi_x0, clip_x, pal_hi);
    /* Expand center accent bar in lockstep */
    uint16_t half_w = (uint16_t)(((uint32_t)(BOOT_FF_MARK_W / 2U) * s) / reveal_steps);
    st7789_fill_rect((uint16_t)(LCD_WIDTH / 2U - half_w), ff_line_y,
                     (uint16_t)(half_w * 2U), 2U, BOOT_FF_CYAN);
    st7789_set_backlight(bl);
    if (read_keys && read_keys() != 0U) goto done;
  }
  st7789_set_backlight(target_bl_pct);

  /* 1b. Settle mark to pure brand blue & fade wordmark in */
  static const uint8_t fade_in[4] = {64U, 128U, 192U, 255U};
  st7789_draw_rle_2bpp_fx(ff_x, ff_mark_y, BOOT_FF_MARK_W, BOOT_FF_MARK_H,
                          g_boot_ff_mark_rle, g_boot_ff_mark_rle_len,
                          pal_ff, BOOT_FF_MARK_W, 0U, 0U, NULL);
  for (uint8_t i = 0U; i < 4U; i++) {
    make_pal(BOOT_FF_WORD, fade_in[i], pal_word);
    st7789_draw_rle_2bpp_fx(ff_x, ff_word_y, BOOT_FF_WORD_W, BOOT_FF_WORD_H,
                            g_boot_ff_word_rle, g_boot_ff_word_rle_len,
                            pal_word, BOOT_FF_WORD_W, 0U, 0U, NULL);
    if (wait_skip(25U, read_keys)) goto done;
  }

  /* 1c. Shimmer highlight sweep across the hexagon & waves */
  if (show_shimmer) {
    for (int16_t sx = -24; sx < (int16_t)BOOT_FF_MARK_W; sx += 24) {
      uint16_t hx0 = (sx > 0) ? (uint16_t)sx : 0U;
      uint16_t hx1 = (uint16_t)(sx + 28);
      if (hx1 > BOOT_FF_MARK_W) hx1 = BOOT_FF_MARK_W;
      st7789_draw_rle_2bpp_fx(ff_x, ff_mark_y, BOOT_FF_MARK_W, BOOT_FF_MARK_H,
                              g_boot_ff_mark_rle, g_boot_ff_mark_rle_len,
                              pal_ff, BOOT_FF_MARK_W, hx0, hx1, pal_hi);
      if (read_keys && read_keys() != 0U) goto done;
    }
    st7789_draw_rle_2bpp_fx(ff_x, ff_mark_y, BOOT_FF_MARK_W, BOOT_FF_MARK_H,
                            g_boot_ff_mark_rle, g_boot_ff_mark_rle_len,
                            pal_ff, BOOT_FF_MARK_W, 0U, 0U, NULL);
  }

  if (wait_skip(boot_hold_ms(360U, hold_mode), read_keys)) goto done;

  /* 1d. Fade out FUTURE FLOW */
  static const uint8_t fade_out[4] = {180U, 110U, 50U, 0U};
  for (uint8_t i = 0U; i < 4U; i++) {
    uint8_t a = fade_out[i];
    make_pal(BOOT_FF_BLUE, a, pal_ff);
    make_pal(BOOT_FF_WORD, a, pal_word);
    st7789_draw_rle_2bpp_fx(ff_x, ff_mark_y, BOOT_FF_MARK_W, BOOT_FF_MARK_H,
                            g_boot_ff_mark_rle, g_boot_ff_mark_rle_len,
                            pal_ff, BOOT_FF_MARK_W, 0U, 0U, NULL);
    st7789_draw_rle_2bpp_fx(ff_x, ff_word_y, BOOT_FF_WORD_W, BOOT_FF_WORD_H,
                            g_boot_ff_word_rle, g_boot_ff_word_rle_len,
                            pal_word, BOOT_FF_WORD_W, 0U, 0U, NULL);
    st7789_fill_rect(ff_x, ff_line_y, BOOT_FF_MARK_W, 2U, scale_rgb565(BOOT_FF_CYAN, a));
    if (read_keys && read_keys() != 0U) goto done;
  }

  /* ---- Act 2: TEROR FOX (4.0-Tec) ---- */
  if (show_tf) {
    const uint16_t tf_x = (uint16_t)((LCD_WIDTH - BOOT_TF_LOGO_W) / 2U);
    const uint16_t tf_y = (uint16_t)((LCD_HEIGHT - BOOT_TF_LOGO_H) / 2U);
    uint16_t pal_txt[4], pal_brk[4];
    make_pal(BOOT_TF_TXT, 0U, pal_txt);

    /* 2a. Snap cyan corner brackets in first */
    for (uint8_t i = 0U; i < 4U; i++) {
      make_pal(BOOT_TF_BRK, fade_in[i], pal_brk);
      st7789_draw_tagged_rle_2bpp(tf_x, tf_y, BOOT_TF_LOGO_W, BOOT_TF_LOGO_H,
                                  g_boot_tf_logo_rle, g_boot_tf_logo_rle_len,
                                  pal_txt, pal_brk);
      if (wait_skip(15U, read_keys)) goto done;
    }

    /* 2b. Fade TEROR FOX letters in crisp white */
    for (uint8_t i = 0U; i < 4U; i++) {
      make_pal(BOOT_TF_TXT, fade_in[i], pal_txt);
      st7789_draw_tagged_rle_2bpp(tf_x, tf_y, BOOT_TF_LOGO_W, BOOT_TF_LOGO_H,
                                  g_boot_tf_logo_rle, g_boot_tf_logo_rle_len,
                                  pal_txt, pal_brk);
      if (wait_skip(20U, read_keys)) goto done;
    }

    if (wait_skip(boot_hold_ms(580U, hold_mode), read_keys)) goto done;

    /* 2c. Gentle fade out to black */
    for (uint8_t i = 0U; i < 4U; i++) {
      uint8_t a = fade_out[i];
      make_pal(BOOT_TF_TXT, a, pal_txt);
      make_pal(BOOT_TF_BRK, a, pal_brk);
      st7789_draw_tagged_rle_2bpp(tf_x, tf_y, BOOT_TF_LOGO_W, BOOT_TF_LOGO_H,
                                  g_boot_tf_logo_rle, g_boot_tf_logo_rle_len,
                                  pal_txt, pal_brk);
      if (read_keys && read_keys() != 0U) goto done;
    }
  }

done:
  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);
  st7789_set_backlight(target_bl_pct);
}
