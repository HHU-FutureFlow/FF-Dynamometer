#include "ui_frme.h"
#include "st7789.h"
#include <stdio.h>
#include <string.h>

#ifndef UI_HOST_TEST
#include "ui_fonts.h"
#endif

static void fmt_fixed_3(uint32_t mv_or_ma, char out[8]) {
  uint32_t whole = mv_or_ma / 1000U;
  uint32_t frac = mv_or_ma % 1000U;
  if (whole > 999U) whole = 999U;

  uint8_t idx = 0U;
  if (whole >= 100U) {
    out[idx++] = (char)('0' + (whole / 100U) % 10U);
    out[idx++] = (char)('0' + (whole / 10U) % 10U);
    out[idx++] = (char)('0' + whole % 10U);
    out[idx++] = '.';
    out[idx++] = (char)('0' + (frac / 100U) % 10U);
    out[idx++] = (char)('0' + (frac / 10U) % 10U);
  } else if (whole >= 10U) {
    out[idx++] = (char)('0' + (whole / 10U) % 10U);
    out[idx++] = (char)('0' + whole % 10U);
    out[idx++] = '.';
    out[idx++] = (char)('0' + (frac / 100U) % 10U);
    out[idx++] = (char)('0' + (frac / 10U) % 10U);
    out[idx++] = (char)('0' + frac % 10U);
  } else {
    out[idx++] = (char)('0' + whole);
    out[idx++] = '.';
    out[idx++] = (char)('0' + (frac / 100U) % 10U);
    out[idx++] = (char)('0' + (frac / 10U) % 10U);
    out[idx++] = (char)('0' + frac % 10U);
  }
  out[idx] = '\0';
}

static void fmt_power_mw(uint32_t abs_mw, char out[8]) {
  uint32_t whole = abs_mw / 1000U;
  uint32_t frac = abs_mw % 1000U;
  uint8_t idx = 0U;

  if (whole >= 1000U) {
    if (whole > 9999U) whole = 9999U;
    out[idx++] = (char)('0' + (whole / 1000U) % 10U);
    out[idx++] = (char)('0' + (whole / 100U) % 10U);
    out[idx++] = (char)('0' + (whole / 10U) % 10U);
    out[idx++] = (char)('0' + whole % 10U);
    out[idx++] = '.';
    out[idx++] = (char)('0' + (frac / 100U) % 10U);
  } else if (whole >= 100U) {
    out[idx++] = (char)('0' + (whole / 100U) % 10U);
    out[idx++] = (char)('0' + (whole / 10U) % 10U);
    out[idx++] = (char)('0' + whole % 10U);
    out[idx++] = '.';
    out[idx++] = (char)('0' + (frac / 100U) % 10U);
    out[idx++] = (char)('0' + (frac / 10U) % 10U);
  } else if (whole >= 10U) {
    out[idx++] = (char)('0' + (whole / 10U) % 10U);
    out[idx++] = (char)('0' + whole % 10U);
    out[idx++] = '.';
    out[idx++] = (char)('0' + (frac / 100U) % 10U);
    out[idx++] = (char)('0' + (frac / 10U) % 10U);
  } else {
    out[idx++] = (char)('0' + whole);
    out[idx++] = '.';
    out[idx++] = (char)('0' + (frac / 100U) % 10U);
    out[idx++] = (char)('0' + (frac / 10U) % 10U);
    out[idx++] = (char)('0' + frac % 10U);
  }
  out[idx] = '\0';
}

static uint8_t append_u_dec2(char *dst, uint32_t milli) {
  uint32_t w = milli / 1000U;
  uint32_t f = (milli % 1000U) / 10U;
  uint8_t n = 0U;
  if (w >= 10U) {
    if (w > 99U) w = 99U;
    dst[n++] = (char)('0' + (w / 10U));
    dst[n++] = (char)('0' + (w % 10U));
    dst[n++] = '.';
    dst[n++] = (char)('0' + (f / 10U));
  } else {
    dst[n++] = (char)('0' + w);
    dst[n++] = '.';
    dst[n++] = (char)('0' + (f / 10U));
    dst[n++] = (char)('0' + (f % 10U));
  }
  return n;
}

static void fmt_energy(uint32_t mah, uint32_t mwh, char out[16]) {
  uint8_t n = append_u_dec2(out, mah);
  out[n++] = 'A';
  out[n++] = 'h';
  out[n++] = ' ';
  n = (uint8_t)(n + append_u_dec2(out + n, mwh));
  out[n++] = 'W';
  out[n++] = 'h';
  out[n] = '\0';
}

static void fmt_temp(int16_t temp_01c, char out[8]) {
  int32_t deg = temp_01c / 10;
  uint8_t n = 0U;
  if (deg < 0) {
    out[n++] = '-';
    deg = -deg;
  }
  if (deg > 99) deg = 99;
  if (deg >= 10) {
    out[n++] = (char)('0' + (deg / 10));
  }
  out[n++] = (char)('0' + (deg % 10));
  out[n] = '\0';
}

void ui_fmt_resistance(uint32_t r_mohm, bool is_null, char out[12]) {
  if (is_null || r_mohm == 0U) {
    memcpy(out, "OPEN", 5U);
    return;
  }
  if (r_mohm >= 1000000U) {
    uint32_t kohm = r_mohm / 1000U;
    uint32_t whole = kohm / 1000U;
    uint32_t frac = (kohm % 1000U) / 100U;
    (void)snprintf(out, 12U, "%lu.%luk", (unsigned long)whole, (unsigned long)frac);
  } else if (r_mohm >= 1000U) {
    uint32_t whole = r_mohm / 1000U;
    uint32_t frac = (r_mohm % 1000U) / 10U;
    if (whole >= 100U) {
      (void)snprintf(out, 12U, "%lu.%luR", (unsigned long)whole, (unsigned long)(frac / 10U));
    } else {
      (void)snprintf(out, 12U, "%lu.%02luR", (unsigned long)whole, (unsigned long)frac);
    }
  } else {
    (void)snprintf(out, 12U, "%lumR", (unsigned long)r_mohm);
  }
}

void ui_fmt_uptime(uint32_t seconds, char out[12]) {
  uint32_t h = (seconds / 3600U) % 100U;
  uint32_t m = (seconds / 60U) % 60U;
  uint32_t s = seconds % 60U;
  (void)snprintf(out, 12U, "%02lu:%02lu:%02lu",
                 (unsigned long)h, (unsigned long)m, (unsigned long)s);
}

void ui_format_model(const MeterSnapshot_t *snap, int16_t otp_01c,
                     bool usb_connected, bool log_active, UiRenderModel_t *out) {
  memset(out, 0, sizeof(*out));
  if (!snap) return;

  fmt_fixed_3(snap->voltage_mv, out->u_str);

  uint32_t abs_i = (snap->current_ma < 0)
                       ? (uint32_t)(-(int64_t)snap->current_ma)
                       : (uint32_t)snap->current_ma;
  uint32_t abs_p = (snap->power_mw < 0)
                       ? (uint32_t)(-(int64_t)snap->power_mw)
                       : (uint32_t)snap->power_mw;

  if (snap->is_null) {
    memcpy(out->i_str, "NULL", 5U);
    memcpy(out->p_str, "NULL", 5U);
  } else {
    fmt_fixed_3(abs_i, out->i_str);
    fmt_power_mw(abs_p, out->p_str);
  }

  /* VP > XXX% */
  uint8_t vp = (snap->vp_pct > 100U) ? 100U : snap->vp_pct;
  memcpy(out->vp_str, "VP > ", 5U);
  out->vp_str[5] = (char)('0' + (vp / 100U) % 10U);
  out->vp_str[6] = (char)('0' + (vp / 10U) % 10U);
  out->vp_str[7] = (char)('0' + vp % 10U);
  out->vp_str[8] = '%';
  out->vp_str[9] = '\0';

  fmt_energy(snap->mah, snap->mwh, out->energy_str);
  fmt_temp(snap->temp_01c, out->temp_str);

  if (snap->temp_01c >= otp_01c) {
    out->temp_color = COLOR_RED;
  } else if (snap->temp_01c >= 500) {
    out->temp_color = COLOR_ORANGE;
  } else {
    out->temp_color = COLOR_WHITE;
  }

  /* State badge */
  if (snap->ui_state == METER_STATE_ERR) {
    memcpy(out->state_str, "ERR", 4U);
    out->state_color = COLOR_RED;
  } else if (snap->ui_state == METER_STATE_CAU) {
    memcpy(out->state_str, "CAU", 4U);
    out->state_color = COLOR_YELLOW;
  } else {
    memcpy(out->state_str, "RUN", 4U);
    out->state_color = COLOR_GREEN;
  }

  /* Tile 1: Direction arrow */
  if (snap->dir == METER_DIR_FWD) {
    out->tile1 = ">>>";
    out->tile1_color = COLOR_GREEN;
  } else if (snap->dir == METER_DIR_REV) {
    out->tile1 = "<<<";
    out->tile1_color = COLOR_ORANGE;
  } else {
    out->tile1 = "";
    out->tile1_color = COLOR_TILE_FILL;
  }

  /* Tile 2: Caution ! or USB */
  if (snap->ui_state == METER_STATE_ERR) {
    out->tile2 = "!";
    out->tile2_color = COLOR_RED;
  } else if (snap->ui_state == METER_STATE_CAU) {
    out->tile2 = "!";
    out->tile2_color = COLOR_YELLOW;
  } else if (usb_connected) {
    out->tile2 = "USB";
    out->tile2_color = COLOR_CYAN;
  } else {
    out->tile2 = "";
    out->tile2_color = COLOR_TILE_FILL;
  }

  /* Tile 3: Protection badge or REC */
  if (snap->badge_code == METER_BADGE_OC) {
    out->tile3 = "OC";
    out->tile3_color = COLOR_YELLOW;
  } else if (snap->badge_code == METER_BADGE_OV) {
    out->tile3 = "OV";
    out->tile3_color = COLOR_YELLOW;
  } else if (snap->badge_code == METER_BADGE_OT) {
    out->tile3 = "OT";
    out->tile3_color = COLOR_ORANGE;
  } else if (log_active) {
    out->tile3 = "REC";
    out->tile3_color = COLOR_GREEN;
  } else {
    out->tile3 = "";
    out->tile3_color = COLOR_TILE_FILL;
  }
}

#ifndef UI_HOST_TEST

/* Compact waveform ring buffers: 120 samples * 8 bytes * 2 = 1920 B RAM */
typedef struct {
  uint16_t v_mv;
  uint16_t i_10ma;
  uint16_t p_100mw;
  int16_t  t_01c;
} WaveSample_t;

typedef struct {
  WaveSample_t buf[UI_WAVE_LEN];
  uint8_t head;
  uint8_t count;
} WaveRing_t;

static WaveRing_t g_wave_fast; /* 10 Hz -> 12 s */
static WaveRing_t g_wave_slow; /* 1 Hz  -> 120 s */
static uint8_t    g_slow_div = 0U;

static UiPage_t        g_active_page = (UiPage_t)0xFFU;
static UiRenderModel_t g_prev;
static bool            g_has_prev = false;
static uint8_t         g_prev_vp = 0xFFU;
static char            g_prev_mid[20];
static char            g_prev_badge[8];
static uint16_t        g_prev_badge_col = 0U;
static uint16_t        g_prev_u_col = 0U, g_prev_i_col = 0U, g_prev_p_col = 0U;
static uint8_t         g_wave_dirty = 1U;
static uint8_t         g_prev_wave_ch = 0xFFU;
static bool            g_prev_wave_slow = false;
static uint8_t         g_prev_set_item = 0xFFU;
static bool            g_prev_dirty = false;
static uint8_t         g_prev_bl = 0xFFU, g_prev_rot = 0xFFU, g_prev_inv = 0xFFU;
static bool            g_prev_log_paused = false;
static bool            g_prev_set_toast = false;
static bool            g_prev_set_usb = false;
static bool            g_prev_set_flash = false;

static void wave_ring_push(WaveRing_t *r, const WaveSample_t *s) {
  r->buf[r->head] = *s;
  r->head = (uint8_t)((r->head + 1U) % UI_WAVE_LEN);
  if (r->count < UI_WAVE_LEN) r->count++;
}

void ui_frme_wave_clear(void) {
  memset(&g_wave_fast, 0, sizeof(g_wave_fast));
  memset(&g_wave_slow, 0, sizeof(g_wave_slow));
  g_slow_div = 0U;
  g_wave_dirty = 1U;
}

void ui_frme_wave_push(const MeterSnapshot_t *snap) {
  if (!snap) return;
  uint32_t abs_i = (snap->current_ma < 0)
                       ? (uint32_t)(-(int64_t)snap->current_ma)
                       : (uint32_t)snap->current_ma;
  uint32_t abs_p = (snap->power_mw < 0)
                       ? (uint32_t)(-(int64_t)snap->power_mw)
                       : (uint32_t)snap->power_mw;
  WaveSample_t s = {
      .v_mv = snap->voltage_mv,
      .i_10ma = (uint16_t)((abs_i / 10U > 65535U) ? 65535U : (abs_i / 10U)),
      .p_100mw = (uint16_t)((abs_p / 100U > 65535U) ? 65535U : (abs_p / 100U)),
      .t_01c = snap->temp_01c,
  };
  wave_ring_push(&g_wave_fast, &s);
  g_slow_div++;
  if (g_slow_div >= 10U) {
    g_slow_div = 0U;
    wave_ring_push(&g_wave_slow, &s);
  }
  g_wave_dirty = 1U;
}

static void draw_big_str(uint16_t x, uint16_t y, uint16_t w_area, const char *str, uint16_t fg) {
  size_t len = strlen(str);
  uint16_t step = (uint16_t)(FONT_BIG_W + 2U);
  uint16_t cur_x = x;
  for (size_t i = 0U; i < len && (cur_x + FONT_BIG_W) <= (x + w_area); i++) {
    const uint8_t *g = ui_font_big_glyph(str[i]);
    if (g) {
      st7789_draw_glyph_1bpp(cur_x, y, FONT_BIG_W, FONT_BIG_H, g, fg, COLOR_BLACK);
    }
    cur_x = (uint16_t)(cur_x + step);
  }
  if (cur_x < x + w_area) {
    st7789_fill_rect(cur_x, y, (uint16_t)(x + w_area - cur_x), FONT_BIG_H, COLOR_BLACK);
  }
}

static void draw_cap_centered(uint16_t rx, uint16_t ry, uint16_t rw, uint16_t rh,
                              const char *str, uint16_t fg, uint16_t bg) {
  size_t len = strlen(str);
  uint16_t total_w = (uint16_t)(len * FONT_CAP_W);
  uint16_t sx = (rw > total_w) ? (uint16_t)(rx + (rw - total_w) / 2U) : rx;
  uint16_t sy = (rh > FONT_CAP_H) ? (uint16_t)(ry + (rh - FONT_CAP_H) / 2U) : ry;
  for (size_t i = 0U; i < len; i++) {
    const uint8_t *g = ui_font_cap_glyph(str[i]);
    if (g) {
      st7789_draw_glyph_1bpp((uint16_t)(sx + i * FONT_CAP_W), sy,
                             FONT_CAP_W, FONT_CAP_H, g, fg, bg);
    }
  }
}

static void draw_med_str(uint16_t x, uint16_t y, const char *str, uint16_t fg, uint16_t bg) {
  for (size_t i = 0U; str[i] != '\0'; i++) {
    st7789_draw_glyph_1bpp((uint16_t)(x + i * FONT_MED_W), y,
                           FONT_MED_W, FONT_MED_H,
                           ui_font_med_glyph(str[i]), fg, bg);
  }
}

static void draw_med_field(uint16_t x, uint16_t y, uint16_t w, const char *str,
                           uint16_t fg, uint16_t bg) {
  size_t len = strlen(str);
  uint16_t max_chars = (uint16_t)(w / FONT_MED_W);
  if (len > max_chars) len = max_chars;
  for (size_t i = 0U; i < len; i++) {
    st7789_draw_glyph_1bpp((uint16_t)(x + i * FONT_MED_W), y,
                           FONT_MED_W, FONT_MED_H,
                           ui_font_med_glyph(str[i]), fg, bg);
  }
  uint16_t drawn = (uint16_t)(len * FONT_MED_W);
  if (drawn < w) {
    st7789_fill_rect((uint16_t)(x + drawn), y, (uint16_t)(w - drawn), FONT_MED_H, bg);
  }
}

static void draw_med_centered(uint16_t rx, uint16_t ry, uint16_t rw, uint16_t rh,
                              const char *str, uint16_t fg, uint16_t bg) {
  size_t len = strlen(str);
  uint16_t tw = (uint16_t)(len * FONT_MED_W);
  uint16_t sx = (rw > tw) ? (uint16_t)(rx + (rw - tw) / 2U) : rx;
  uint16_t sy = (rh > FONT_MED_H) ? (uint16_t)(ry + (rh - FONT_MED_H) / 2U) : ry;
  draw_med_str(sx, sy, str, fg, bg);
}

static void draw_page_pips(uint16_t x, uint16_t y, UiPage_t active) {
  uint16_t cx = x;
  for (uint8_t i = 0U; i < UI_PAGE_COUNT; i++) {
    uint16_t pw = (i == (uint8_t)active) ? 12U : 5U;
    uint16_t col = (i == (uint8_t)active) ? COLOR_CYAN : COLOR_MUTED_GRAY;
    st7789_fill_rect(cx, y, pw, 4U, col);
    cx = (uint16_t)(cx + pw + 4U);
  }
}

static void draw_tile_text(uint16_t ry, const char *str, uint16_t fg) {
  st7789_fill_rect(260U, (uint16_t)(ry + 5U), 48U, 24U, COLOR_TILE_FILL);
  if (str && str[0] != '\0') {
    draw_cap_centered(256U, ry, 56U, 34U, str, fg, COLOR_TILE_FILL);
  }
}

static void draw_header_state_pill(const char *txt, uint16_t col) {
  st7789_draw_round_rect(256U, 4U, 56U, 20U, 5U, col, COLOR_NAVY_FILL);
  draw_med_centered(256U, 4U, 56U, 20U, txt, col, COLOR_NAVY_FILL);
}

static void get_effective_badge(const UiRenderModel_t *cur, const UiState_t *st,
                                const char **out_txt, uint16_t *out_col) {
  if (st && st->toast_ticks > 0U && st->toast_text) {
    *out_txt = st->toast_text;
    *out_col = st->toast_color;
  } else if (st && st->hold_active) {
    *out_txt = "HLD";
    *out_col = COLOR_AMBER;
  } else {
    *out_txt = cur->state_str;
    *out_col = cur->state_color;
  }
}

void ui_frme_invalidate(void) {
  g_active_page = (UiPage_t)0xFFU;
  g_has_prev = false;
  g_prev_vp = 0xFFU;
  g_prev_mid[0] = '\0';
  g_prev_badge[0] = '\0';
  g_wave_dirty = 1U;
  g_prev_wave_ch = 0xFFU;
  g_prev_set_item = 0xFFU;
}

void ui_frme_init(void) {
  ui_frme_invalidate();
  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);
}

/* ==================== PAGE 0: MAIN ==================== */

static void draw_main_chrome(void) {
  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);

  st7789_draw_round_rect(8U, 5U, 80U, 34U, 8U, COLOR_ORANGE, COLOR_NAVY_FILL);
  draw_cap_centered(8U, 5U, 80U, 34U, "U/V", COLOR_WHITE, COLOR_NAVY_FILL);

  st7789_draw_round_rect(8U, 44U, 80U, 34U, 8U, COLOR_GREEN, COLOR_NAVY_FILL);
  draw_cap_centered(8U, 44U, 80U, 34U, "I/A", COLOR_WHITE, COLOR_NAVY_FILL);

  st7789_draw_round_rect(8U, 83U, 80U, 34U, 8U, COLOR_BLUE, COLOR_NAVY_FILL);
  draw_cap_centered(8U, 83U, 80U, 34U, "P/W", COLOR_WHITE, COLOR_NAVY_FILL);

  st7789_draw_round_rect(256U, 5U, 56U, 34U, 8U, COLOR_TILE_EDGE, COLOR_TILE_FILL);
  st7789_draw_round_rect(256U, 44U, 56U, 34U, 8U, COLOR_TILE_EDGE, COLOR_TILE_FILL);
  st7789_draw_round_rect(256U, 83U, 56U, 34U, 8U, COLOR_TILE_EDGE, COLOR_TILE_FILL);

  st7789_fill_rect(8U, 129U, 304U, 2U, COLOR_TILE_EDGE);
  st7789_fill_rect(82U, 134U, 2U, 32U, COLOR_TILE_EDGE);
  st7789_fill_rect(200U, 134U, 2U, 32U, COLOR_TILE_EDGE);
  st7789_fill_rect(256U, 134U, 2U, 32U, COLOR_TILE_EDGE);

  draw_page_pips(23U, 160U, UI_PAGE_MAIN);
  g_has_prev = false;
  g_prev_vp = 0xFFU;
  g_prev_mid[0] = '\0';
  g_prev_badge[0] = '\0';
}

static void render_main_page(const MeterSnapshot_t *snap, const DeviceConfig_t *cfg,
                             const UiState_t *st, bool usb_connected) {
  bool log_active = st->flash_ok && !st->log_paused;
  UiRenderModel_t cur;
  ui_format_model(snap, cfg->otp_01c, usb_connected, log_active, &cur);

  /* Override tile3 to PAU when flash is present but user paused logging */
  if (snap->badge_code == METER_BADGE_NONE && st->flash_ok && st->log_paused) {
    cur.tile3 = "PAU";
    cur.tile3_color = COLOR_AMBER;
  }

  uint16_t u_col = (snap->status_flags & METER_FLAG_OV) ? COLOR_YELLOW : COLOR_WHITE;
  uint16_t i_col = (snap->status_flags & METER_FLAG_OC) ? COLOR_YELLOW :
                   (snap->dir == METER_DIR_REV ? COLOR_ORANGE : COLOR_WHITE);
  uint16_t p_col = (snap->ui_state == METER_STATE_ERR) ? COLOR_RED : COLOR_WHITE;

  if (!g_has_prev || strcmp(cur.u_str, g_prev.u_str) != 0 || u_col != g_prev_u_col) {
    draw_big_str(98U, 8U, 150U, cur.u_str, u_col);
    g_prev_u_col = u_col;
  }
  if (!g_has_prev || strcmp(cur.i_str, g_prev.i_str) != 0 || i_col != g_prev_i_col) {
    draw_big_str(98U, 47U, 150U, cur.i_str, i_col);
    g_prev_i_col = i_col;
  }
  if (!g_has_prev || strcmp(cur.p_str, g_prev.p_str) != 0 || p_col != g_prev_p_col) {
    draw_big_str(98U, 86U, 150U, cur.p_str, p_col);
    g_prev_p_col = p_col;
  }

  if (!g_has_prev || strcmp(cur.tile1, g_prev.tile1) != 0 || cur.tile1_color != g_prev.tile1_color) {
    draw_tile_text(5U, cur.tile1, cur.tile1_color);
  }
  if (!g_has_prev || strcmp(cur.tile2, g_prev.tile2) != 0 || cur.tile2_color != g_prev.tile2_color) {
    draw_tile_text(44U, cur.tile2, cur.tile2_color);
  }
  if (!g_has_prev || strcmp(cur.tile3, g_prev.tile3) != 0 || cur.tile3_color != g_prev.tile3_color) {
    draw_tile_text(83U, cur.tile3, cur.tile3_color);
  }

  /* VP progress bar */
  if (snap->vp_pct != g_prev_vp) {
    uint16_t bar_col = (snap->vp_pct >= 80U) ? COLOR_GREEN :
                       (snap->vp_pct >= 30U) ? COLOR_CYAN : COLOR_ORANGE;
    st7789_draw_progress_bar(8U, 123U, 304U, 3U, snap->vp_pct, bar_col, COLOR_GRID_DARK);
    g_prev_vp = snap->vp_pct;
  }

  if (!g_has_prev || strcmp(cur.vp_str, g_prev.vp_str) != 0) {
    draw_med_field(11U, 138U, 68U, cur.vp_str, COLOR_WHITE, COLOR_BLACK);
  }

  /* Middle bottom cell: cycles Ah/Wh -> Peak P/I -> Rload/Vmin via KEY2 short */
  char mid[20];
  uint16_t mid_col = COLOR_DIM_GRAY;
  if (st->main_sub == UI_MAIN_SUB_ENERGY) {
    memcpy(mid, cur.energy_str, sizeof(cur.energy_str));
  } else if (st->main_sub == UI_MAIN_SUB_PEAK) {
    char p_pk[8];
    fmt_power_mw(snap->p_max_mw, p_pk);
    (void)snprintf(mid, sizeof(mid), "Pk%sW %luA", p_pk, (unsigned long)(snap->i_max_ma / 1000U));
    mid_col = COLOR_CYAN;
  } else {
    char r_str[12];
    ui_fmt_resistance(snap->r_load_mohm, snap->is_null, r_str);
    (void)snprintf(mid, sizeof(mid), "R:%s Mn%luV", r_str, (unsigned long)(snap->v_min_mv / 1000U));
    mid_col = COLOR_ORANGE;
  }
  if (!g_has_prev || strcmp(mid, g_prev_mid) != 0) {
    draw_med_field(88U, 143U, 108U, mid, mid_col, COLOR_BLACK);
    memcpy(g_prev_mid, mid, sizeof(mid));
  }

  if (!g_has_prev || strcmp(cur.temp_str, g_prev.temp_str) != 0 || cur.temp_color != g_prev.temp_color) {
    st7789_fill_rect(206U, 142U, 46U, 16U, COLOR_BLACK);
    draw_med_str(209U, 143U, cur.temp_str, cur.temp_color, COLOR_BLACK);
    uint16_t deg_x = (uint16_t)(209U + strlen(cur.temp_str) * FONT_MED_W + 2U);
    st7789_fill_rect(deg_x, 143U, 4U, 4U, COLOR_WHITE);
    st7789_fill_rect((uint16_t)(deg_x + 1U), 144U, 2U, 2U, COLOR_BLACK);
    draw_med_str((uint16_t)(deg_x + 6U), 143U, "C", COLOR_WHITE, COLOR_BLACK);
  }

  const char *b_txt = NULL;
  uint16_t b_col = 0U;
  get_effective_badge(&cur, st, &b_txt, &b_col);
  if (!g_has_prev || strcmp(b_txt, g_prev_badge) != 0 || b_col != g_prev_badge_col) {
    st7789_fill_rect(261U, 138U, 52U, 24U, COLOR_BLACK);
    draw_cap_centered(261U, 138U, 52U, 24U, b_txt, b_col, COLOR_BLACK);
    (void)snprintf(g_prev_badge, sizeof(g_prev_badge), "%s", b_txt);
    g_prev_badge_col = b_col;
  }

  g_prev = cur;
  g_has_prev = true;
}

/* ==================== PAGE 1: STATS ==================== */

static void draw_stat_card(uint16_t x, uint16_t y, const char *label, const char *val, uint16_t accent) {
  st7789_draw_round_rect(x, y, 98U, 40U, 6U, accent, COLOR_CARD_FILL);
  draw_med_str((uint16_t)(x + 8U), (uint16_t)(y + 5U), label, accent, COLOR_CARD_FILL);
  draw_med_field((uint16_t)(x + 8U), (uint16_t)(y + 21U), 84U, val, COLOR_WHITE, COLOR_CARD_FILL);
}

static void draw_stats_chrome(void) {
  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);
  st7789_draw_round_rect(8U, 4U, 58U, 20U, 5U, COLOR_CYAN, COLOR_NAVY_FILL);
  draw_med_centered(8U, 4U, 58U, 20U, "STATS", COLOR_CYAN, COLOR_NAVY_FILL);
  st7789_fill_rect(8U, 27U, 304U, 1U, COLOR_TILE_EDGE);

  st7789_draw_round_rect(8U, 124U, 304U, 24U, 5U, COLOR_TILE_EDGE, COLOR_NAVY_FILL);

  draw_page_pips(8U, 159U, UI_PAGE_STATS);
  draw_med_str(116U, 153U, "K1:PAGE  K1L:HLD  K2L:RST", COLOR_MUTED_GRAY, COLOR_BLACK);
}

static void render_stats_page(const MeterSnapshot_t *snap, const DeviceConfig_t *cfg,
                              const UiState_t *st, bool usb_connected) {
  UiRenderModel_t cur;
  ui_format_model(snap, cfg->otp_01c, usb_connected, st->flash_ok && !st->log_paused, &cur);

  char buf[16], t_str[12];
  ui_fmt_uptime(snap->session_s, t_str);
  draw_med_field(74U, 7U, 72U, t_str, COLOR_DIM_GRAY, COLOR_BLACK);

  const char *b_txt = NULL;
  uint16_t b_col = 0U;
  get_effective_badge(&cur, st, &b_txt, &b_col);
  draw_header_state_pill(b_txt, b_col);

  char vstr[8], istr[8], pstr[8];
  fmt_fixed_3(snap->v_max_mv, vstr);
  (void)snprintf(buf, sizeof(buf), "%s V", vstr);
  draw_stat_card(8U, 32U, "V MAX", buf, COLOR_ORANGE);

  fmt_fixed_3(snap->i_max_ma, istr);
  (void)snprintf(buf, sizeof(buf), "%s A", istr);
  draw_stat_card(111U, 32U, "I MAX", buf, COLOR_GREEN);

  fmt_power_mw(snap->p_max_mw, pstr);
  (void)snprintf(buf, sizeof(buf), "%s W", pstr);
  draw_stat_card(214U, 32U, "P MAX", buf, COLOR_BLUE);

  fmt_fixed_3(snap->v_min_mv, vstr);
  (void)snprintf(buf, sizeof(buf), "%s V", vstr);
  draw_stat_card(8U, 78U, "V MIN", buf, COLOR_ORANGE_DIM);

  fmt_power_mw(snap->p_avg_mw, pstr);
  (void)snprintf(buf, sizeof(buf), "%s W", pstr);
  draw_stat_card(111U, 78U, "P AVG", buf, COLOR_CYAN);

  ui_fmt_resistance(snap->r_load_mohm, snap->is_null, buf);
  draw_stat_card(214U, 78U, "R LOAD", buf, COLOR_TILE_EDGE);

  char summary[44];
  char tmax_s[8];
  fmt_temp(snap->t_max_01c, tmax_s);
  (void)snprintf(summary, sizeof(summary), "%s  Tmax:%sC", cur.energy_str, tmax_s);
  draw_med_centered(12U, 127U, 296U, 18U, summary, COLOR_WHITE, COLOR_NAVY_FILL);
}

/* ==================== PAGE 2: WAVE ==================== */

static uint32_t wave_extract(const WaveSample_t *s, UiWaveCh_t ch) {
  switch (ch) {
    case UI_WAVE_CH_P: return s->p_100mw;  /* 0.1 W LSB */
    case UI_WAVE_CH_I: return s->i_10ma;   /* 0.01 A LSB */
    case UI_WAVE_CH_U: return s->v_mv;     /* 1 mV LSB */
    case UI_WAVE_CH_T: return (s->t_01c > 0) ? (uint32_t)s->t_01c : 0U;
    default: return 0U;
  }
}

static void fmt_wave_val(uint32_t val, UiWaveCh_t ch, char out[16]) {
  switch (ch) {
    case UI_WAVE_CH_P:
      if (val > 99999U) val = 99999U;
      (void)snprintf(out, 16U, "%lu.%luW", (unsigned long)(val / 10U), (unsigned long)(val % 10U));
      break;
    case UI_WAVE_CH_I:
      if (val > 99999U) val = 99999U;
      (void)snprintf(out, 16U, "%lu.%02luA", (unsigned long)(val / 100U), (unsigned long)(val % 100U));
      break;
    case UI_WAVE_CH_U:
      if (val > 99999U) val = 99999U;
      (void)snprintf(out, 16U, "%lu.%02luV", (unsigned long)(val / 1000U), (unsigned long)((val % 1000U) / 10U));
      break;
    case UI_WAVE_CH_T:
      if (val > 9999U) val = 9999U;
      (void)snprintf(out, 16U, "%lu.%luC", (unsigned long)(val / 10U), (unsigned long)(val % 10U));
      break;
    default:
      out[0] = '\0';
      break;
  }
}

static void draw_wave_chrome(void) {
  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);
  st7789_draw_round_rect(8U, 28U, 304U, 118U, 6U, COLOR_TILE_EDGE, COLOR_BLACK);
  draw_page_pips(8U, 159U, UI_PAGE_WAVE);
  draw_med_str(122U, 153U, "K1:PAGE  K2:CH  K2L:TB", COLOR_MUTED_GRAY, COLOR_BLACK);
  g_wave_dirty = 1U;
}

static void render_wave_page(const MeterSnapshot_t *snap, const DeviceConfig_t *cfg,
                             const UiState_t *st, bool usb_connected) {
  UiRenderModel_t cur;
  ui_format_model(snap, cfg->otp_01c, usb_connected, st->flash_ok && !st->log_paused, &cur);

  static const char *ch_names[UI_WAVE_CH_COUNT] = {"P/W", "I/A", "U/V", "T/C"};
  static const uint16_t ch_cols[UI_WAVE_CH_COUNT] = {COLOR_BLUE, COLOR_GREEN, COLOR_ORANGE, COLOR_RED};

  uint16_t col = ch_cols[st->wave_ch];
  const WaveRing_t *ring = st->wave_slow ? &g_wave_slow : &g_wave_fast;

  if (g_prev_wave_ch != (uint8_t)st->wave_ch || g_prev_wave_slow != st->wave_slow) {
    st7789_draw_round_rect(8U, 4U, 46U, 20U, 5U, col, COLOR_NAVY_FILL);
    draw_med_centered(8U, 4U, 46U, 20U, ch_names[st->wave_ch], col, COLOR_NAVY_FILL);

    st7789_draw_round_rect(198U, 4U, 48U, 20U, 5U, COLOR_TILE_EDGE, COLOR_NAVY_FILL);
    draw_med_centered(198U, 4U, 48U, 20U, st->wave_slow ? "120s" : "12s", COLOR_WHITE, COLOR_NAVY_FILL);
    g_prev_wave_ch = (uint8_t)st->wave_ch;
    g_prev_wave_slow = st->wave_slow;
    g_wave_dirty = 1U;
  }

  /* Live reading in header */
  char live_s[16];
  uint32_t latest = 0U;
  if (ring->count > 0U) {
    uint8_t li = (uint8_t)((ring->head + UI_WAVE_LEN - 1U) % UI_WAVE_LEN);
    latest = wave_extract(&ring->buf[li], st->wave_ch);
  }
  fmt_wave_val(latest, st->wave_ch, live_s);
  draw_med_field(62U, 7U, 126U, live_s, col, COLOR_BLACK);

  const char *b_txt = NULL;
  uint16_t b_col = 0U;
  get_effective_badge(&cur, st, &b_txt, &b_col);
  draw_header_state_pill(b_txt, b_col);

  if (!g_wave_dirty) return;
  g_wave_dirty = 0U;

  /* Auto-range Y axis */
  uint32_t vmin = 0xFFFFFFFFUL, vmax = 0U;
  for (uint8_t i = 0U; i < ring->count; i++) {
    uint8_t idx = (uint8_t)((ring->head + UI_WAVE_LEN - ring->count + i) % UI_WAVE_LEN);
    uint32_t v = wave_extract(&ring->buf[idx], st->wave_ch);
    if (v < vmin) vmin = v;
    if (v > vmax) vmax = v;
  }
  if (ring->count == 0U) {
    vmin = 0U;
    vmax = 100U;
  } else if (vmax == vmin) {
    vmax = vmin + 10U;
  } else {
    uint32_t pad = (vmax - vmin) / 10U;
    if (pad == 0U) pad = 1U;
    vmin = (vmin > pad) ? (vmin - pad) : 0U;
    vmax += pad;
  }

  /* Y labels (left column inside frame) */
  char lbl[16];
  fmt_wave_val(vmax, st->wave_ch, lbl);
  draw_med_field(12U, 34U, 50U, lbl, COLOR_DIM_GRAY, COLOR_BLACK);
  fmt_wave_val((vmin + vmax) / 2U, st->wave_ch, lbl);
  draw_med_field(12U, 79U, 50U, lbl, COLOR_MUTED_GRAY, COLOR_BLACK);
  fmt_wave_val(vmin, st->wave_ch, lbl);
  draw_med_field(12U, 124U, 50U, lbl, COLOR_DIM_GRAY, COLOR_BLACK);

  /* Plot area: x=64..303 (240px = 120 * 2px), y=34..139 (106px) */
  const uint16_t px0 = 64U;
  const uint16_t py0 = 34U;
  const uint16_t ph = 106U;
  const uint16_t py_bot = (uint16_t)(py0 + ph - 1U);

  st7789_fill_rect(px0, py0, 240U, ph, COLOR_BLACK);
  st7789_fill_rect(px0, py0, 240U, 1U, COLOR_GRID_DARK);
  st7789_fill_rect(px0, (uint16_t)(py0 + ph / 4U), 240U, 1U, COLOR_GRID_DARK);
  st7789_fill_rect(px0, (uint16_t)(py0 + ph / 2U), 240U, 1U, COLOR_GRID_DARK);
  st7789_fill_rect(px0, (uint16_t)(py0 + (ph * 3U) / 4U), 240U, 1U, COLOR_GRID_DARK);
  st7789_fill_rect(px0, py_bot, 240U, 1U, COLOR_TILE_EDGE);

  uint32_t span = (vmax > vmin) ? (vmax - vmin) : 1U;
  uint16_t prev_y = py_bot;
  uint8_t start_x_slot = (uint8_t)(UI_WAVE_LEN - ring->count);

  for (uint8_t i = 0U; i < ring->count; i++) {
    uint8_t idx = (uint8_t)((ring->head + UI_WAVE_LEN - ring->count + i) % UI_WAVE_LEN);
    uint32_t v = wave_extract(&ring->buf[idx], st->wave_ch);
    uint32_t norm = ((v - vmin) * (uint32_t)(ph - 4U)) / span;
    if (norm > (ph - 4U)) norm = ph - 4U;
    uint16_t y = (uint16_t)(py_bot - 1U - norm);
    uint16_t x = (uint16_t)(px0 + (uint16_t)(start_x_slot + i) * 2U);

    if (i == 0U) prev_y = y;
    uint16_t y_lo = (y < prev_y) ? y : prev_y;
    uint16_t y_hi = (y > prev_y) ? y : prev_y;
    uint16_t seg_h = (uint16_t)(y_hi - y_lo + 2U);
    if (y_lo + seg_h > py_bot) seg_h = (uint16_t)(py_bot - y_lo);
    st7789_fill_rect(x, y_lo, 2U, seg_h, col);
    prev_y = y;
  }
}

/* ==================== PAGE 3: SET ==================== */

static void draw_set_row(uint8_t row, const char *label, const char *val,
                         bool selected, uint8_t bar_pct, uint16_t val_col) {
  uint16_t y = (uint16_t)(32U + (uint16_t)row * 19U);
  uint16_t bg = selected ? COLOR_TILE_FILL : COLOR_BLACK;
  st7789_fill_rect(8U, y, 304U, 17U, bg);
  if (selected) {
    st7789_fill_rect(8U, y, 3U, 17U, COLOR_CYAN);
  }
  draw_med_str(18U, (uint16_t)(y + 2U), label, selected ? COLOR_WHITE : COLOR_DIM_GRAY, bg);
  if (row == UI_SET_BL) {
    st7789_draw_progress_bar(148U, (uint16_t)(y + 6U), 92U, 5U, bar_pct, COLOR_ORANGE, COLOR_GRID_DARK);
  }
  draw_med_field(246U, (uint16_t)(y + 2U), 62U, val, val_col, bg);
}

static void draw_set_chrome(void) {
  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);
  st7789_draw_round_rect(8U, 4U, 58U, 20U, 5U, COLOR_CYAN, COLOR_NAVY_FILL);
  draw_med_centered(8U, 4U, 58U, 20U, "SETUP", COLOR_CYAN, COLOR_NAVY_FILL);
  st7789_fill_rect(8U, 27U, 304U, 1U, COLOR_TILE_EDGE);

  draw_page_pips(8U, 159U, UI_PAGE_SET);
  draw_med_str(116U, 153U, "K1:NEXT  K2:CHG  K1L:EXIT", COLOR_MUTED_GRAY, COLOR_BLACK);
  g_prev_set_item = 0xFFU;
}

static void render_set_page(const DeviceConfig_t *cfg, const UiState_t *st, bool usb_connected) {
  bool toast_on = (st->toast_ticks > 0U && st->toast_text != NULL);

  if (g_prev_set_item == (uint8_t)st->set_item &&
      g_prev_dirty == st->cfg_dirty &&
      g_prev_bl == cfg->backlight_pct &&
      g_prev_rot == cfg->lcd_rotation &&
      g_prev_inv == cfg->lcd_invert &&
      g_prev_log_paused == st->log_paused &&
      g_prev_set_toast == toast_on &&
      g_prev_set_usb == usb_connected &&
      g_prev_set_flash == st->flash_ok) {
    return;
  }

  char hdr[28];
  (void)snprintf(hdr, sizeof(hdr), "FW1.1 %s %s",
                 st->flash_ok ? "FL:OK" : "FL:NO",
                 usb_connected ? "USB" : "---");
  draw_med_field(176U, 7U, 136U, hdr, COLOR_DIM_GRAY, COLOR_BLACK);
  draw_med_field(74U, 7U, 88U,
                 st->cfg_dirty ? "*UNSAVED" : "SAVED",
                 st->cfg_dirty ? COLOR_AMBER : COLOR_GREEN, COLOR_BLACK);

  char bl_s[8];
  (void)snprintf(bl_s, sizeof(bl_s), "%u%%", (unsigned)cfg->backlight_pct);
  draw_set_row(UI_SET_BL, "BACKLIGHT", bl_s, st->set_item == UI_SET_BL,
               cfg->backlight_pct, COLOR_ORANGE);
  draw_set_row(UI_SET_ROT, "ROTATION", cfg->lcd_rotation ? "180 DEG" : "0 DEG",
               st->set_item == UI_SET_ROT, 0U, COLOR_WHITE);
  draw_set_row(UI_SET_INV, "LCD INVERT", cfg->lcd_invert ? "ON" : "OFF",
               st->set_item == UI_SET_INV, 0U, cfg->lcd_invert ? COLOR_GREEN : COLOR_DIM_GRAY);
  draw_set_row(UI_SET_LOG, "FLASH LOG",
               !st->flash_ok ? "NO FLASH" : (st->log_paused ? "PAUSED" : "ON"),
               st->set_item == UI_SET_LOG, 0U,
               !st->flash_ok ? COLOR_RED : (st->log_paused ? COLOR_AMBER : COLOR_GREEN));
  draw_set_row(UI_SET_CLR, "RESET DATA",
               toast_on ? st->toast_text : "PRESS K2",
               st->set_item == UI_SET_CLR, 0U,
               toast_on ? st->toast_color : COLOR_CYAN);
  draw_set_row(UI_SET_EXIT, "SAVE & EXIT", "-> MAIN",
               st->set_item == UI_SET_EXIT, 0U, COLOR_GREEN);

  g_prev_set_item = (uint8_t)st->set_item;
  g_prev_dirty = st->cfg_dirty;
  g_prev_bl = cfg->backlight_pct;
  g_prev_rot = cfg->lcd_rotation;
  g_prev_inv = cfg->lcd_invert;
  g_prev_log_paused = st->log_paused;
  g_prev_set_toast = toast_on;
  g_prev_set_usb = usb_connected;
  g_prev_set_flash = st->flash_ok;
}

void ui_frme_render_state(const MeterSnapshot_t *snap, const DeviceConfig_t *cfg,
                          const UiState_t *st, bool usb_connected) {
  if (!snap || !cfg || !st) return;

  if (st->page != g_active_page) {
    g_active_page = st->page;
    switch (st->page) {
      case UI_PAGE_MAIN:  draw_main_chrome(); break;
      case UI_PAGE_STATS: draw_stats_chrome(); break;
      case UI_PAGE_WAVE:  draw_wave_chrome(); break;
      case UI_PAGE_SET:   draw_set_chrome(); break;
      default:            draw_main_chrome(); break;
    }
  }

  switch (st->page) {
    case UI_PAGE_MAIN:  render_main_page(snap, cfg, st, usb_connected); break;
    case UI_PAGE_STATS: render_stats_page(snap, cfg, st, usb_connected); break;
    case UI_PAGE_WAVE:  render_wave_page(snap, cfg, st, usb_connected); break;
    case UI_PAGE_SET:   render_set_page(cfg, st, usb_connected); break;
    default:            render_main_page(snap, cfg, st, usb_connected); break;
  }
}

void ui_frme_render(const MeterSnapshot_t *snap, int16_t otp_01c,
                    bool usb_connected, bool log_active) {
  DeviceConfig_t tmp_cfg;
  memset(&tmp_cfg, 0, sizeof(tmp_cfg));
  tmp_cfg.otp_01c = otp_01c;
  tmp_cfg.backlight_pct = 100U;
  UiState_t st = {
      .page = UI_PAGE_MAIN,
      .main_sub = UI_MAIN_SUB_ENERGY,
      .flash_ok = log_active,
      .log_paused = false,
  };
  ui_frme_render_state(snap, &tmp_cfg, &st, usb_connected);
}

#endif /* UI_HOST_TEST */
