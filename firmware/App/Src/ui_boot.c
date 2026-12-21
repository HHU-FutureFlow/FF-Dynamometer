#include "ui_boot_logos.h"
#include "st7789.h"
#include "stm32f1xx_hal.h"
#include "ui_anim.h"
#include <stdbool.h>
#include <stddef.h>

#define BOOT_FF_BLUE      0x045CU /* #008AE0 brand blue */
#define BOOT_FF_CYAN      0x4F5FU /* #4CE8FF bright shimmer highlight */
#define BOOT_FF_WORD      0xEFDFU /* #EBFAFF crisp ice-white */
#define BOOT_TF_BRK       0x05FFU /* #00BFFF electric cyan brackets */
#define BOOT_TF_TXT       0xFFFFU /* #FFFFFF crisp white */

#define BOOT_STAR_COUNT   12U
#define BOOT_STAR_ARM     2U

typedef struct {
  int16_t x;
  int16_t y_trg;
  int32_t y_q8;
  int16_t prev_y;
  uint8_t phase;
} BootStar_t;

/* Deterministic, well-balanced starfield framed outside the central logo box */
static const int16_t k_star_xy[BOOT_STAR_COUNT][2] = {
    { 18,  24}, { 46,  62}, { 24, 112}, { 58, 146},
    { 76,  20}, {148,  14}, {228,  18}, {284,  28},
    {268,  66}, {296, 108}, {258, 148}, {170, 156},
};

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

/* Draw Astra 4-arm crosshair star (item geometry from astra_logo.cpp) */
static void draw_star_cross(int16_t x, int16_t y, uint16_t color, uint8_t arm) {
  if (y < -4 || y >= (int16_t)LCD_HEIGHT + 4) return;
  /* Left & right arms */
  if (y >= 0 && y < (int16_t)LCD_HEIGHT) {
    int16_t lx = (int16_t)(x - arm - 1);
    if (lx >= 0 && lx + arm <= (int16_t)LCD_WIDTH) {
      st7789_fill_rect((uint16_t)lx, (uint16_t)y, arm, 1U, color);
    }
    int16_t rx = (int16_t)(x + 2);
    if (rx >= 0 && rx + arm <= (int16_t)LCD_WIDTH) {
      st7789_fill_rect((uint16_t)rx, (uint16_t)y, arm, 1U, color);
    }
  }
  /* Top & bottom arms */
  if (x >= 0 && x < (int16_t)LCD_WIDTH) {
    int16_t ty = (int16_t)(y - arm - 1);
    if (ty >= 0 && ty + arm <= (int16_t)LCD_HEIGHT) {
      st7789_fill_rect((uint16_t)x, (uint16_t)ty, 1U, arm, color);
    }
    int16_t by = (int16_t)(y + 2);
    if (by >= 0 && by + arm <= (int16_t)LCD_HEIGHT) {
      st7789_fill_rect((uint16_t)x, (uint16_t)by, 1U, arm, color);
    }
  }
}

static uint16_t star_twinkle_color(uint8_t tick, uint8_t phase, uint8_t master_alpha) {
  /* Triangle wave brightness pulsing between 40% and 100% */
  uint8_t t = (uint8_t)((tick * 3U + phase * 37U) & 0x3FU);
  uint8_t tri = (t < 32U) ? t : (uint8_t)(63U - t);
  uint8_t bri = (uint8_t)(100U + ((uint32_t)tri * 155U) / 31U);
  uint8_t a = (uint8_t)(((uint32_t)bri * master_alpha) / 255U);
  uint16_t base = ((phase & 1U) != 0U) ? BOOT_FF_CYAN : BOOT_FF_WORD;
  return scale_rgb565(base, a);
}

static void stars_step_and_draw(BootStar_t stars[BOOT_STAR_COUNT],
                                bool enabled, bool exiting, uint8_t tick,
                                uint8_t alpha, uint8_t gain_fast, uint8_t gain_star) {
  if (!enabled) return;
  for (uint8_t i = 0U; i < BOOT_STAR_COUNT; i++) {
    BootStar_t *s = &stars[i];
    int32_t trg = exiting ? ASTRA_Q8(-6) : ASTRA_Q8(s->y_trg);
    (void)astra_ease_step(&s->y_q8, trg, exiting ? gain_fast : gain_star);
    int16_t cur_y = (int16_t)astra_round_q8(s->y_q8);
    if (cur_y != s->prev_y) {
      draw_star_cross(s->x, s->prev_y, COLOR_BLACK, BOOT_STAR_ARM);
      s->prev_y = cur_y;
    }
    if (alpha > 0U && cur_y >= 0 && cur_y < (int16_t)LCD_HEIGHT) {
      draw_star_cross(s->x, cur_y, star_twinkle_color(tick, s->phase, alpha), BOOT_STAR_ARM);
    }
  }
}

static bool wait_skip_stars(uint32_t ms, uint8_t (*read_keys)(void),
                            BootStar_t stars[BOOT_STAR_COUNT], bool show_stars,
                            bool exiting, uint8_t *tick, uint8_t alpha,
                            uint8_t gain_fast, uint8_t gain_star) {
  uint32_t start = HAL_GetTick();
  uint32_t last_f = start;
  while ((HAL_GetTick() - start) < ms) {
    if (read_keys && read_keys() != 0U) return true;
    uint32_t now = HAL_GetTick();
    if ((now - last_f) >= ASTRA_FRAME_MS) {
      last_f = now;
      (*tick)++;
      stars_step_and_draw(stars, show_stars, exiting, *tick, alpha, gain_fast, gain_star);
    }
    HAL_Delay(4U);
  }
  return (read_keys && read_keys() != 0U);
}

static uint32_t boot_hold_ms(uint32_t base_ms, uint8_t hold_mode) {
  if (hold_mode == BOOT_HOLD_SHORT) return base_ms / 2U;
  if (hold_mode == BOOT_HOLD_LONG) return (base_ms * 3U) / 2U;
  return base_ms;
}

void ui_boot_play(uint8_t target_bl_pct, uint8_t (*read_keys)(void)) {
  ui_boot_play_cfg(target_bl_pct, NULL, read_keys);
}

void ui_boot_play_cfg(uint8_t target_bl_pct, const DeviceConfig_t *cfg,
                      uint8_t (*read_keys)(void)) {
  if (target_bl_pct < 15U) target_bl_pct = 100U;

  uint8_t flags = cfg ? cfg->boot_anim_flags : 0U;
  bool show_stars = (flags & BOOT_ANIM_DIS_STARS) == 0U;
  bool show_curtain = (flags & BOOT_ANIM_DIS_CURTAIN) == 0U;
  bool show_shimmer = (flags & BOOT_ANIM_DIS_SHIMMER) == 0U;
  bool show_tf = (flags & BOOT_ANIM_DIS_TF_LOGO) == 0U;
  uint8_t speed = cfg ? cfg->anim_speed : ANIM_SPEED_NORMAL;
  uint8_t hold_mode = cfg ? cfg->boot_anim_hold : BOOT_HOLD_NORMAL;
  uint8_t gain_fast = astra_scale_gain(ASTRA_GAIN_FAST, speed);
  uint8_t gain_star = astra_scale_gain(ASTRA_GAIN_STAR, speed);

  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);
  st7789_set_backlight(0U);

  BootStar_t stars[BOOT_STAR_COUNT];
  for (uint8_t i = 0U; i < BOOT_STAR_COUNT; i++) {
    stars[i].x = k_star_xy[i][0];
    stars[i].y_trg = k_star_xy[i][1];
    stars[i].y_q8 = ASTRA_Q8(-6 - (int32_t)(i % 4U) * 14);
    stars[i].prev_y = -10;
    stars[i].phase = i;
  }

  uint8_t tick = 0U;
  const uint16_t ff_x = (uint16_t)((LCD_WIDTH - BOOT_FF_MARK_W) / 2U);
  const uint16_t ff_mark_y = 37U;
  const uint16_t ff_line_y = 113U;
  const uint16_t ff_word_y = 119U;

  uint16_t pal_ff[4], pal_hi[4], pal_word[4];
  make_pal(BOOT_FF_BLUE, 255U, pal_ff);
  make_pal(BOOT_FF_CYAN, 255U, pal_hi);

  /* ---- Act 0: Astra horizon curtain sweep + stars dropping in ---- */
  int32_t horizon_q8 = ASTRA_Q8(0);
  int16_t prev_hy = -1;
  if (show_curtain || show_stars) {
    for (uint8_t f = 0U; f < 8U; f++) {
      if (show_curtain) {
        (void)astra_ease_step(&horizon_q8, ASTRA_Q8((int32_t)LCD_HEIGHT - 1), gain_fast);
        int16_t hy = (int16_t)astra_round_q8(horizon_q8);
        if (prev_hy >= 0 && prev_hy < (int16_t)LCD_HEIGHT) {
          st7789_fill_rect(0U, (uint16_t)prev_hy, LCD_WIDTH, 1U, COLOR_BLACK);
        }
        if (hy >= 0 && hy < (int16_t)LCD_HEIGHT) {
          st7789_fill_rect(0U, (uint16_t)hy, LCD_WIDTH, 1U, BOOT_FF_CYAN);
        }
        prev_hy = hy;
      }
      tick++;
      stars_step_and_draw(stars, show_stars, false, tick, 200U, gain_fast, gain_star);
      uint8_t bl = (uint8_t)(((uint32_t)target_bl_pct * (f + 1U)) / 12U);
      st7789_set_backlight(bl);
      if (read_keys && read_keys() != 0U) goto done;
      HAL_Delay(12U);
    }
    if (prev_hy >= 0 && prev_hy < (int16_t)LCD_HEIGHT) {
      st7789_fill_rect(0U, (uint16_t)prev_hy, LCD_WIDTH, 1U, COLOR_BLACK);
    }
  }

  /* ---- Act 1: FUTURE FLOW ---- */
  /* 1a. Astra-eased left-to-right wipe reveal with glowing cyan edge + backlight ramp */
  int32_t clip_q8 = 0;
  for (uint16_t s = 1U; s <= 12U; s++) {
    if (s == 12U) {
      clip_q8 = ASTRA_Q8(BOOT_FF_MARK_W);
    } else {
      (void)astra_ease_step(&clip_q8, ASTRA_Q8(BOOT_FF_MARK_W), gain_fast);
    }
    uint16_t clip_x = (uint16_t)astra_round_q8(clip_q8);
    if (clip_x > BOOT_FF_MARK_W) clip_x = BOOT_FF_MARK_W;
    uint16_t hi_x0 = (clip_x > 18U) ? (uint16_t)(clip_x - 18U) : 0U;
    uint8_t bl = (uint8_t)(((uint32_t)target_bl_pct * (8U + s)) / 20U);
    st7789_draw_rle_2bpp_fx(ff_x, ff_mark_y, BOOT_FF_MARK_W, BOOT_FF_MARK_H,
                            g_boot_ff_mark_rle, g_boot_ff_mark_rle_len,
                            pal_ff, clip_x, hi_x0, clip_x, pal_hi);
    /* Expand center accent bar smoothly in lockstep */
    uint16_t half_w = (uint16_t)(clip_x / 2U);
    st7789_fill_rect((uint16_t)(LCD_WIDTH / 2U - half_w), ff_line_y,
                     (uint16_t)(half_w * 2U), 2U, BOOT_FF_CYAN);
    st7789_set_backlight(bl);
    tick++;
    stars_step_and_draw(stars, show_stars, false, tick, 230U, gain_fast, gain_star);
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
    if (wait_skip_stars(25U, read_keys, stars, show_stars, false, &tick, 255U,
                        gain_fast, gain_star)) goto done;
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
      tick++;
      stars_step_and_draw(stars, show_stars, false, tick, 255U, gain_fast, gain_star);
      if (read_keys && read_keys() != 0U) goto done;
    }
    st7789_draw_rle_2bpp_fx(ff_x, ff_mark_y, BOOT_FF_MARK_W, BOOT_FF_MARK_H,
                            g_boot_ff_mark_rle, g_boot_ff_mark_rle_len,
                            pal_ff, BOOT_FF_MARK_W, 0U, 0U, NULL);
  }

  if (wait_skip_stars(boot_hold_ms(340U, hold_mode), read_keys, stars, show_stars,
                      false, &tick, 255U, gain_fast, gain_star)) goto done;

  /* 1d. Fade out FUTURE FLOW while stars twinkle */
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
    uint16_t lw = (uint16_t)(((uint32_t)BOOT_FF_MARK_W * a) / 255U);
    uint16_t lx = (uint16_t)((LCD_WIDTH - lw) / 2U);
    st7789_fill_rect(ff_x, ff_line_y, BOOT_FF_MARK_W, 2U, COLOR_BLACK);
    if (lw > 0U) st7789_fill_rect(lx, ff_line_y, lw, 2U, scale_rgb565(BOOT_FF_CYAN, a));
    tick++;
    stars_step_and_draw(stars, show_stars, !show_tf, tick, show_tf ? 220U : a,
                        gain_fast, gain_star);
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
      if (wait_skip_stars(15U, read_keys, stars, show_stars, false, &tick, 220U,
                          gain_fast, gain_star)) goto done;
    }

    /* 2b. Fade TEROR FOX letters in crisp white */
    for (uint8_t i = 0U; i < 4U; i++) {
      make_pal(BOOT_TF_TXT, fade_in[i], pal_txt);
      st7789_draw_tagged_rle_2bpp(tf_x, tf_y, BOOT_TF_LOGO_W, BOOT_TF_LOGO_H,
                                  g_boot_tf_logo_rle, g_boot_tf_logo_rle_len,
                                  pal_txt, pal_brk);
      if (wait_skip_stars(20U, read_keys, stars, show_stars, false, &tick, 255U,
                          gain_fast, gain_star)) goto done;
    }

    if (wait_skip_stars(boot_hold_ms(520U, hold_mode), read_keys, stars, show_stars,
                        false, &tick, 255U, gain_fast, gain_star)) goto done;

    /* 2c. Gentle fade out + Astra stars lifting offscreen */
    for (uint8_t i = 0U; i < 4U; i++) {
      uint8_t a = fade_out[i];
      make_pal(BOOT_TF_TXT, a, pal_txt);
      make_pal(BOOT_TF_BRK, a, pal_brk);
      st7789_draw_tagged_rle_2bpp(tf_x, tf_y, BOOT_TF_LOGO_W, BOOT_TF_LOGO_H,
                                  g_boot_tf_logo_rle, g_boot_tf_logo_rle_len,
                                  pal_txt, pal_brk);
      tick++;
      stars_step_and_draw(stars, show_stars, true, tick, a, gain_fast, gain_star);
      if (read_keys && read_keys() != 0U) goto done;
    }
  }

  /* Rising horizon line exit curtain */
  if (show_curtain) {
    horizon_q8 = ASTRA_Q8((int32_t)LCD_HEIGHT - 1);
    prev_hy = -1;
    for (uint8_t f = 0U; f < 5U; f++) {
      (void)astra_ease_step(&horizon_q8, ASTRA_Q8(0), gain_fast);
      int16_t hy = (int16_t)astra_round_q8(horizon_q8);
      if (prev_hy >= 0 && prev_hy < (int16_t)LCD_HEIGHT) {
        st7789_fill_rect(0U, (uint16_t)prev_hy, LCD_WIDTH, 1U, COLOR_BLACK);
      }
      if (hy > 0 && hy < (int16_t)LCD_HEIGHT) {
        st7789_fill_rect(0U, (uint16_t)hy, LCD_WIDTH, 1U, BOOT_TF_BRK);
      }
      prev_hy = hy;
      if (read_keys && read_keys() != 0U) goto done;
      HAL_Delay(10U);
    }
  }

done:
  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);
  st7789_set_backlight(target_bl_pct);
}
