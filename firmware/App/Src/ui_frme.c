#include "ui_frme.h"
#include "st7789.h"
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

static UiRenderModel_t g_prev;
static bool g_has_prev = false;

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

static void draw_tile_text(uint16_t ry, const char *str, uint16_t fg) {
  st7789_fill_rect(260U, (uint16_t)(ry + 5U), 48U, 24U, COLOR_TILE_FILL);
  if (str && str[0] != '\0') {
    draw_cap_centered(256U, ry, 56U, 34U, str, fg, COLOR_TILE_FILL);
  }
}

void ui_frme_init(void) {
  g_has_prev = false;
  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);

  /* Left capsules: U/V (orange), I/A (green), P/W (blue) */
  st7789_draw_round_rect(8U, 6U, 80U, 34U, 8U, COLOR_ORANGE, COLOR_NAVY_FILL);
  draw_cap_centered(8U, 6U, 80U, 34U, "U/V", COLOR_WHITE, COLOR_NAVY_FILL);

  st7789_draw_round_rect(8U, 46U, 80U, 34U, 8U, COLOR_GREEN, COLOR_NAVY_FILL);
  draw_cap_centered(8U, 46U, 80U, 34U, "I/A", COLOR_WHITE, COLOR_NAVY_FILL);

  st7789_draw_round_rect(8U, 86U, 80U, 34U, 8U, COLOR_BLUE, COLOR_NAVY_FILL);
  draw_cap_centered(8U, 86U, 80U, 34U, "P/W", COLOR_WHITE, COLOR_NAVY_FILL);

  /* Right 3 rounded tiles */
  st7789_draw_round_rect(256U, 6U, 56U, 34U, 8U, COLOR_TILE_EDGE, COLOR_TILE_FILL);
  st7789_draw_round_rect(256U, 46U, 56U, 34U, 8U, COLOR_TILE_EDGE, COLOR_TILE_FILL);
  st7789_draw_round_rect(256U, 86U, 56U, 34U, 8U, COLOR_TILE_EDGE, COLOR_TILE_FILL);

  /* Bottom bar divider lines */
  st7789_fill_rect(8U, 128U, 304U, 2U, COLOR_TILE_EDGE);
  st7789_fill_rect(82U, 132U, 2U, 34U, COLOR_TILE_EDGE);
  st7789_fill_rect(200U, 132U, 2U, 34U, COLOR_TILE_EDGE);
  st7789_fill_rect(256U, 132U, 2U, 34U, COLOR_TILE_EDGE);
}

void ui_frme_render(const MeterSnapshot_t *snap, int16_t otp_01c,
                    bool usb_connected, bool log_active) {
  UiRenderModel_t cur;
  ui_format_model(snap, otp_01c, usb_connected, log_active, &cur);

  if (!g_has_prev || strcmp(cur.u_str, g_prev.u_str) != 0) {
    draw_big_str(98U, 9U, 150U, cur.u_str, COLOR_WHITE);
  }
  if (!g_has_prev || strcmp(cur.i_str, g_prev.i_str) != 0) {
    draw_big_str(98U, 49U, 150U, cur.i_str, COLOR_WHITE);
  }
  if (!g_has_prev || strcmp(cur.p_str, g_prev.p_str) != 0) {
    draw_big_str(98U, 89U, 150U, cur.p_str, COLOR_WHITE);
  }

  if (!g_has_prev || strcmp(cur.tile1, g_prev.tile1) != 0 || cur.tile1_color != g_prev.tile1_color) {
    draw_tile_text(6U, cur.tile1, cur.tile1_color);
  }
  if (!g_has_prev || strcmp(cur.tile2, g_prev.tile2) != 0 || cur.tile2_color != g_prev.tile2_color) {
    draw_tile_text(46U, cur.tile2, cur.tile2_color);
  }
  if (!g_has_prev || strcmp(cur.tile3, g_prev.tile3) != 0 || cur.tile3_color != g_prev.tile3_color) {
    draw_tile_text(86U, cur.tile3, cur.tile3_color);
  }

  if (!g_has_prev || strcmp(cur.vp_str, g_prev.vp_str) != 0) {
    st7789_fill_rect(10U, 142U, 68U, 16U, COLOR_BLACK);
    draw_med_str(12U, 143U, cur.vp_str, COLOR_WHITE, COLOR_BLACK);
  }
  if (!g_has_prev || strcmp(cur.energy_str, g_prev.energy_str) != 0) {
    st7789_fill_rect(88U, 142U, 108U, 16U, COLOR_BLACK);
    draw_med_str(90U, 143U, cur.energy_str, COLOR_DIM_GRAY, COLOR_BLACK);
  }
  if (!g_has_prev || strcmp(cur.temp_str, g_prev.temp_str) != 0 || cur.temp_color != g_prev.temp_color) {
    st7789_fill_rect(206U, 142U, 46U, 16U, COLOR_BLACK);
    draw_med_str(208U, 143U, cur.temp_str, cur.temp_color, COLOR_BLACK);
    /* Crisp hollow 3x3 degree symbol + C */
    uint16_t deg_x = (uint16_t)(208U + strlen(cur.temp_str) * FONT_MED_W + 2U);
    st7789_fill_rect(deg_x, 143U, 4U, 4U, COLOR_WHITE);
    st7789_fill_rect((uint16_t)(deg_x + 1U), 144U, 2U, 2U, COLOR_BLACK);
    draw_med_str((uint16_t)(deg_x + 6U), 143U, "C", COLOR_WHITE, COLOR_BLACK);
  }
  if (!g_has_prev || strcmp(cur.state_str, g_prev.state_str) != 0 || cur.state_color != g_prev.state_color) {
    st7789_fill_rect(262U, 138U, 50U, 24U, COLOR_BLACK);
    draw_cap_centered(262U, 138U, 50U, 24U, cur.state_str, cur.state_color, COLOR_BLACK);
  }

  g_prev = cur;
  g_has_prev = true;
}

#endif /* UI_HOST_TEST */
