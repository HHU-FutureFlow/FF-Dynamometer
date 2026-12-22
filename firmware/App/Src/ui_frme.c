#include "ui_frme.h"
#include "st7789.h"
#include <stdio.h>
#include <string.h>

#ifndef UI_HOST_TEST
#include "ui_anim.h"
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
    memcpy(out->i_str, "0.000", 6U);
    memcpy(out->p_str, "0.000", 6U);
  } else {
    fmt_fixed_3(abs_i, out->i_str);
    fmt_power_mw(abs_p, out->p_str);
  }

  /* Voltage percentage label (0..100%) */
  uint8_t vp = (snap->vp_pct > 100U) ? 100U : snap->vp_pct;
  (void)snprintf(out->vp_str, sizeof(out->vp_str), "VP %u%%", (unsigned)vp);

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
    memcpy(out->state_str, "WARN", 5U);
    out->state_color = COLOR_YELLOW;
  } else {
    memcpy(out->state_str, "RUN", 4U);
    out->state_color = COLOR_GREEN;
  }

  /* Tile 1: Current direction arrow */
  if (snap->dir == METER_DIR_FWD) {
    out->tile1 = ">>>";
    out->tile1_color = COLOR_GREEN;
  } else if (snap->dir == METER_DIR_REV) {
    out->tile1 = "<<<";
    out->tile1_color = COLOR_ORANGE;
  } else {
    out->tile1 = "---";
    out->tile1_color = COLOR_MUTED_GRAY;
  }

  /* Tile 2: USB link status */
  if (usb_connected) {
    out->tile2 = "USB";
    out->tile2_color = COLOR_CYAN;
  } else {
    out->tile2 = "";
    out->tile2_color = COLOR_TILE_FILL;
  }

  /* Tile 3: Logger status */
  if (log_active) {
    out->tile3 = "REC";
    out->tile3_color = COLOR_GREEN;
  } else {
    out->tile3 = "";
    out->tile3_color = COLOR_TILE_FILL;
  }
}

#ifndef UI_HOST_TEST

/* High-resolution waveform ring buffers: 120 samples * 12 bytes * 2 = 2880 B RAM */
typedef struct {
  uint32_t i_ma;  /* 1 mA LSB */
  uint32_t p_mw;  /* 1 mW LSB */
  uint16_t v_mv;  /* 1 mV LSB */
  int16_t  t_01c; /* 0.1 C LSB */
} WaveSample_t;

typedef struct {
  WaveSample_t buf[UI_WAVE_LEN];
  uint8_t head;
  uint8_t count;
} WaveRing_t;

#define WAVE_PLOT_X0  64U
#define WAVE_PLOT_Y0  34U
#define WAVE_PLOT_W   240U
#define WAVE_PLOT_H   106U
#define WAVE_NO_VAL   0xFFFFU

static WaveRing_t g_wave_fast; /* 10 Hz -> 12 s */
static WaveRing_t g_wave_slow; /* 1 Hz  -> 120 s */
static uint8_t    g_slow_div = 0U;
static uint8_t    g_wave_half_step = 0U;

/* Single-column RGB565 buffer (212 B) + previous column Y cache (480 B) */
static uint16_t g_wave_col_buf[WAVE_PLOT_H];
static uint16_t g_wave_prev_yq4[WAVE_PLOT_W];
static uint8_t  g_wave_force_full = 1U;
static uint8_t  g_wave_has_scale = 0U;
static uint32_t g_wave_disp_vmin = 0U;
static uint32_t g_wave_disp_vmax = 100U;

static UiPage_t        g_active_page = (UiPage_t)0xFFU;
static UiRenderModel_t g_prev;
static bool            g_has_prev = false;
static uint8_t         g_prev_vp = 0xFFU;
static char            g_prev_mid[24];
static char            g_prev_badge[8];
static uint16_t        g_prev_badge_col = 0U;
static uint16_t        g_prev_u_col = 0U, g_prev_i_col = 0U, g_prev_p_col = 0U;

static char            g_prev_hdr_badge[8];
static uint16_t        g_prev_hdr_badge_col = 0U;
static char            g_prev_stats_uptime[20];
static char            g_prev_stats_cards[6][16];
static char            g_prev_stats_summary[48];
static uint16_t        g_prev_stats_tcol = 0U;

static uint8_t         g_wave_dirty = 1U;
static uint8_t         g_prev_wave_ch = 0xFFU;
static bool            g_prev_wave_slow = false;
static char            g_prev_wave_live[16];
static char            g_prev_wave_ymax[16];
static char            g_prev_wave_ymid[16];
static char            g_prev_wave_ymin[16];

static uint8_t         g_prev_set_item = 0xFFU;
static bool            g_prev_dirty = false;
static uint8_t         g_prev_bl = 0xFFU, g_prev_rot = 0xFFU, g_prev_inv = 0xFFU;
static uint8_t         g_prev_boot_dis = 0xFFU;
static bool            g_prev_log_paused = false;
static bool            g_prev_set_toast = false;
static const char     *g_prev_set_toast_txt = NULL;
static bool            g_prev_set_usb = false;
static bool            g_prev_set_flash = false;

/* ==================== Astra UI Animation State ==================== */
typedef struct {
  /* Page chrome unfold (half-width of expanding divider line, 0..152 px) */
  int32_t unfold_q8;
  int16_t unfold_prev_hw;

  /* Elastic sliding page indicator pill */
  int32_t pip_x_q8;
  int32_t pip_w_q8;
  int16_t pip_prev_x;
  int16_t pip_prev_w;

  /* Smooth VP progress bar (MAIN, 0..304 px) */
  int32_t vp_px_q8;
  int16_t vp_prev_px;
  uint16_t vp_prev_col;

  /* Smooth main_sub text slide-up (MAIN bottom-middle slot) */
  int32_t sub_y_q8;
  int32_t sub_line_hw_q8;
  int16_t sub_prev_y;
  int16_t sub_prev_hw;
  uint8_t prev_main_sub;

  /* SETUP List: sliding selector bar, vertical scrollbar, backlight slider, unfold */
  int32_t set_hl_y_q8;
  int16_t set_hl_prev_y;
  int32_t set_scr_x_q8;
  int32_t set_scr_h_q8;
  int16_t set_scr_prev_x;
  int16_t set_scr_prev_h;
  int32_t set_bl_px_q8;
  int16_t set_bl_prev_px;
  uint8_t set_unfold_row; /* 0..UI_SET_COUNT */

  /* Floating Astra popInfo() toast banner */
  int32_t     toast_y_q8;
  int16_t     toast_prev_y;
  bool        toast_visible;
  bool        toast_closing;
  uint16_t    toast_col;
  char        toast_buf[12];
  uint16_t    toast_x;
  uint16_t    toast_w;

  /* Subtle corner bracket accent pop on MAIN/STATS */
  int32_t ret_len_q8;
  int16_t ret_prev_len;
} UiAnim_t;

static UiAnim_t g_anim;
static uint8_t  g_ui_anim_flags = 0U;
static uint8_t  g_anim_speed = ANIM_SPEED_NORMAL;

static inline bool anim_enabled(uint8_t dis_bit) {
  if ((g_ui_anim_flags & UI_ANIM_DIS_ALL) != 0U) return false;
  return (g_ui_anim_flags & dis_bit) == 0U;
}

static inline uint8_t anim_gain(uint8_t base_gain) {
  return astra_scale_gain(base_gain, g_anim_speed);
}

#define SET_ROW_X       8U
#define SET_ROW_W       295U
#define SET_ROW_H       16U
#define SET_ROW_PITCH   17U
#define SET_ROW_Y0      31U
#define SET_LIST_H      (UI_SET_COUNT * SET_ROW_PITCH - 1U) /* 118 px */
#define SET_SCR_X_TRG   307U
#define SET_SCR_W       5U
#define SET_BL_BAR_X    136U
#define SET_BL_BAR_W    108U
#define SET_BL_BAR_YOFF 5U
#define SET_BL_BAR_H    5U
#define TOAST_H         20U
#define TOAST_Y_HIDDEN  (-24)
#define TOAST_Y_SHOWN   4
#define PIP_TRACK_W     39U
#define PIP_ACTIVE_W    12U
#define PIP_DOT_W       5U
#define PIP_STEP        9U

void ui_frme_set_anim_cfg(uint8_t ui_anim_flags, uint8_t anim_speed) {
  g_ui_anim_flags = ui_anim_flags;
  g_anim_speed = (anim_speed <= ANIM_SPEED_SLOW) ? anim_speed : ANIM_SPEED_NORMAL;
  if (!anim_enabled(UI_ANIM_DIS_PIPS) && g_active_page < UI_PAGE_COUNT) {
    g_anim.pip_x_q8 = ASTRA_Q8((int32_t)(uint8_t)g_active_page * (int32_t)PIP_STEP);
    g_anim.pip_w_q8 = ASTRA_Q8(PIP_ACTIVE_W);
  }
  if (!anim_enabled(UI_ANIM_DIS_CHROME)) {
    g_anim.unfold_q8 = ASTRA_Q8(152);
    g_anim.ret_len_q8 = ASTRA_Q8(7);
  }
  if (!anim_enabled(UI_ANIM_DIS_SLIDE)) {
    g_anim.sub_y_q8 = 0;
    g_anim.sub_line_hw_q8 = 0;
  }
}

static void wave_ring_push(WaveRing_t *r, const WaveSample_t *s) {
  r->buf[r->head] = *s;
  r->head = (uint8_t)((r->head + 1U) % UI_WAVE_LEN);
  if (r->count < UI_WAVE_LEN) r->count++;
}

void ui_frme_wave_clear(void) {
  memset(&g_wave_fast, 0, sizeof(g_wave_fast));
  memset(&g_wave_slow, 0, sizeof(g_wave_slow));
  g_slow_div = 0U;
  g_wave_half_step = 0U;
  g_wave_has_scale = 0U;
  g_wave_force_full = 1U;
  g_wave_dirty = 1U;
}

void ui_frme_wave_set_half_step(uint8_t half_step) {
  uint8_t hs = half_step ? 1U : 0U;
  if (hs != g_wave_half_step) {
    g_wave_half_step = hs;
    g_wave_dirty = 1U;
  }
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
      .i_ma = abs_i,
      .p_mw = abs_p,
      .v_mv = snap->voltage_mv,
      .t_01c = snap->temp_01c,
  };
  wave_ring_push(&g_wave_fast, &s);
  g_slow_div++;
  if (g_slow_div >= 10U) {
    g_slow_div = 0U;
    wave_ring_push(&g_wave_slow, &s);
  }
  g_wave_half_step = 0U;
  g_wave_dirty = 1U;
}

static uint16_t blend_rgb565(uint16_t bg, uint16_t fg, uint8_t alpha) {
  uint32_t inv = 255U - alpha;
  uint32_t br = (bg >> 11U) & 0x1FU;
  uint32_t bgc = (bg >> 5U) & 0x3FU;
  uint32_t bb = bg & 0x1FU;
  uint32_t fr = (fg >> 11U) & 0x1FU;
  uint32_t fgc = (fg >> 5U) & 0x3FU;
  uint32_t fb = fg & 0x1FU;
  uint32_t r = (br * inv + fr * alpha + 127U) / 255U;
  uint32_t g = (bgc * inv + fgc * alpha + 127U) / 255U;
  uint32_t b = (bb * inv + fb * alpha + 127U) / 255U;
  return (uint16_t)((r << 11U) | (g << 5U) | b);
}

static uint16_t big_char_adv(char ch) {
  return (ch == '.') ? 9U : (uint16_t)(FONT_BIG_W + 1U);
}

static uint16_t big_str_width(const char *str) {
  uint16_t w = 0U;
  for (size_t i = 0U; str[i] != '\0'; i++) {
    w = (uint16_t)(w + big_char_adv(str[i]));
  }
  return w;
}

static void draw_big_str_right(uint16_t x, uint16_t y, uint16_t w_area,
                               const char *str, const char *prev,
                               bool force, uint16_t fg) {
  uint16_t total_w = big_str_width(str);
  uint16_t prev_w = (!force && prev) ? big_str_width(prev) : 0U;
  uint16_t sx = (w_area > total_w) ? (uint16_t)(x + w_area - total_w) : x;
  uint16_t prev_sx = (w_area > prev_w) ? (uint16_t)(x + w_area - prev_w) : x;
  bool layout_changed = force || (total_w != prev_w);

  if (force) {
    if (sx > x) st7789_fill_rect(x, y, (uint16_t)(sx - x), FONT_BIG_H, COLOR_BLACK);
  } else if (sx > prev_sx) {
    st7789_fill_rect(prev_sx, y, (uint16_t)(sx - prev_sx), FONT_BIG_H, COLOR_BLACK);
  }

  uint16_t cur_x = sx;
  size_t len = strlen(str);
  size_t plen = (!layout_changed && prev) ? strlen(prev) : 0U;
  for (size_t i = 0U; i < len && cur_x < (x + w_area); i++) {
    char ch = str[i];
    uint16_t adv = big_char_adv(ch);
    if (layout_changed || i >= plen || ch != prev[i]) {
      if (ch == '.') {
        st7789_fill_rect(cur_x, y, adv, FONT_BIG_H, COLOR_BLACK);
        st7789_fill_rect((uint16_t)(cur_x + 2U), (uint16_t)(y + 20U), 5U, 5U, fg);
      } else {
        const uint8_t *g = ui_font_big_glyph(ch);
        if (g) {
          st7789_draw_glyph_1bpp(cur_x, y, FONT_BIG_W, FONT_BIG_H, g, fg, COLOR_BLACK);
        } else {
          st7789_fill_rect(cur_x, y, FONT_BIG_W, FONT_BIG_H, COLOR_BLACK);
        }
        if (adv > FONT_BIG_W) {
          st7789_fill_rect((uint16_t)(cur_x + FONT_BIG_W), y,
                           (uint16_t)(adv - FONT_BIG_W), FONT_BIG_H, COLOR_BLACK);
        }
      }
    }
    cur_x = (uint16_t)(cur_x + adv);
  }
}

static uint16_t val_char_adv(char ch) {
  if (ch == '.' || ch == ':') return 5U;
  if (ch == ' ') return 4U;
  return FONT_VAL_W;
}

static uint16_t val_str_width(const char *str) {
  uint16_t w = 0U;
  for (size_t i = 0U; str[i] != '\0'; i++) {
    w = (uint16_t)(w + val_char_adv(str[i]));
  }
  return w;
}

static void draw_val_str_prop(uint16_t x, uint16_t y, const char *str,
                              uint16_t fg, uint16_t bg) {
  uint16_t cx = x;
  for (size_t i = 0U; str[i] != '\0'; i++) {
    char ch = str[i];
    uint16_t adv = val_char_adv(ch);
    if (ch == '.') {
      st7789_fill_rect(cx, y, adv, FONT_VAL_H, bg);
      st7789_fill_rect((uint16_t)(cx + 1U), (uint16_t)(y + 11U), 3U, 3U, fg);
    } else if (ch == ':') {
      st7789_fill_rect(cx, y, adv, FONT_VAL_H, bg);
      st7789_fill_rect((uint16_t)(cx + 1U), (uint16_t)(y + 4U), 3U, 3U, fg);
      st7789_fill_rect((uint16_t)(cx + 1U), (uint16_t)(y + 10U), 3U, 3U, fg);
    } else if (ch == ' ') {
      st7789_fill_rect(cx, y, adv, FONT_VAL_H, bg);
    } else {
      const uint8_t *g = ui_font_val_glyph(ch);
      if (g) {
        st7789_draw_glyph_1bpp(cx, y, FONT_VAL_W, FONT_VAL_H, g, fg, bg);
      } else {
        st7789_fill_rect(cx, y, FONT_VAL_W, FONT_VAL_H, bg);
      }
    }
    cx = (uint16_t)(cx + adv);
  }
}

static void draw_val_field_left(uint16_t x, uint16_t y, uint16_t w,
                                const char *str, uint16_t fg, uint16_t bg) {
  uint16_t tw = val_str_width(str);
  if (tw > w) tw = w;
  draw_val_str_prop(x, y, str, fg, bg);
  if (tw < w) {
    st7789_fill_rect((uint16_t)(x + tw), y, (uint16_t)(w - tw), FONT_VAL_H, bg);
  }
}

static void draw_val_centered_box(uint16_t rx, uint16_t ry, uint16_t rw, uint16_t rh,
                                  const char *str, uint16_t fg, uint16_t bg) {
  uint16_t tw = val_str_width(str);
  uint16_t sx = (rw > tw) ? (uint16_t)(rx + (rw - tw) / 2U) : rx;
  uint16_t sy = (rh > FONT_VAL_H) ? (uint16_t)(ry + (rh - FONT_VAL_H) / 2U) : ry;
  if (sx > rx) st7789_fill_rect(rx, sy, (uint16_t)(sx - rx), FONT_VAL_H, bg);
  draw_val_str_prop(sx, sy, str, fg, bg);
  if (sx + tw < rx + rw) {
    st7789_fill_rect((uint16_t)(sx + tw), sy, (uint16_t)(rx + rw - (sx + tw)), FONT_VAL_H, bg);
  }
}

static void to_ohm_display(const char *src, char *dst, size_t cap) {
  size_t len = strlen(src);
  if (len == 0U || cap < 2U) {
    if (cap > 0U) dst[0] = '\0';
    return;
  }
  if (len >= cap) len = cap - 1U;
  memcpy(dst, src, len);
  dst[len] = '\0';
  if (strcmp(dst, "OPEN") == 0) return;
  if (dst[len - 1U] == 'R') {
    dst[len - 1U] = UI_CH_OHM;
  } else if (dst[len - 1U] == 'k' && len + 1U < cap) {
    dst[len] = UI_CH_OHM;
    dst[len + 1U] = '\0';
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

static void draw_med_right(uint16_t x, uint16_t y, uint16_t w, const char *str,
                           uint16_t fg, uint16_t bg) {
  size_t len = strlen(str);
  uint16_t tw = (uint16_t)(len * FONT_MED_W);
  if (tw > w) tw = w;
  uint16_t sx = (uint16_t)(x + w - tw);
  if (sx > x) st7789_fill_rect(x, y, (uint16_t)(sx - x), FONT_MED_H, bg);
  size_t max_chars = (uint16_t)(w / FONT_MED_W);
  if (len > max_chars) len = max_chars;
  for (size_t i = 0U; i < len; i++) {
    st7789_draw_glyph_1bpp((uint16_t)(sx + i * FONT_MED_W), y,
                           FONT_MED_W, FONT_MED_H,
                           ui_font_med_glyph(str[i]), fg, bg);
  }
}

static uint16_t med_prop_width(const char *str) {
  uint16_t w = 0U;
  for (size_t i = 0U; str[i] != '\0'; i++) {
    w = (uint16_t)(w + ((str[i] == '.') ? 4U : FONT_MED_W));
  }
  return w;
}

static void draw_med_prop_right(uint16_t x, uint16_t y, uint16_t w, const char *str,
                                uint16_t fg, uint16_t bg) {
  uint16_t tw = med_prop_width(str);
  if (tw > w) tw = w;
  uint16_t sx = (uint16_t)(x + w - tw);
  if (sx > x) st7789_fill_rect(x, y, (uint16_t)(sx - x), FONT_MED_H, bg);
  uint16_t cx = sx;
  for (size_t i = 0U; str[i] != '\0' && cx < (x + w); i++) {
    char ch = str[i];
    if (ch == '.') {
      st7789_fill_rect(cx, y, 4U, FONT_MED_H, bg);
      st7789_fill_rect((uint16_t)(cx + 1U), (uint16_t)(y + 10U), 2U, 2U, fg);
      cx = (uint16_t)(cx + 4U);
    } else {
      st7789_draw_glyph_1bpp(cx, y, FONT_MED_W, FONT_MED_H,
                             ui_font_med_glyph(ch), fg, bg);
      cx = (uint16_t)(cx + FONT_MED_W);
    }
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

static void draw_page_pips_at(uint16_t x, uint16_t y, int16_t pill_x, int16_t pill_w) {
  if (pill_x < 0) pill_x = 0;
  if (pill_w < (int16_t)PIP_DOT_W) pill_w = (int16_t)PIP_DOT_W;
  if (pill_x + pill_w > (int16_t)PIP_TRACK_W) {
    pill_w = (int16_t)((int16_t)PIP_TRACK_W - pill_x);
  }
  st7789_fill_rect(x, y, PIP_TRACK_W, 4U, COLOR_BLACK);
  for (uint8_t i = 0U; i < UI_PAGE_COUNT; i++) {
    int16_t dx = (int16_t)(i * PIP_STEP + 3U);
    st7789_fill_rect((uint16_t)(x + dx), (uint16_t)(y + 1U), PIP_DOT_W, 2U, COLOR_MUTED_GRAY);
  }
  st7789_fill_rect((uint16_t)(x + pill_x), y, (uint16_t)pill_w, 4U, COLOR_CYAN);
}

static void get_page_pip_origin(UiPage_t page, uint16_t *ox, uint16_t *oy) {
  if (page == UI_PAGE_MAIN) {
    *ox = 22U;
    *oy = 160U;
  } else {
    *ox = 8U;
    *oy = 159U;
  }
}

static void draw_page_pips_anim_step(UiPage_t active) {
  int32_t trg_x = ASTRA_Q8((int32_t)(uint8_t)active * (int32_t)PIP_STEP);
  int32_t dist = astra_abs_i32(trg_x - g_anim.pip_x_q8);
  int32_t stretch = dist / 4;
  if (stretch > ASTRA_Q8(8)) stretch = ASTRA_Q8(8);
  int32_t trg_w = ASTRA_Q8((int32_t)PIP_ACTIVE_W) + stretch;

  if (!anim_enabled(UI_ANIM_DIS_PIPS)) {
    g_anim.pip_x_q8 = trg_x;
    g_anim.pip_w_q8 = ASTRA_Q8((int32_t)PIP_ACTIVE_W);
  } else {
    (void)astra_ease_step(&g_anim.pip_x_q8, trg_x, anim_gain(ASTRA_GAIN_FAST));
    (void)astra_ease_step(&g_anim.pip_w_q8, trg_w, anim_gain(ASTRA_GAIN_FAST));
  }

  int16_t px = (int16_t)astra_round_q8(g_anim.pip_x_q8);
  int16_t pw = (int16_t)astra_round_q8(g_anim.pip_w_q8);
  if (px != g_anim.pip_prev_x || pw != g_anim.pip_prev_w) {
    uint16_t ox = 8U, oy = 159U;
    get_page_pip_origin(active, &ox, &oy);
    draw_page_pips_at(ox, oy, px, pw);
    g_anim.pip_prev_x = px;
    g_anim.pip_prev_w = pw;
  }
}

/* Fast Astra-inspired 2-pass dithered shutter exit wipe */
static void astra_exit_wipe(void) {
  for (uint16_t y = 0U; y < LCD_HEIGHT; y += 6U) {
    st7789_fill_rect(0U, y, LCD_WIDTH, 2U, COLOR_BLACK);
  }
  for (uint16_t y = 2U; y < LCD_HEIGHT; y += 6U) {
    st7789_fill_rect(0U, y, LCD_WIDTH, 2U, COLOR_BLACK);
  }
}

/* Draw expanding center divider line (Astra tileBar unfold) */
static void draw_center_divider_step(uint16_t y, uint16_t col) {
  if (!anim_enabled(UI_ANIM_DIS_CHROME)) {
    g_anim.unfold_q8 = ASTRA_Q8(152);
  } else {
    (void)astra_ease_step(&g_anim.unfold_q8, ASTRA_Q8(152), anim_gain(ASTRA_GAIN_FAST));
  }
  int16_t hw = (int16_t)astra_round_q8(g_anim.unfold_q8);
  if (hw < 0) hw = 0;
  if (hw > 152) hw = 152;
  if (hw != g_anim.unfold_prev_hw) {
    st7789_fill_rect((uint16_t)(160 - hw), y, (uint16_t)(hw * 2), 1U, col);
    g_anim.unfold_prev_hw = hw;
  }
}

/* Draw crisp Astra corner brackets around a rectangle (Tile selector motif) */
static void draw_corner_brackets(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                 uint8_t len, uint16_t col) {
  if (len == 0U) return;
  /* Top-left */
  st7789_fill_rect(x, y, len, 1U, col);
  st7789_fill_rect(x, y, 1U, len, col);
  /* Top-right */
  st7789_fill_rect((uint16_t)(x + w - len), y, len, 1U, col);
  st7789_fill_rect((uint16_t)(x + w - 1U), y, 1U, len, col);
  /* Bottom-left */
  st7789_fill_rect(x, (uint16_t)(y + h - 1U), len, 1U, col);
  st7789_fill_rect(x, (uint16_t)(y + h - len), 1U, len, col);
  /* Bottom-right */
  st7789_fill_rect((uint16_t)(x + w - len), (uint16_t)(y + h - 1U), len, 1U, col);
  st7789_fill_rect((uint16_t)(x + w - 1U), (uint16_t)(y + h - len), 1U, len, col);
}

/* Draw floating Astra popInfo() toast pill clipped to y >= 0 */
static void draw_toast_pill(uint16_t x, int16_t y, uint16_t w, uint16_t h,
                            uint16_t border, const char *txt) {
  int16_t vis_y0 = (y < 0) ? 0 : y;
  int16_t vis_y1 = (int16_t)(y + h);
  if (vis_y1 > (int16_t)LCD_HEIGHT) vis_y1 = (int16_t)LCD_HEIGHT;
  if (vis_y0 >= vis_y1) return;

  /* 2px black cutout halo around pill (Astra launcher.cpp:36-37) */
  uint16_t hx = (x >= 2U) ? (uint16_t)(x - 2U) : 0U;
  uint16_t hw = (uint16_t)(w + 4U);
  if (hx + hw > LCD_WIDTH) hw = (uint16_t)(LCD_WIDTH - hx);
  st7789_fill_rect(hx, (uint16_t)vis_y0, hw, (uint16_t)(vis_y1 - vis_y0), COLOR_BLACK);

  if (y >= 0) {
    st7789_draw_round_rect(x, (uint16_t)y, w, h, 5U, border, COLOR_NAVY_FILL);
  } else {
    /* Partially slid from top edge: crisp flat clipped box with side & bottom borders */
    st7789_fill_rect(x, (uint16_t)vis_y0, w, (uint16_t)(vis_y1 - vis_y0), COLOR_NAVY_FILL);
    st7789_fill_rect(x, (uint16_t)vis_y0, 2U, (uint16_t)(vis_y1 - vis_y0), border);
    st7789_fill_rect((uint16_t)(x + w - 2U), (uint16_t)vis_y0, 2U, (uint16_t)(vis_y1 - vis_y0), border);
    if (vis_y1 >= 2) {
      st7789_fill_rect(x, (uint16_t)(vis_y1 - 2), w, 2U, border);
    }
  }

  /* Centered clipped text inside pill */
  size_t len = strlen(txt);
  uint16_t tw = (uint16_t)(len * FONT_MED_W);
  uint16_t tx = (w > tw) ? (uint16_t)(x + (w - tw) / 2U) : x;
  int16_t ty = (int16_t)(y + (int16_t)(h - FONT_MED_H) / 2);
  for (size_t i = 0U; i < len; i++) {
    st7789_draw_glyph_1bpp_hl((uint16_t)(tx + i * FONT_MED_W), ty,
                              FONT_MED_W, FONT_MED_H,
                              ui_font_med_glyph(txt[i]),
                              border, COLOR_NAVY_FILL,
                              border, COLOR_NAVY_FILL,
                              0, 0, vis_y0, vis_y1);
  }
}

static void restore_area_under_toast(UiPage_t page) {
  /* Clear top halo zone cleanly and invalidate only the narrow header/top strip */
  uint16_t hx = (g_anim.toast_x >= 2U) ? (uint16_t)(g_anim.toast_x - 2U) : 0U;
  uint16_t hw = (uint16_t)(g_anim.toast_w + 4U);
  if (hx + hw > LCD_WIDTH) hw = (uint16_t)(LCD_WIDTH - hx);
  st7789_fill_rect(hx, 0U, hw, (uint16_t)(TOAST_Y_SHOWN + TOAST_H + 2U), COLOR_BLACK);

  if (page == UI_PAGE_MAIN) {
    /* Force redraw of U/V big digits strip */
    g_has_prev = false;
  } else if (page == UI_PAGE_STATS) {
    g_prev_stats_uptime[0] = '\0';
  } else if (page == UI_PAGE_WAVE) {
    g_prev_wave_live[0] = '\0';
    g_prev_wave_ch = 0xFFU;
  } else if (page == UI_PAGE_SET) {
    g_prev_set_toast = !g_prev_set_toast;
  }
}

static void toast_sync_and_step(const UiState_t *st, UiPage_t page, bool force_draw) {
  bool want_on = (st && st->toast_ticks > 0U && st->toast_text != NULL);

  if (want_on) {
    if (!g_anim.toast_visible || strcmp(g_anim.toast_buf, st->toast_text) != 0) {
      /* New toast: launch from offscreen above top edge */
      (void)snprintf(g_anim.toast_buf, sizeof(g_anim.toast_buf), "%s", st->toast_text);
      g_anim.toast_col = st->toast_color;
      uint16_t tw = (uint16_t)(strlen(g_anim.toast_buf) * FONT_MED_W + 24U);
      if (tw < 66U) tw = 66U;
      if (tw > 140U) tw = 140U;
      g_anim.toast_w = tw;
      g_anim.toast_x = (uint16_t)((LCD_WIDTH - tw) / 2U);
      if (!g_anim.toast_visible) {
        g_anim.toast_y_q8 = ASTRA_Q8(TOAST_Y_HIDDEN);
        g_anim.toast_prev_y = TOAST_Y_HIDDEN;
      }
      g_anim.toast_visible = true;
      g_anim.toast_closing = false;
    }
  } else if (g_anim.toast_visible && !g_anim.toast_closing) {
    g_anim.toast_closing = true;
  }

  if (!g_anim.toast_visible) return;

  int32_t trg = g_anim.toast_closing ? ASTRA_Q8(TOAST_Y_HIDDEN) : ASTRA_Q8(TOAST_Y_SHOWN);
  bool moved;
  if (!anim_enabled(UI_ANIM_DIS_TOAST)) {
    moved = (g_anim.toast_y_q8 != trg);
    g_anim.toast_y_q8 = trg;
  } else {
    moved = astra_ease_step(&g_anim.toast_y_q8, trg, anim_gain(ASTRA_GAIN_FAST));
  }
  int16_t cur_y = (int16_t)astra_round_q8(g_anim.toast_y_q8);

  if (moved || force_draw) {
    int16_t old_y = g_anim.toast_prev_y;
    uint16_t hx = (g_anim.toast_x >= 2U) ? (uint16_t)(g_anim.toast_x - 2U) : 0U;
    uint16_t hw = (uint16_t)(g_anim.toast_w + 4U);
    if (hx + hw > LCD_WIDTH) hw = (uint16_t)(LCD_WIDTH - hx);

    /* Clear strip vacated above or below the pill */
    if (old_y < cur_y) {
      int16_t cy0 = (old_y < 0) ? 0 : old_y;
      int16_t cy1 = (cur_y < 0) ? 0 : cur_y;
      if (cy1 > cy0) st7789_fill_rect(hx, (uint16_t)cy0, hw, (uint16_t)(cy1 - cy0), COLOR_BLACK);
    } else if (cur_y < old_y) {
      int16_t cy0 = (int16_t)(cur_y + TOAST_H);
      int16_t cy1 = (int16_t)(old_y + TOAST_H);
      if (cy0 < 0) cy0 = 0;
      if (cy1 > (int16_t)LCD_HEIGHT) cy1 = (int16_t)LCD_HEIGHT;
      if (cy1 > cy0) st7789_fill_rect(hx, (uint16_t)cy0, hw, (uint16_t)(cy1 - cy0), COLOR_BLACK);
    }

    if (cur_y <= TOAST_Y_HIDDEN + 1 && g_anim.toast_closing) {
      g_anim.toast_visible = false;
      g_anim.toast_closing = false;
      g_anim.toast_prev_y = TOAST_Y_HIDDEN;
      restore_area_under_toast(page);
    } else {
      draw_toast_pill(g_anim.toast_x, cur_y, g_anim.toast_w, TOAST_H,
                      g_anim.toast_col, g_anim.toast_buf);
      g_anim.toast_prev_y = cur_y;
    }
  }
}

static void draw_tile_text(uint16_t ry, const char *str, uint16_t fg) {
  st7789_fill_rect(256U, (uint16_t)(ry + 5U), 52U, 24U, COLOR_TILE_FILL);
  if (str && str[0] != '\0') {
    draw_cap_centered(252U, ry, 60U, 34U, str, fg, COLOR_TILE_FILL);
  }
}

static void draw_header_state_pill_cached(const char *txt, uint16_t col) {
  if (strcmp(txt, g_prev_hdr_badge) == 0 && col == g_prev_hdr_badge_col) {
    return;
  }
  st7789_draw_round_rect(252U, 4U, 60U, 20U, 5U, col, COLOR_NAVY_FILL);
  draw_med_centered(252U, 4U, 60U, 20U, txt, col, COLOR_NAVY_FILL);
  (void)snprintf(g_prev_hdr_badge, sizeof(g_prev_hdr_badge), "%s", txt);
  g_prev_hdr_badge_col = col;
}

static void get_effective_badge(const MeterSnapshot_t *snap, const UiRenderModel_t *cur,
                                const UiState_t *st, const char **out_txt, uint16_t *out_col) {
  if (st && st->toast_ticks > 0U && st->toast_text) {
    *out_txt = st->toast_text;
    *out_col = st->toast_color;
  } else if (st && st->hold_active) {
    *out_txt = "HOLD";
    *out_col = COLOR_AMBER;
  } else if (snap && snap->ui_state == METER_STATE_ERR) {
    *out_txt = "ERR";
    *out_col = COLOR_RED;
  } else if (snap && snap->badge_code == METER_BADGE_OT) {
    *out_txt = "OT";
    *out_col = COLOR_ORANGE;
  } else if (snap && snap->badge_code == METER_BADGE_OC) {
    *out_txt = "OC";
    *out_col = COLOR_YELLOW;
  } else if (snap && snap->badge_code == METER_BADGE_OV) {
    *out_txt = "OV";
    *out_col = COLOR_YELLOW;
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
  g_prev_hdr_badge[0] = '\0';
  g_prev_hdr_badge_col = 0U;
  g_prev_stats_uptime[0] = '\0';
  memset(g_prev_stats_cards, 0, sizeof(g_prev_stats_cards));
  g_prev_stats_summary[0] = '\0';
  g_prev_stats_tcol = 0U;
  g_wave_dirty = 1U;
  g_wave_force_full = 1U;
  g_wave_has_scale = 0U;
  g_prev_wave_ch = 0xFFU;
  g_prev_wave_live[0] = '\0';
  g_prev_wave_ymax[0] = '\0';
  g_prev_wave_ymid[0] = '\0';
  g_prev_wave_ymin[0] = '\0';
  g_prev_set_item = 0xFFU;
  g_prev_set_toast_txt = NULL;
  memset(&g_anim, 0, sizeof(g_anim));
  g_anim.prev_main_sub = 0xFFU;
  g_anim.toast_y_q8 = ASTRA_Q8(TOAST_Y_HIDDEN);
  g_anim.toast_prev_y = TOAST_Y_HIDDEN;
  g_anim.vp_prev_px = -1;
  g_anim.set_hl_prev_y = -1;
  g_anim.set_scr_prev_x = -1;
  g_anim.set_scr_prev_h = -1;
  g_anim.set_bl_prev_px = -1;
  g_anim.unfold_prev_hw = -1;
  g_anim.ret_prev_len = -1;
}

void ui_frme_init(void) {
  ui_frme_invalidate();
  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);
}

/* ==================== PAGE 0: MAIN ==================== */

static void draw_main_chrome(void) {
  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);

  st7789_draw_round_rect(8U, 5U, 66U, 34U, 7U, COLOR_ORANGE, COLOR_NAVY_FILL);
  draw_cap_centered(8U, 5U, 66U, 34U, "U/V", COLOR_WHITE, COLOR_NAVY_FILL);

  st7789_draw_round_rect(8U, 44U, 66U, 34U, 7U, COLOR_GREEN, COLOR_NAVY_FILL);
  draw_cap_centered(8U, 44U, 66U, 34U, "I/A", COLOR_WHITE, COLOR_NAVY_FILL);

  st7789_draw_round_rect(8U, 83U, 66U, 34U, 7U, COLOR_BLUE, COLOR_NAVY_FILL);
  draw_cap_centered(8U, 83U, 66U, 34U, "P/W", COLOR_WHITE, COLOR_NAVY_FILL);

  st7789_draw_round_rect(252U, 5U, 60U, 34U, 7U, COLOR_TILE_EDGE, COLOR_TILE_FILL);
  st7789_draw_round_rect(252U, 44U, 60U, 34U, 7U, COLOR_TILE_EDGE, COLOR_TILE_FILL);
  st7789_draw_round_rect(252U, 83U, 60U, 34U, 7U, COLOR_TILE_EDGE, COLOR_TILE_FILL);

  /* Divider starts from center and unfolds outward via animation tick */
  if (anim_enabled(UI_ANIM_DIS_CHROME)) {
    g_anim.unfold_q8 = 0;
    g_anim.unfold_prev_hw = 0;
    g_anim.ret_len_q8 = ASTRA_Q8(0);
    g_anim.ret_prev_len = 0;
  } else {
    g_anim.unfold_q8 = ASTRA_Q8(152);
    g_anim.unfold_prev_hw = 152;
    g_anim.ret_len_q8 = ASTRA_Q8(7);
    g_anim.ret_prev_len = 7;
    st7789_fill_rect(8U, 130U, 304U, 1U, COLOR_TILE_EDGE);
    draw_corner_brackets(249U, 2U, 66U, 118U, 7U, COLOR_CYAN);
  }
  st7789_fill_rect(78U, 135U, 1U, 30U, COLOR_TILE_EDGE);
  st7789_fill_rect(198U, 135U, 1U, 30U, COLOR_TILE_EDGE);
  st7789_fill_rect(250U, 135U, 1U, 30U, COLOR_TILE_EDGE);

  /* Initialize VP track empty so eased fill glides smoothly on entry */
  st7789_fill_rect(8U, 122U, 304U, 4U, COLOR_GRID_DARK);
  g_anim.vp_prev_px = 0;
  g_anim.vp_prev_col = 0U;
  g_anim.sub_y_q8 = 0;
  g_anim.sub_prev_y = 0;
  g_anim.sub_line_hw_q8 = 0;
  g_anim.sub_prev_hw = 0;
  g_anim.prev_main_sub = 0xFFU;

  draw_page_pips_at(22U, 160U, (int16_t)astra_round_q8(g_anim.pip_x_q8),
                    (int16_t)astra_round_q8(g_anim.pip_w_q8));
  g_anim.pip_prev_x = (int16_t)astra_round_q8(g_anim.pip_x_q8);
  g_anim.pip_prev_w = (int16_t)astra_round_q8(g_anim.pip_w_q8);
  g_has_prev = false;
  g_prev_vp = 0xFFU;
  g_prev_mid[0] = '\0';
  g_prev_badge[0] = '\0';
  g_prev_badge_col = 0U;
}

static void draw_main_vp_bar_anim(uint8_t vp_pct, bool force) {
  int32_t trg_px = ASTRA_Q8((int32_t)(((uint32_t)304U * (uint32_t)vp_pct) / 100U));
  if (!anim_enabled(UI_ANIM_DIS_BARS) || (force && g_anim.vp_prev_px < 0)) {
    g_anim.vp_px_q8 = trg_px;
  } else {
    (void)astra_ease_step(&g_anim.vp_px_q8, trg_px, anim_gain(ASTRA_GAIN_BAR));
  }
  int16_t cur_px = (int16_t)astra_round_q8(g_anim.vp_px_q8);
  if (cur_px < 0) cur_px = 0;
  if (cur_px > 304) cur_px = 304;

  uint16_t bar_col = (vp_pct >= 80U) ? COLOR_GREEN :
                     (vp_pct >= 30U) ? COLOR_CYAN : COLOR_ORANGE;
  bool moving = (g_anim.vp_px_q8 != trg_px);

  if (force || bar_col != g_anim.vp_prev_col || g_anim.vp_prev_px < 0) {
    if (cur_px > 0) st7789_fill_rect(8U, 122U, (uint16_t)cur_px, 4U, bar_col);
    if (cur_px < 304) st7789_fill_rect((uint16_t)(8U + cur_px), 122U, (uint16_t)(304 - cur_px), 4U, COLOR_GRID_DARK);
  } else if (cur_px != g_anim.vp_prev_px) {
    /* Differential blit: only redraw the changed bar slice */
    if (cur_px > g_anim.vp_prev_px) {
      int16_t sx = (g_anim.vp_prev_px >= 2) ? (int16_t)(g_anim.vp_prev_px - 2) : 0;
      st7789_fill_rect((uint16_t)(8U + sx), 122U, (uint16_t)(cur_px - sx), 4U, bar_col);
    } else {
      st7789_fill_rect((uint16_t)(8U + cur_px), 122U, (uint16_t)(g_anim.vp_prev_px - cur_px), 4U, COLOR_GRID_DARK);
    }
  } else if (!moving && g_anim.vp_prev_px >= 2) {
    /* Ensure spark tip is cleared once settled */
    st7789_fill_rect((uint16_t)(8U + cur_px - 2), 122U, 2U, 4U, bar_col);
  }

  /* Crisp Astra spark tip while bar is actively gliding */
  if (moving && cur_px >= 2) {
    st7789_fill_rect((uint16_t)(8U + cur_px - 2), 122U, 2U, 4U, COLOR_WHITE);
  }

  g_anim.vp_prev_px = cur_px;
  g_anim.vp_prev_col = bar_col;
}

static void draw_main_mid_clipped(const char *mid, uint16_t col, int16_t y_off, int16_t line_hw) {
  const uint16_t x0 = 82U;
  const uint16_t w = 112U;
  const int16_t clip_y0 = 136;
  const int16_t clip_y1 = 165;
  int16_t ty = (int16_t)(143 + y_off);

  /* Clear strip above and below the drawn glyphs inside clip window */
  if (ty > clip_y0) {
    int16_t h_top = (ty > clip_y1) ? (int16_t)(clip_y1 - clip_y0) : (int16_t)(ty - clip_y0);
    st7789_fill_rect(x0, (uint16_t)clip_y0, w, (uint16_t)h_top, COLOR_BLACK);
  }
  int16_t bot = (int16_t)(ty + FONT_MED_H);
  if (bot < clip_y1) {
    int16_t by0 = (bot < clip_y0) ? clip_y0 : bot;
    st7789_fill_rect(x0, (uint16_t)by0, w, (uint16_t)(clip_y1 - by0), COLOR_BLACK);
  }

  size_t len = strlen(mid);
  uint16_t max_chars = (uint16_t)(w / FONT_MED_W);
  if (len > max_chars) len = max_chars;
  for (size_t i = 0U; i < len; i++) {
    st7789_draw_glyph_1bpp_hl((uint16_t)(x0 + i * FONT_MED_W), ty,
                              FONT_MED_W, FONT_MED_H,
                              ui_font_med_glyph(mid[i]),
                              col, COLOR_BLACK, col, COLOR_BLACK,
                              0, 0, clip_y0, clip_y1);
  }
  uint16_t drawn = (uint16_t)(len * FONT_MED_W);
  if (drawn < w) {
    int16_t ry0 = (ty < clip_y0) ? clip_y0 : ty;
    int16_t ry1 = (bot > clip_y1) ? clip_y1 : bot;
    if (ry1 > ry0) {
      st7789_fill_rect((uint16_t)(x0 + drawn), (uint16_t)ry0,
                       (uint16_t)(w - drawn), (uint16_t)(ry1 - ry0), COLOR_BLACK);
    }
  }
  /* Subtle Astra expanding accent underline under mid readout */
  if (line_hw > 0) {
    if (line_hw > 48) line_hw = 48;
    st7789_fill_rect((uint16_t)(138 - line_hw), 161U, (uint16_t)(line_hw * 2), 1U, col);
  }
}

static void render_main_page(const MeterSnapshot_t *snap, const DeviceConfig_t *cfg,
                             const UiState_t *st, bool usb_connected) {
  bool log_active = st->flash_ok && !st->log_paused;
  UiRenderModel_t cur;
  ui_format_model(snap, cfg->otp_01c, usb_connected, log_active, &cur);

  /* Logger fault/pause override on tile 3 */
  if (!st->flash_ok) {
    cur.tile3 = "NOFL";
    cur.tile3_color = COLOR_RED;
  } else if (st->log_paused) {
    cur.tile3 = "STOP";
    cur.tile3_color = COLOR_AMBER;
  }

  uint16_t u_col = (snap->status_flags & METER_FLAG_OV) ? COLOR_YELLOW : COLOR_WHITE;
  uint16_t i_col = snap->is_null ? COLOR_MUTED_GRAY :
                   (snap->status_flags & METER_FLAG_OC) ? COLOR_YELLOW :
                   (snap->dir == METER_DIR_REV ? COLOR_ORANGE : COLOR_WHITE);
  uint16_t p_col = (snap->ui_state == METER_STATE_ERR) ? COLOR_RED :
                   snap->is_null ? COLOR_MUTED_GRAY : COLOR_WHITE;

  bool u_redrawn = (!g_has_prev || strcmp(cur.u_str, g_prev.u_str) != 0 || u_col != g_prev_u_col);
  if (u_redrawn) {
    draw_big_str_right(80U, 8U, 162U, cur.u_str, g_prev.u_str,
                       !g_has_prev || u_col != g_prev_u_col, u_col);
    g_prev_u_col = u_col;
  }
  if (!g_has_prev || strcmp(cur.i_str, g_prev.i_str) != 0 || i_col != g_prev_i_col) {
    draw_big_str_right(80U, 47U, 162U, cur.i_str, g_prev.i_str,
                       !g_has_prev || i_col != g_prev_i_col, i_col);
    g_prev_i_col = i_col;
  }
  if (!g_has_prev || strcmp(cur.p_str, g_prev.p_str) != 0 || p_col != g_prev_p_col) {
    draw_big_str_right(80U, 86U, 162U, cur.p_str, g_prev.p_str,
                       !g_has_prev || p_col != g_prev_p_col, p_col);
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

  /* Smooth Astra-eased VP progress bar */
  if (snap->vp_pct != g_prev_vp) {
    g_prev_vp = snap->vp_pct;
  }
  draw_main_vp_bar_anim(snap->vp_pct, !g_has_prev);

  if (!g_has_prev || strcmp(cur.vp_str, g_prev.vp_str) != 0) {
    draw_med_field(8U, 138U, 66U, cur.vp_str, COLOR_WHITE, COLOR_BLACK);
  }

  /* Middle bottom cell: cycles Energy -> Peak -> Load/Vmin via KEY2 short */
  char mid[24];
  uint16_t mid_col = COLOR_DIM_GRAY;
  if (st->main_sub == UI_MAIN_SUB_ENERGY) {
    memcpy(mid, cur.energy_str, sizeof(cur.energy_str));
  } else if (st->main_sub == UI_MAIN_SUB_PEAK) {
    uint32_t p_w = snap->p_max_mw / 1000U;
    uint32_t i_w = snap->i_max_ma / 1000U;
    uint32_t i_d = (snap->i_max_ma % 1000U) / 100U;
    if (p_w >= 1000U) {
      (void)snprintf(mid, sizeof(mid), "PK%lu.%luk %lu.%luA",
                     (unsigned long)(p_w / 1000U), (unsigned long)((p_w % 1000U) / 100U),
                     (unsigned long)i_w, (unsigned long)i_d);
    } else {
      (void)snprintf(mid, sizeof(mid), "PK%luW %lu.%luA",
                     (unsigned long)p_w, (unsigned long)i_w, (unsigned long)i_d);
    }
    mid_col = COLOR_CYAN;
  } else {
    char r_ascii[12], r_disp[12];
    ui_fmt_resistance(snap->r_load_mohm, snap->is_null, r_ascii);
    to_ohm_display(r_ascii, r_disp, sizeof(r_disp));
    uint32_t vm_w = snap->v_min_mv / 1000U;
    uint32_t vm_d = (snap->v_min_mv % 1000U) / 100U;
    (void)snprintf(mid, sizeof(mid), "%s %lu.%luV",
                   r_disp, (unsigned long)vm_w, (unsigned long)vm_d);
    mid_col = COLOR_ORANGE;
  }
  bool sub_changed = (g_anim.prev_main_sub != (uint8_t)st->main_sub);
  if (sub_changed) {
    bool is_init = (g_anim.prev_main_sub == 0xFFU);
    g_anim.prev_main_sub = (uint8_t)st->main_sub;
    if (!is_init && anim_enabled(UI_ANIM_DIS_SLIDE)) {
      /* Astra Tile text slide-up + expanding accent underline */
      g_anim.sub_y_q8 = ASTRA_Q8(16);
      g_anim.sub_prev_y = 16;
      g_anim.sub_line_hw_q8 = ASTRA_Q8(40);
      g_anim.sub_prev_hw = 40;
    }
  }
  if (!g_has_prev || strcmp(mid, g_prev_mid) != 0 || sub_changed) {
    int16_t sy = (int16_t)astra_round_q8(g_anim.sub_y_q8);
    int16_t shw = (int16_t)astra_round_q8(g_anim.sub_line_hw_q8);
    draw_main_mid_clipped(mid, mid_col, sy, shw);
    memcpy(g_prev_mid, mid, sizeof(mid));
  }

  /* Temperature readout */
  if (!g_has_prev || strcmp(cur.temp_str, g_prev.temp_str) != 0 || cur.temp_color != g_prev.temp_color) {
    char t_disp[10];
    (void)snprintf(t_disp, sizeof(t_disp), "%s%cC", cur.temp_str, UI_CH_DEG);
    draw_val_centered_box(200U, 138U, 49U, 24U, t_disp, cur.temp_color, COLOR_BLACK);
  }

  /* Status / protection pill (RUN / HOLD / OV / OC / OT / ERR) */
  const char *b_txt = NULL;
  uint16_t b_col = 0U;
  /* Keep corner badge showing device state while floating toast handles transient feedback */
  if (st && st->hold_active) {
    b_txt = "HOLD";
    b_col = COLOR_AMBER;
  } else if (snap->ui_state == METER_STATE_ERR) {
    b_txt = "ERR";
    b_col = COLOR_RED;
  } else if (snap->badge_code == METER_BADGE_OT) {
    b_txt = "OT";
    b_col = COLOR_ORANGE;
  } else if (snap->badge_code == METER_BADGE_OC) {
    b_txt = "OC";
    b_col = COLOR_YELLOW;
  } else if (snap->badge_code == METER_BADGE_OV) {
    b_txt = "OV";
    b_col = COLOR_YELLOW;
  } else {
    b_txt = cur.state_str;
    b_col = cur.state_color;
  }
  if (!g_has_prev || strcmp(b_txt, g_prev_badge) != 0 || b_col != g_prev_badge_col) {
    st7789_draw_round_rect(254U, 137U, 58U, 26U, 6U, b_col, COLOR_NAVY_FILL);
    draw_cap_centered(254U, 137U, 58U, 26U, b_txt, b_col, COLOR_NAVY_FILL);
    (void)snprintf(g_prev_badge, sizeof(g_prev_badge), "%s", b_txt);
    g_prev_badge_col = b_col;
  }

  toast_sync_and_step(st, UI_PAGE_MAIN, u_redrawn && g_anim.toast_visible);

  g_prev = cur;
  g_has_prev = true;
}

/* ==================== PAGE 1: STATS ==================== */

static void draw_stat_card_chrome(uint16_t x, uint16_t y, const char *label, uint16_t accent) {
  st7789_draw_round_rect(x, y, 98U, 41U, 6U, accent, COLOR_CARD_FILL);
  draw_med_str((uint16_t)(x + 8U), (uint16_t)(y + 4U), label, accent, COLOR_CARD_FILL);
}

static void update_stat_card_val(uint8_t idx, uint16_t x, uint16_t y, const char *val) {
  if (strcmp(val, g_prev_stats_cards[idx]) == 0) return;
  draw_val_field_left((uint16_t)(x + 8U), (uint16_t)(y + 20U), 84U, val, COLOR_WHITE, COLOR_CARD_FILL);
  (void)snprintf(g_prev_stats_cards[idx], sizeof(g_prev_stats_cards[idx]), "%s", val);
}

static void draw_stats_chrome(void) {
  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);
  st7789_draw_round_rect(8U, 4U, 58U, 20U, 5U, COLOR_CYAN, COLOR_NAVY_FILL);
  draw_med_centered(8U, 4U, 58U, 20U, "STATS", COLOR_CYAN, COLOR_NAVY_FILL);
  if (anim_enabled(UI_ANIM_DIS_CHROME)) {
    g_anim.unfold_q8 = 0;
    g_anim.unfold_prev_hw = 0;
    g_anim.ret_len_q8 = 0;
    g_anim.ret_prev_len = 0;
  } else {
    g_anim.unfold_q8 = ASTRA_Q8(152);
    g_anim.unfold_prev_hw = 152;
    g_anim.ret_len_q8 = ASTRA_Q8(7);
    g_anim.ret_prev_len = 7;
    st7789_fill_rect(8U, 27U, 304U, 1U, COLOR_TILE_EDGE);
    draw_corner_brackets(6U, 29U, 308U, 91U, 7U, COLOR_CYAN);
  }

  draw_stat_card_chrome(8U, 31U, "V MAX", COLOR_ORANGE);
  draw_stat_card_chrome(111U, 31U, "I MAX", COLOR_GREEN);
  draw_stat_card_chrome(214U, 31U, "P MAX", COLOR_BLUE);
  draw_stat_card_chrome(8U, 77U, "V MIN", COLOR_ORANGE_DIM);
  draw_stat_card_chrome(111U, 77U, "P AVG", COLOR_CYAN);
  draw_stat_card_chrome(214U, 77U, "R LOAD", COLOR_PURPLE);

  st7789_draw_round_rect(8U, 123U, 304U, 25U, 5U, COLOR_TILE_EDGE, COLOR_NAVY_FILL);

  draw_page_pips_at(8U, 159U, (int16_t)astra_round_q8(g_anim.pip_x_q8),
                    (int16_t)astra_round_q8(g_anim.pip_w_q8));
  g_anim.pip_prev_x = (int16_t)astra_round_q8(g_anim.pip_x_q8);
  g_anim.pip_prev_w = (int16_t)astra_round_q8(g_anim.pip_w_q8);
  draw_med_right(96U, 153U, 216U, "K1:PAGE  K1L:HOLD  K2L:RST", COLOR_MUTED_GRAY, COLOR_BLACK);

  g_prev_hdr_badge[0] = '\0';
  g_prev_hdr_badge_col = 0U;
  g_prev_stats_uptime[0] = '\0';
  memset(g_prev_stats_cards, 0, sizeof(g_prev_stats_cards));
  g_prev_stats_summary[0] = '\0';
  g_prev_stats_tcol = 0U;
}

static void render_stats_page(const MeterSnapshot_t *snap, const DeviceConfig_t *cfg,
                              const UiState_t *st, bool usb_connected) {
  UiRenderModel_t cur;
  ui_format_model(snap, cfg->otp_01c, usb_connected, st->flash_ok && !st->log_paused, &cur);

  char buf[16], t_str[12], up_disp[20];
  ui_fmt_uptime(snap->session_s, t_str);
  (void)snprintf(up_disp, sizeof(up_disp), "TIME %s", t_str);
  bool stats_hdr_redrawn = false;
  if (strcmp(up_disp, g_prev_stats_uptime) != 0) {
    draw_med_field(74U, 7U, 112U, up_disp, COLOR_DIM_GRAY, COLOR_BLACK);
    (void)snprintf(g_prev_stats_uptime, sizeof(g_prev_stats_uptime), "%s", up_disp);
    stats_hdr_redrawn = true;
  }

  const char *b_txt = NULL;
  uint16_t b_col = 0U;
  get_effective_badge(snap, &cur, st, &b_txt, &b_col);
  draw_header_state_pill_cached(b_txt, b_col);

  char vstr[8], istr[8], pstr[8], r_ascii[12];
  fmt_fixed_3(snap->v_max_mv, vstr);
  (void)snprintf(buf, sizeof(buf), "%sV", vstr);
  update_stat_card_val(0U, 8U, 31U, buf);

  fmt_fixed_3(snap->i_max_ma, istr);
  (void)snprintf(buf, sizeof(buf), "%sA", istr);
  update_stat_card_val(1U, 111U, 31U, buf);

  fmt_power_mw(snap->p_max_mw, pstr);
  (void)snprintf(buf, sizeof(buf), "%sW", pstr);
  update_stat_card_val(2U, 214U, 31U, buf);

  fmt_fixed_3(snap->v_min_mv, vstr);
  (void)snprintf(buf, sizeof(buf), "%sV", vstr);
  update_stat_card_val(3U, 8U, 77U, buf);

  fmt_power_mw(snap->p_avg_mw, pstr);
  (void)snprintf(buf, sizeof(buf), "%sW", pstr);
  update_stat_card_val(4U, 111U, 77U, buf);

  ui_fmt_resistance(snap->r_load_mohm, snap->is_null, r_ascii);
  to_ohm_display(r_ascii, buf, sizeof(buf));
  update_stat_card_val(5U, 214U, 77U, buf);

  char tmax_s[8], left_s[32], right_s[16], summary[48];
  fmt_temp(snap->t_max_01c, tmax_s);
  uint16_t t_col = (snap->t_max_01c >= cfg->otp_01c) ? COLOR_RED :
                   (snap->t_max_01c >= 500) ? COLOR_ORANGE : COLOR_WHITE;
  (void)snprintf(left_s, sizeof(left_s), "%s  |  TMAX ", cur.energy_str);
  (void)snprintf(right_s, sizeof(right_s), "%s%cC", tmax_s, UI_CH_DEG);
  (void)snprintf(summary, sizeof(summary), "%s%s", left_s, right_s);
  if (strcmp(summary, g_prev_stats_summary) != 0 || t_col != g_prev_stats_tcol) {
    uint16_t tw = (uint16_t)(strlen(summary) * FONT_MED_W);
    uint16_t sx = (296U > tw) ? (uint16_t)(12U + (296U - tw) / 2U) : 12U;
    st7789_fill_rect(12U, 128U, 296U, FONT_MED_H, COLOR_NAVY_FILL);
    draw_med_str(sx, 128U, left_s, COLOR_WHITE, COLOR_NAVY_FILL);
    draw_med_str((uint16_t)(sx + strlen(left_s) * FONT_MED_W), 128U, right_s, t_col, COLOR_NAVY_FILL);
    (void)snprintf(g_prev_stats_summary, sizeof(g_prev_stats_summary), "%s", summary);
    g_prev_stats_tcol = t_col;
  }
  toast_sync_and_step(st, UI_PAGE_STATS, stats_hdr_redrawn && g_anim.toast_visible);
}

/* ==================== PAGE 2: WAVE ==================== */

static uint32_t wave_extract(const WaveSample_t *s, UiWaveCh_t ch) {
  switch (ch) {
    case UI_WAVE_CH_P: return s->p_mw; /* 1 mW LSB */
    case UI_WAVE_CH_I: return s->i_ma; /* 1 mA LSB */
    case UI_WAVE_CH_U: return s->v_mv; /* 1 mV LSB */
    case UI_WAVE_CH_T: return (s->t_01c > 0) ? (uint32_t)s->t_01c : 0U;
    default: return 0U;
  }
}

static uint32_t wave_min_span(UiWaveCh_t ch) {
  switch (ch) {
    case UI_WAVE_CH_P: return 100U; /* 0.1 W */
    case UI_WAVE_CH_I: return 50U;  /* 0.05 A */
    case UI_WAVE_CH_U: return 200U; /* 0.20 V */
    case UI_WAVE_CH_T: return 20U;  /* 2.0 C */
    default: return 100U;
  }
}

static void fmt_wave_val(uint32_t val, UiWaveCh_t ch, bool with_unit, char out[16]) {
  switch (ch) {
    case UI_WAVE_CH_P: {
      uint32_t w = val / 1000U;
      uint32_t f = val % 1000U;
      if (w >= 100U) {
        (void)snprintf(out, 16U, with_unit ? "%lu.%luW" : "%lu.%lu",
                       (unsigned long)w, (unsigned long)(f / 100U));
      } else {
        (void)snprintf(out, 16U, with_unit ? "%lu.%02luW" : "%lu.%02lu",
                       (unsigned long)w, (unsigned long)(f / 10U));
      }
      break;
    }
    case UI_WAVE_CH_I: {
      uint32_t w = val / 1000U;
      uint32_t f = (val % 1000U) / 10U;
      (void)snprintf(out, 16U, with_unit ? "%lu.%02luA" : "%lu.%02lu",
                     (unsigned long)w, (unsigned long)f);
      break;
    }
    case UI_WAVE_CH_U: {
      uint32_t w = val / 1000U;
      uint32_t f = (val % 1000U) / 10U;
      (void)snprintf(out, 16U, with_unit ? "%lu.%02luV" : "%lu.%02lu",
                     (unsigned long)w, (unsigned long)f);
      break;
    }
    case UI_WAVE_CH_T:
      if (val > 9999U) val = 9999U;
      if (with_unit) {
        (void)snprintf(out, 16U, "%lu.%lu%cC", (unsigned long)(val / 10U),
                       (unsigned long)(val % 10U), UI_CH_DEG);
      } else {
        (void)snprintf(out, 16U, "%lu.%lu", (unsigned long)(val / 10U),
                       (unsigned long)(val % 10U));
      }
      break;
    default:
      out[0] = '\0';
      break;
  }
}

static inline uint16_t wave_grid_color(uint16_t cx, uint16_t cy) {
  if (cy == (WAVE_PLOT_H - 1U)) return COLOR_TILE_EDGE;
  if (cy == 0U || cy == (WAVE_PLOT_H / 4U) ||
      cy == (WAVE_PLOT_H / 2U) || cy == ((WAVE_PLOT_H * 3U) / 4U)) {
    return COLOR_GRID_DARK;
  }
  /* Subtle vertical dashed time markers every 40 px */
  if (cx > 0U && (cx % 40U) == 0U && ((cy % 6U) < 2U)) {
    return COLOR_GRID_DARK;
  }
  return COLOR_BLACK;
}

static inline uint32_t wave_ring_at(const WaveRing_t *ring, uint8_t logical_idx, UiWaveCh_t ch) {
  uint8_t idx = (uint8_t)((ring->head + UI_WAVE_LEN - ring->count + logical_idx) % UI_WAVE_LEN);
  return wave_extract(&ring->buf[idx], ch);
}

static void draw_wave_chrome(void) {
  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);
  st7789_draw_round_rect(8U, 28U, 304U, 118U, 6U, COLOR_TILE_EDGE, COLOR_BLACK);
  if (anim_enabled(UI_ANIM_DIS_CHROME)) {
    g_anim.ret_len_q8 = 0;
    g_anim.ret_prev_len = 0;
  } else {
    g_anim.ret_len_q8 = ASTRA_Q8(7);
    g_anim.ret_prev_len = 7;
    draw_corner_brackets(6U, 26U, 308U, 122U, 7U, COLOR_CYAN);
  }
  draw_page_pips_at(8U, 159U, (int16_t)astra_round_q8(g_anim.pip_x_q8),
                    (int16_t)astra_round_q8(g_anim.pip_w_q8));
  g_anim.pip_prev_x = (int16_t)astra_round_q8(g_anim.pip_x_q8);
  g_anim.pip_prev_w = (int16_t)astra_round_q8(g_anim.pip_w_q8);
  draw_med_right(96U, 153U, 216U, "K1:PAGE  K2:CH  K2L:TIME", COLOR_MUTED_GRAY, COLOR_BLACK);

  g_prev_hdr_badge[0] = '\0';
  g_prev_hdr_badge_col = 0U;
  g_prev_wave_ch = 0xFFU;
  g_prev_wave_live[0] = '\0';
  g_prev_wave_ymax[0] = '\0';
  g_prev_wave_ymid[0] = '\0';
  g_prev_wave_ymin[0] = '\0';
  g_wave_dirty = 1U;
  g_wave_force_full = 1U;
  g_wave_has_scale = 0U;
}

static void render_wave_page(const MeterSnapshot_t *snap, const DeviceConfig_t *cfg,
                             const UiState_t *st, bool usb_connected) {
  UiRenderModel_t cur;
  ui_format_model(snap, cfg->otp_01c, usb_connected, st->flash_ok && !st->log_paused, &cur);

  static const char *ch_names[UI_WAVE_CH_COUNT] = {"P/W", "I/A", "U/V", "T/C"};
  static const uint16_t ch_cols[UI_WAVE_CH_COUNT] = {COLOR_BLUE, COLOR_GREEN, COLOR_ORANGE, COLOR_RED};

  uint16_t col = ch_cols[st->wave_ch];
  uint16_t area_tint = blend_rgb565(COLOR_BLACK, col, 38U);
  uint16_t area_grid = blend_rgb565(COLOR_GRID_DARK, col, 48U);
  const WaveRing_t *ring = st->wave_slow ? &g_wave_slow : &g_wave_fast;

  if (g_prev_wave_ch != (uint8_t)st->wave_ch || g_prev_wave_slow != st->wave_slow) {
    st7789_draw_round_rect(8U, 4U, 48U, 20U, 5U, col, COLOR_NAVY_FILL);
    draw_med_centered(8U, 4U, 48U, 20U, ch_names[st->wave_ch], col, COLOR_NAVY_FILL);

    st7789_draw_round_rect(194U, 4U, 50U, 20U, 5U, COLOR_TILE_EDGE, COLOR_NAVY_FILL);
    draw_med_centered(194U, 4U, 50U, 20U, st->wave_slow ? "120s" : "12s", COLOR_WHITE, COLOR_NAVY_FILL);
    g_prev_wave_ch = (uint8_t)st->wave_ch;
    g_prev_wave_slow = st->wave_slow;
    g_prev_wave_live[0] = '\0';
    g_wave_has_scale = 0U;
    g_wave_force_full = 1U;
    g_wave_dirty = 1U;
  }

  /* Live reading in header using larger FONT_VAL */
  char live_s[16];
  uint32_t latest = 0U;
  if (ring->count > 0U) {
    latest = wave_ring_at(ring, (uint8_t)(ring->count - 1U), st->wave_ch);
  }
  fmt_wave_val(latest, st->wave_ch, true, live_s);
  bool wave_hdr_redrawn = false;
  if (strcmp(live_s, g_prev_wave_live) != 0) {
    draw_val_field_left(64U, 6U, 122U, live_s, col, COLOR_BLACK);
    (void)snprintf(g_prev_wave_live, sizeof(g_prev_wave_live), "%s", live_s);
    wave_hdr_redrawn = true;
  }

  const char *b_txt = NULL;
  uint16_t b_col = 0U;
  get_effective_badge(snap, &cur, st, &b_txt, &b_col);
  draw_header_state_pill_cached(b_txt, b_col);

  if (!g_wave_dirty && !g_wave_force_full) {
    toast_sync_and_step(st, UI_PAGE_WAVE, wave_hdr_redrawn && g_anim.toast_visible);
    return;
  }
  g_wave_dirty = 0U;

  /* Target auto-range Y axis with minimum span */
  uint32_t tgt_min = 0xFFFFFFFFUL, tgt_max = 0U;
  uint32_t min_sp = wave_min_span(st->wave_ch);
  for (uint8_t i = 0U; i < ring->count; i++) {
    uint32_t v = wave_ring_at(ring, i, st->wave_ch);
    if (v < tgt_min) tgt_min = v;
    if (v > tgt_max) tgt_max = v;
  }
  if (ring->count == 0U) {
    tgt_min = 0U;
    tgt_max = min_sp;
  } else {
    uint32_t raw_sp = tgt_max - tgt_min;
    if (raw_sp < min_sp) {
      uint32_t mid = tgt_min + raw_sp / 2U;
      tgt_min = (mid > min_sp / 2U) ? (mid - min_sp / 2U) : 0U;
      tgt_max = tgt_min + min_sp;
    } else {
      uint32_t pad = raw_sp / 8U;
      if (pad == 0U) pad = 1U;
      tgt_min = (tgt_min > pad) ? (tgt_min - pad) : 0U;
      tgt_max += pad;
    }
  }

  /* Smooth damped auto-range: expand instantly, shrink gradually */
  if (!g_wave_has_scale) {
    g_wave_disp_vmin = tgt_min;
    g_wave_disp_vmax = tgt_max;
    g_wave_has_scale = 1U;
  } else {
    if (tgt_min < g_wave_disp_vmin) {
      g_wave_disp_vmin = tgt_min;
    } else if (tgt_min > g_wave_disp_vmin) {
      uint32_t d = (tgt_min - g_wave_disp_vmin) / 4U;
      if (d == 0U) d = 1U;
      g_wave_disp_vmin += d;
    }
    if (tgt_max > g_wave_disp_vmax) {
      g_wave_disp_vmax = tgt_max;
    } else if (tgt_max < g_wave_disp_vmax) {
      uint32_t d = (g_wave_disp_vmax - tgt_max) / 4U;
      if (d == 0U) d = 1U;
      g_wave_disp_vmax -= d;
    }
  }
  uint32_t vmin = g_wave_disp_vmin;
  uint32_t vmax = (g_wave_disp_vmax > vmin) ? g_wave_disp_vmax : (vmin + min_sp);
  uint32_t span = vmax - vmin;

  /* Y labels right-aligned without redundant unit suffix */
  char lbl[16];
  fmt_wave_val(vmax, st->wave_ch, false, lbl);
  if (strcmp(lbl, g_prev_wave_ymax) != 0) {
    draw_med_prop_right(11U, 34U, 49U, lbl, COLOR_DIM_GRAY, COLOR_BLACK);
    (void)snprintf(g_prev_wave_ymax, sizeof(g_prev_wave_ymax), "%s", lbl);
  }
  fmt_wave_val(vmin + span / 2U, st->wave_ch, false, lbl);
  if (strcmp(lbl, g_prev_wave_ymid) != 0) {
    draw_med_prop_right(11U, 79U, 49U, lbl, COLOR_MUTED_GRAY, COLOR_BLACK);
    (void)snprintf(g_prev_wave_ymid, sizeof(g_prev_wave_ymid), "%s", lbl);
  }
  fmt_wave_val(vmin, st->wave_ch, false, lbl);
  if (strcmp(lbl, g_prev_wave_ymin) != 0) {
    draw_med_prop_right(11U, 124U, 49U, lbl, COLOR_DIM_GRAY, COLOR_BLACK);
    (void)snprintf(g_prev_wave_ymin, sizeof(g_prev_wave_ymin), "%s", lbl);
  }

  /* Flicker-free single-pass column renderer with sub-pixel AA + subtle area fill */
  const int32_t y_usable_q4 = (int32_t)(WAVE_PLOT_H - 5U) * 16;
  const int32_t y_base_q4 = (int32_t)(WAVE_PLOT_H - 3U) * 16;
  const uint8_t hs = st->wave_slow ? 1U : g_wave_half_step;
  const int32_t max_half = (ring->count > 0U) ? (int32_t)(ring->count - 1U) * 2 : -1;

  bool force_full = (g_wave_force_full != 0U);
  g_wave_force_full = 0U;

  uint16_t prev_new_yq4 = WAVE_NO_VAL;
  uint16_t prev_old_yq4 = WAVE_NO_VAL;

  for (uint16_t cx = 0U; cx < WAVE_PLOT_W; cx++) {
    uint16_t old_yq4 = g_wave_prev_yq4[cx];
    uint16_t new_yq4 = WAVE_NO_VAL;

    if (ring->count > 0U) {
      int32_t dist = (int32_t)(WAVE_PLOT_W - 1U - cx);
      int32_t p_half = max_half - (int32_t)(1U - hs) - dist;
      if (p_half >= 0) {
        uint8_t i0 = (uint8_t)(p_half >> 1);
        if (i0 >= ring->count) i0 = (uint8_t)(ring->count - 1U);
        uint32_t v = wave_ring_at(ring, i0, st->wave_ch);
        if ((p_half & 1) != 0 && (uint8_t)(i0 + 1U) < ring->count) {
          uint32_t v1 = wave_ring_at(ring, (uint8_t)(i0 + 1U), st->wave_ch);
          v = (v + v1) / 2U;
        }
        int64_t norm_q4 = 0;
        if (v > vmin) {
          norm_q4 = ((int64_t)(v - vmin) * (int64_t)y_usable_q4) / (int64_t)span;
          if (norm_q4 > y_usable_q4) norm_q4 = y_usable_q4;
        }
        new_yq4 = (uint16_t)(y_base_q4 - (int32_t)norm_q4);
      }
    }

    uint16_t cur_new_p = (prev_new_yq4 == WAVE_NO_VAL) ? new_yq4 : prev_new_yq4;
    uint16_t cur_old_p = (prev_old_yq4 == WAVE_NO_VAL) ? old_yq4 : prev_old_yq4;

    bool changed = force_full || (new_yq4 != old_yq4) || (cur_new_p != cur_old_p);
    if (changed) {
      uint16_t row_lo = 0U;
      uint16_t row_hi = (uint16_t)(WAVE_PLOT_H - 1U);

      if (!force_full && new_yq4 != WAVE_NO_VAL && old_yq4 != WAVE_NO_VAL) {
        int32_t n_top = (int32_t)((new_yq4 < cur_new_p) ? new_yq4 : cur_new_p);
        int32_t n_bot = (int32_t)((new_yq4 > cur_new_p) ? new_yq4 : cur_new_p);
        int32_t o_top = (int32_t)((old_yq4 < cur_old_p) ? old_yq4 : cur_old_p);
        int32_t o_bot = (int32_t)((old_yq4 > cur_old_p) ? old_yq4 : cur_old_p);
        int32_t d_top = ((n_top < o_top) ? n_top : o_top) - 32;
        int32_t d_bot = ((n_bot > o_bot) ? n_bot : o_bot) + 32;
        if (d_top < 0) d_top = 0;
        if (d_bot > ((int32_t)(WAVE_PLOT_H - 2U) * 16)) {
          d_bot = (int32_t)(WAVE_PLOT_H - 2U) * 16;
        }
        row_lo = (uint16_t)(d_top >> 4);
        row_hi = (uint16_t)(d_bot >> 4);
        if (row_hi >= WAVE_PLOT_H - 1U) row_hi = (uint16_t)(WAVE_PLOT_H - 2U);
      }

      int32_t seg_lo = 0, seg_hi = 0;
      bool has_pt = (new_yq4 != WAVE_NO_VAL);
      if (has_pt) {
        seg_lo = (int32_t)((new_yq4 < cur_new_p) ? new_yq4 : cur_new_p);
        seg_hi = (int32_t)((new_yq4 > cur_new_p) ? new_yq4 : cur_new_p);
      }

      for (uint16_t ry = row_lo; ry <= row_hi; ry++) {
        uint16_t base = wave_grid_color(cx, ry);
        if (ry == (WAVE_PLOT_H - 1U) || !has_pt) {
          g_wave_col_buf[ry] = base;
          continue;
        }
        int32_t ry_q4 = (int32_t)ry * 16 + 8;
        uint16_t under = base;
        if (ry_q4 > (int32_t)new_yq4) {
          under = (base == COLOR_BLACK) ? area_tint : area_grid;
        }
        int32_t dist = 0;
        if (ry_q4 < seg_lo) dist = seg_lo - ry_q4;
        else if (ry_q4 > seg_hi) dist = ry_q4 - seg_hi;

        if (dist <= 10) {
          g_wave_col_buf[ry] = col;
        } else if (dist < 26) {
          uint8_t a = (uint8_t)(((26 - dist) * 255) / 16);
          g_wave_col_buf[ry] = blend_rgb565(under, col, a);
        } else {
          g_wave_col_buf[ry] = under;
        }
      }

      st7789_blit_rect_rgb565((uint16_t)(WAVE_PLOT_X0 + cx),
                              (uint16_t)(WAVE_PLOT_Y0 + row_lo),
                              1U, (uint16_t)(row_hi - row_lo + 1U),
                              &g_wave_col_buf[row_lo]);
    }

    prev_new_yq4 = new_yq4;
    prev_old_yq4 = old_yq4;
    g_wave_prev_yq4[cx] = new_yq4;
  }
  toast_sync_and_step(st, UI_PAGE_WAVE, wave_hdr_redrawn && g_anim.toast_visible);
}

/* ==================== PAGE 3: SET (Astra List) ==================== */

static void draw_set_scrollbar(int16_t sx, int16_t thumb_h) {
  if (thumb_h < 0) thumb_h = 0;
  if (thumb_h > (int16_t)SET_LIST_H) thumb_h = (int16_t)SET_LIST_H;

  /* Erase previous scrollbar column if it moved horizontally */
  if (g_anim.set_scr_prev_x >= 0 && g_anim.set_scr_prev_x < (int16_t)LCD_WIDTH &&
      g_anim.set_scr_prev_x != sx) {
    uint16_t ow = (uint16_t)((g_anim.set_scr_prev_x + SET_SCR_W > (int16_t)LCD_WIDTH)
                                 ? (LCD_WIDTH - g_anim.set_scr_prev_x)
                                 : SET_SCR_W);
    if (ow > 0U) st7789_fill_rect((uint16_t)g_anim.set_scr_prev_x, SET_ROW_Y0, ow, SET_LIST_H, COLOR_BLACK);
  }

  if (sx >= (int16_t)LCD_WIDTH) {
    g_anim.set_scr_prev_x = sx;
    g_anim.set_scr_prev_h = thumb_h;
    return;
  }
  if (sx < 0) sx = 0;
  uint16_t dw = (uint16_t)((sx + SET_SCR_W > (int16_t)LCD_WIDTH) ? (LCD_WIDTH - sx) : SET_SCR_W);
  if (dw == 0U) return;

  /* Clear track, draw Astra spine + top/bottom caps + growing solid thumb */
  st7789_fill_rect((uint16_t)sx, SET_ROW_Y0, dw, SET_LIST_H, COLOR_BLACK);
  if (dw >= 3U) {
    st7789_fill_rect((uint16_t)(sx + 2U), SET_ROW_Y0, 1U, SET_LIST_H, COLOR_TILE_EDGE);
  }
  st7789_fill_rect((uint16_t)sx, SET_ROW_Y0, dw, 1U, COLOR_TILE_EDGE);
  st7789_fill_rect((uint16_t)sx, (uint16_t)(SET_ROW_Y0 + SET_LIST_H - 1U), dw, 1U, COLOR_TILE_EDGE);
  if (thumb_h > 0) {
    st7789_fill_rect((uint16_t)sx, SET_ROW_Y0, dw, (uint16_t)thumb_h, COLOR_CYAN);
  }
  g_anim.set_scr_prev_x = sx;
  g_anim.set_scr_prev_h = thumb_h;
}

static uint16_t g_set_row_buf[SET_ROW_W];

static void compose_med_str_line(uint16_t *line, uint16_t x_rel, int16_t y_glyph,
                                 int16_t sy, const char *str, uint16_t fg) {
  int16_t py = (int16_t)(sy - y_glyph);
  if (py < 0 || py >= (int16_t)FONT_MED_H) return;
  const uint8_t row_bytes = (uint8_t)((FONT_MED_W + 7U) / 8U);
  uint16_t cx = x_rel;
  for (size_t i = 0U; str[i] != '\0' && cx < SET_ROW_W; i++) {
    const uint8_t *row = ui_font_med_glyph(str[i]) + (py * row_bytes);
    uint16_t max_px = (uint16_t)(SET_ROW_W - cx);
    if (max_px > FONT_MED_W) max_px = FONT_MED_W;
    for (uint16_t px = 0U; px < max_px; px++) {
      if (row[px >> 3U] & (uint8_t)(0x80U >> (px & 7U))) {
        line[cx + px] = fg;
      }
    }
    cx = (uint16_t)(cx + FONT_MED_W);
  }
}

static void compose_checkbox_line(uint16_t *line, uint16_t x_rel, int16_t y_chk,
                                  int16_t sy, bool checked, uint16_t col) {
  int16_t py = (int16_t)(sy - y_chk);
  if (py < 0 || py >= 10) return;
  uint16_t dy = 0U;
  if (py < 2) dy = (uint16_t)(2 - py);
  else if (py >= 8) dy = (uint16_t)(py - 7);

  for (uint16_t px = 0U; px < 10U && (x_rel + px) < SET_ROW_W; px++) {
    uint16_t dx = 0U;
    if (px < 2U) dx = (uint16_t)(2U - px);
    else if (px >= 8U) dx = (uint16_t)(px - 7U);

    bool is_border = false;
    if (dx > 0U && dy > 0U) {
      if ((uint16_t)(dx * dx + dy * dy) <= 4U) is_border = true;
    } else if (px < 2U || px >= 8U || py < 2 || py >= 8) {
      is_border = true;
    }

    if (is_border || (checked && px >= 3U && px < 7U && py >= 3 && py < 7)) {
      line[x_rel + px] = col;
    }
  }
}

static void draw_set_row_data(uint8_t row, const DeviceConfig_t *cfg, const UiState_t *st,
                              int16_t hl_y0, int16_t hl_y1, int16_t bl_px) {
  const char *label = "";
  const char *val = "";
  uint16_t val_col = COLOR_WHITE;
  bool has_chk = false;
  bool chk_on = false;
  char bl_s[8], rot_s[8];

  switch (row) {
    case UI_SET_BL:
      label = "BACKLIGHT";
      (void)snprintf(bl_s, sizeof(bl_s), "%u%%", (unsigned)cfg->backlight_pct);
      val = bl_s;
      val_col = COLOR_ORANGE;
      break;
    case UI_SET_ROT:
      label = "ROTATION";
      (void)snprintf(rot_s, sizeof(rot_s), cfg->lcd_rotation ? "180%c" : "0%c", UI_CH_DEG);
      val = rot_s;
      val_col = COLOR_WHITE;
      break;
    case UI_SET_INV:
      label = "COLOR INV";
      val = cfg->lcd_invert ? "ON" : "OFF";
      val_col = cfg->lcd_invert ? COLOR_GREEN : COLOR_DIM_GRAY;
      has_chk = true;
      chk_on = (cfg->lcd_invert != 0U);
      break;
    case UI_SET_BOOT:
      label = "BOOT ANIM";
      val = cfg->boot_anim_disable ? "OFF" : "ON";
      val_col = cfg->boot_anim_disable ? COLOR_DIM_GRAY : COLOR_GREEN;
      has_chk = true;
      chk_on = (cfg->boot_anim_disable == 0U);
      break;
    case UI_SET_LOG:
      label = "DATA LOG";
      val = !st->flash_ok ? "NO FLASH" : (st->log_paused ? "STOP" : "ON");
      val_col = !st->flash_ok ? COLOR_RED : (st->log_paused ? COLOR_AMBER : COLOR_GREEN);
      has_chk = st->flash_ok;
      chk_on = st->flash_ok && !st->log_paused;
      break;
    case UI_SET_CLR: {
      bool clr_toast = (st->toast_ticks > 0U && st->toast_text != NULL &&
                        strcmp(st->toast_text, "CLR") == 0);
      label = "RESET DATA";
      val = clr_toast ? "CLEARED" : "PRESS K2";
      val_col = clr_toast ? COLOR_GREEN : COLOR_CYAN;
      break;
    }
    case UI_SET_EXIT:
      label = "SAVE & EXIT";
      val = "-> MAIN";
      val_col = COLOR_GREEN;
      break;
    default:
      return;
  }

  uint16_t y = (uint16_t)(SET_ROW_Y0 + (uint16_t)row * SET_ROW_PITCH);
  int16_t ry0 = (int16_t)y;
  int16_t ry1 = (int16_t)(y + SET_ROW_H);
  uint16_t tw = (uint16_t)(strlen(val) * FONT_MED_W);
  uint16_t vx_rel = (uint16_t)(SET_ROW_W - 6U - tw);
  int16_t px_bar = 0;
  if (row == UI_SET_BL) {
    px_bar = bl_px;
    if (px_bar < 0) px_bar = 0;
    if (px_bar > (int16_t)SET_BL_BAR_W) px_bar = (int16_t)SET_BL_BAR_W;
    g_anim.set_bl_prev_px = px_bar;
  }

  /* Single-pass scanline blit: every pixel is written once with zero erase-then-draw flicker */
  for (int16_t sy = ry0; sy < ry1; sy++) {
    bool in_hl = (sy >= hl_y0 && sy < hl_y1);
    uint16_t bg = in_hl ? COLOR_TILE_FILL : COLOR_BLACK;
    uint16_t lbl_fg = in_hl ? COLOR_WHITE : COLOR_DIM_GRAY;

    uint16_t fill_x = 0U;
    if (in_hl) {
      g_set_row_buf[0] = COLOR_CYAN;
      g_set_row_buf[1] = COLOR_CYAN;
      g_set_row_buf[2] = COLOR_CYAN;
      fill_x = 3U;
    }
    for (uint16_t x = fill_x; x < SET_ROW_W; x++) {
      g_set_row_buf[x] = bg;
    }

    compose_med_str_line(g_set_row_buf, (uint16_t)(18U - SET_ROW_X), (int16_t)(y + 1U),
                         sy, label, lbl_fg);

    if (row == UI_SET_BL) {
      if (sy >= (int16_t)(y + SET_BL_BAR_YOFF) &&
          sy < (int16_t)(y + SET_BL_BAR_YOFF + SET_BL_BAR_H)) {
        uint16_t bx = (uint16_t)(SET_BL_BAR_X - SET_ROW_X);
        for (int16_t i = 0; i < px_bar; i++) {
          g_set_row_buf[bx + (uint16_t)i] = COLOR_ORANGE;
        }
        for (int16_t i = px_bar; i < (int16_t)SET_BL_BAR_W; i++) {
          g_set_row_buf[bx + (uint16_t)i] = COLOR_GRID_DARK;
        }
      }
    } else if (has_chk && vx_rel >= 16U) {
      compose_checkbox_line(g_set_row_buf, (uint16_t)(vx_rel - 16U), (int16_t)(y + 3U),
                            sy, chk_on, val_col);
    }

    compose_med_str_line(g_set_row_buf, vx_rel, (int16_t)(y + 1U), sy, val, val_col);

    st7789_blit_rect_rgb565(SET_ROW_X, (uint16_t)sy, SET_ROW_W, 1U, g_set_row_buf);
  }
}

static void draw_set_chrome(void) {
  st7789_fill_rect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, COLOR_BLACK);
  st7789_draw_round_rect(8U, 4U, 58U, 20U, 5U, COLOR_CYAN, COLOR_NAVY_FILL);
  draw_med_centered(8U, 4U, 58U, 20U, "SETUP", COLOR_CYAN, COLOR_NAVY_FILL);
  if (anim_enabled(UI_ANIM_DIS_CHROME)) {
    g_anim.unfold_q8 = 0;
    g_anim.unfold_prev_hw = 0;
  } else {
    g_anim.unfold_q8 = ASTRA_Q8(152);
    g_anim.unfold_prev_hw = 152;
    st7789_fill_rect(8U, 27U, 304U, 1U, COLOR_TILE_EDGE);
  }

  /* Astra List entrance: scrollbar slides in from right, thumb grows from 0, rows unfold */
  g_anim.set_hl_y_q8 = ASTRA_Q8(SET_ROW_Y0);
  g_anim.set_hl_prev_y = -1;
  if (anim_enabled(UI_ANIM_DIS_LIST)) {
    g_anim.set_scr_x_q8 = ASTRA_Q8(318);
    g_anim.set_scr_h_q8 = 0;
  } else {
    g_anim.set_scr_x_q8 = ASTRA_Q8(SET_SCR_X_TRG);
    g_anim.set_scr_h_q8 = ASTRA_Q8(SET_LIST_H / UI_SET_COUNT);
  }
  g_anim.set_scr_prev_x = -1;
  g_anim.set_scr_prev_h = -1;
  g_anim.set_bl_px_q8 = 0;
  g_anim.set_bl_prev_px = -1;
  g_anim.set_unfold_row = 0U;

  draw_page_pips_at(8U, 159U, (int16_t)astra_round_q8(g_anim.pip_x_q8),
                    (int16_t)astra_round_q8(g_anim.pip_w_q8));
  g_anim.pip_prev_x = (int16_t)astra_round_q8(g_anim.pip_x_q8);
  g_anim.pip_prev_w = (int16_t)astra_round_q8(g_anim.pip_w_q8);
  draw_med_right(96U, 153U, 216U, "K1:NEXT  K2:EDIT  K1L:EXIT", COLOR_MUTED_GRAY, COLOR_BLACK);
  g_prev_set_item = 0xFFU;
  g_prev_set_toast_txt = NULL;
}

static void render_set_page(const DeviceConfig_t *cfg, const UiState_t *st, bool usb_connected) {
  bool toast_on = (st->toast_ticks > 0U && st->toast_text != NULL);
  const char *toast_txt = toast_on ? st->toast_text : NULL;

  bool state_same = (g_prev_set_item == (uint8_t)st->set_item &&
                     g_prev_dirty == st->cfg_dirty &&
                     g_prev_bl == cfg->backlight_pct &&
                     g_prev_rot == cfg->lcd_rotation &&
                     g_prev_inv == cfg->lcd_invert &&
                     g_prev_boot_dis == cfg->boot_anim_disable &&
                     g_prev_log_paused == st->log_paused &&
                     g_prev_set_toast == toast_on &&
                     g_prev_set_toast_txt == toast_txt &&
                     g_prev_set_usb == usb_connected &&
                     g_prev_set_flash == st->flash_ok);
  if (state_same) {
    toast_sync_and_step(st, UI_PAGE_SET, false);
    return;
  }

  /* Header slot: SAVED / *UNSAVED */
  draw_med_field(74U, 7U, 96U,
                 st->cfg_dirty ? "*UNSAVED" : "SAVED",
                 st->cfg_dirty ? COLOR_AMBER : COLOR_GREEN, COLOR_BLACK);

  char hdr[28];
  unsigned int ver_maj = (unsigned int)((FW_VERSION_U32 >> 16U) & 0xFFU);
  unsigned int ver_min = (unsigned int)((FW_VERSION_U32 >> 8U) & 0xFFU);
  unsigned int ver_pat = (unsigned int)(FW_VERSION_U32 & 0xFFU);
  if (!st->flash_ok) {
    (void)snprintf(hdr, sizeof(hdr), "v%u.%u.%u NOFL%s",
                   ver_maj, ver_min, ver_pat, usb_connected ? " USB" : "");
  } else if (usb_connected) {
    (void)snprintf(hdr, sizeof(hdr), "v%u.%u.%u USB", ver_maj, ver_min, ver_pat);
  } else {
    (void)snprintf(hdr, sizeof(hdr), "v%u.%u.%u", ver_maj, ver_min, ver_pat);
  }
  draw_med_right(174U, 7U, 138U, hdr, st->flash_ok ? COLOR_DIM_GRAY : COLOR_RED, COLOR_BLACK);

  bool first_entry = (g_prev_set_item == 0xFFU);
  if (first_entry) {
    g_anim.set_hl_y_q8 = ASTRA_Q8((int32_t)(SET_ROW_Y0 + (uint16_t)st->set_item * SET_ROW_PITCH));
    g_anim.set_bl_px_q8 = anim_enabled(UI_ANIM_DIS_BARS)
                              ? 0
                              : ASTRA_Q8((int32_t)(((uint32_t)SET_BL_BAR_W * (uint32_t)cfg->backlight_pct) / 100U));
  }

  int16_t hl_y0 = (int16_t)astra_round_q8(g_anim.set_hl_y_q8);
  int16_t hl_y1 = (int16_t)(hl_y0 + SET_ROW_H);
  int16_t bl_px = (int16_t)astra_round_q8(g_anim.set_bl_px_q8);
  if (bl_px < 0) bl_px = 0;

  if (first_entry) {
    if (anim_enabled(UI_ANIM_DIS_LIST)) {
      /* Reveal first row immediately; anim_tick cascades the remaining rows smoothly */
      draw_set_row_data(0U, cfg, st, hl_y0, hl_y1, bl_px);
      g_anim.set_unfold_row = 1U;
    } else {
      for (uint8_t r = 0U; r < UI_SET_COUNT; r++) {
        draw_set_row_data(r, cfg, st, hl_y0, hl_y1, bl_px);
      }
      g_anim.set_unfold_row = UI_SET_COUNT;
      int32_t scr_h = (int32_t)(((uint32_t)((uint8_t)st->set_item + 1U) * SET_LIST_H) / UI_SET_COUNT);
      g_anim.set_scr_x_q8 = ASTRA_Q8(SET_SCR_X_TRG);
      g_anim.set_scr_h_q8 = ASTRA_Q8(scr_h);
      draw_set_scrollbar(SET_SCR_X_TRG, (int16_t)scr_h);
    }
    g_anim.set_hl_prev_y = hl_y0;
  } else {
    /* Snap selector & scrollbar immediately when list animation is disabled */
    if (!anim_enabled(UI_ANIM_DIS_LIST)) {
      int16_t old_hl_y = g_anim.set_hl_prev_y;
      hl_y0 = (int16_t)(SET_ROW_Y0 + (uint16_t)st->set_item * SET_ROW_PITCH);
      hl_y1 = (int16_t)(hl_y0 + SET_ROW_H);
      g_anim.set_hl_y_q8 = ASTRA_Q8(hl_y0);
      if (hl_y0 != old_hl_y) {
        for (uint8_t r = 0U; r < g_anim.set_unfold_row; r++) {
          int16_t ry0 = (int16_t)(SET_ROW_Y0 + r * SET_ROW_PITCH);
          int16_t ry1 = (int16_t)(ry0 + SET_ROW_H);
          if ((ry1 > old_hl_y && ry0 < (int16_t)(old_hl_y + SET_ROW_H)) ||
              (ry1 > hl_y0 && ry0 < hl_y1)) {
            draw_set_row_data(r, cfg, st, hl_y0, hl_y1, bl_px);
          }
        }
        g_anim.set_hl_prev_y = hl_y0;
        int32_t scr_h = (int32_t)(((uint32_t)((uint8_t)st->set_item + 1U) * SET_LIST_H) / UI_SET_COUNT);
        g_anim.set_scr_h_q8 = ASTRA_Q8(scr_h);
        draw_set_scrollbar(SET_SCR_X_TRG, (int16_t)scr_h);
      }
    }
    if (!anim_enabled(UI_ANIM_DIS_BARS)) {
      g_anim.set_bl_px_q8 = ASTRA_Q8((int32_t)(((uint32_t)SET_BL_BAR_W * (uint32_t)cfg->backlight_pct) / 100U));
      bl_px = (int16_t)astra_round_q8(g_anim.set_bl_px_q8);
    }
    /* Redraw revealed rows whose data changed */
    for (uint8_t r = 0U; r < g_anim.set_unfold_row; r++) {
      bool redraw = false;
      if (r == UI_SET_BL && g_prev_bl != cfg->backlight_pct) redraw = true;
      if (r == UI_SET_ROT && g_prev_rot != cfg->lcd_rotation) redraw = true;
      if (r == UI_SET_INV && g_prev_inv != cfg->lcd_invert) redraw = true;
      if (r == UI_SET_BOOT && g_prev_boot_dis != cfg->boot_anim_disable) redraw = true;
      if (r == UI_SET_LOG && (g_prev_log_paused != st->log_paused || g_prev_set_flash != st->flash_ok)) redraw = true;
      if (r == UI_SET_CLR && (g_prev_set_toast != toast_on || g_prev_set_toast_txt != toast_txt)) redraw = true;
      if (redraw) draw_set_row_data(r, cfg, st, hl_y0, hl_y1, bl_px);
    }
  }

  toast_sync_and_step(st, UI_PAGE_SET, g_anim.toast_visible);

  g_prev_set_item = (uint8_t)st->set_item;
  g_prev_dirty = st->cfg_dirty;
  g_prev_bl = cfg->backlight_pct;
  g_prev_rot = cfg->lcd_rotation;
  g_prev_inv = cfg->lcd_invert;
  g_prev_boot_dis = cfg->boot_anim_disable;
  g_prev_log_paused = st->log_paused;
  g_prev_set_toast = toast_on;
  g_prev_set_toast_txt = toast_txt;
  g_prev_set_usb = usb_connected;
  g_prev_set_flash = st->flash_ok;
}

bool ui_frme_anim_active(void) {
  if (g_active_page == (UiPage_t)0xFFU) return false;
  if (g_anim.toast_visible) return true;
  if (g_anim.unfold_q8 != ASTRA_Q8(152)) return true;

  int32_t pip_trg_x = ASTRA_Q8((int32_t)(uint8_t)g_active_page * (int32_t)PIP_STEP);
  if (g_anim.pip_x_q8 != pip_trg_x || g_anim.pip_w_q8 != ASTRA_Q8(PIP_ACTIVE_W)) {
    return true;
  }

  if (g_active_page == UI_PAGE_MAIN) {
    if (g_prev_vp <= 100U) {
      int32_t vp_trg = ASTRA_Q8((int32_t)(((uint32_t)304U * (uint32_t)g_prev_vp) / 100U));
      if (g_anim.vp_px_q8 != vp_trg) return true;
    }
    if (g_anim.sub_y_q8 != 0 || g_anim.sub_line_hw_q8 != 0) return true;
    if (g_anim.ret_len_q8 != ASTRA_Q8(7)) return true;
  } else if (g_active_page == UI_PAGE_STATS) {
    if (g_anim.ret_len_q8 != ASTRA_Q8(7)) return true;
  } else if (g_active_page == UI_PAGE_WAVE) {
    if (g_anim.ret_len_q8 != ASTRA_Q8(7)) return true;
  } else if (g_active_page == UI_PAGE_SET) {
    if (g_anim.set_unfold_row < UI_SET_COUNT) return true;
    if (g_prev_set_item < UI_SET_COUNT) {
      int32_t hl_trg = ASTRA_Q8((int32_t)(SET_ROW_Y0 + (uint16_t)g_prev_set_item * SET_ROW_PITCH));
      int32_t scr_h_trg = ASTRA_Q8((int32_t)(((uint32_t)(g_prev_set_item + 1U) * SET_LIST_H) / UI_SET_COUNT));
      if (g_anim.set_hl_y_q8 != hl_trg) return true;
      if (g_anim.set_scr_h_q8 != scr_h_trg) return true;
    }
    if (g_anim.set_scr_x_q8 != ASTRA_Q8(SET_SCR_X_TRG)) return true;
    if (g_prev_bl <= 100U) {
      int32_t bl_trg = ASTRA_Q8((int32_t)(((uint32_t)SET_BL_BAR_W * (uint32_t)g_prev_bl) / 100U));
      if (g_anim.set_bl_px_q8 != bl_trg) return true;
    }
  }
  return false;
}

void ui_frme_anim_tick(const MeterSnapshot_t *snap, const DeviceConfig_t *cfg,
                       const UiState_t *st, bool usb_connected) {
  if (!snap || !cfg || !st || g_active_page == (UiPage_t)0xFFU) return;

  /* Elastic sliding page pips on every page */
  draw_page_pips_anim_step(g_active_page);

  /* Page-specific Astra animations */
  if (g_active_page == UI_PAGE_MAIN) {
    draw_center_divider_step(130U, COLOR_TILE_EDGE);

    /* Subtle cyan corner bracket unfold on status tiles column */
    (void)astra_ease_step(&g_anim.ret_len_q8, ASTRA_Q8(7), anim_gain(ASTRA_GAIN_MED));
    int16_t rlen = (int16_t)astra_round_q8(g_anim.ret_len_q8);
    if (rlen != g_anim.ret_prev_len && rlen > 0) {
      draw_corner_brackets(249U, 2U, 66U, 118U, (uint8_t)rlen, COLOR_CYAN);
      g_anim.ret_prev_len = rlen;
    }

    if (g_prev_vp <= 100U) {
      draw_main_vp_bar_anim(g_prev_vp, false);
    }

    /* Smooth bottom-middle text slide-up + fading accent underline */
    bool sub_moved = astra_ease_step(&g_anim.sub_y_q8, 0, anim_gain(ASTRA_GAIN_FAST));
    bool line_moved = astra_ease_step(&g_anim.sub_line_hw_q8, 0, anim_gain(ASTRA_GAIN_MED));
    if (sub_moved || line_moved) {
      int16_t sy = (int16_t)astra_round_q8(g_anim.sub_y_q8);
      int16_t shw = (int16_t)astra_round_q8(g_anim.sub_line_hw_q8);
      uint16_t mid_col = (st->main_sub == UI_MAIN_SUB_PEAK) ? COLOR_CYAN :
                         (st->main_sub == UI_MAIN_SUB_LOAD) ? COLOR_ORANGE : COLOR_DIM_GRAY;
      draw_main_mid_clipped(g_prev_mid, mid_col, sy, shw);
      g_anim.sub_prev_y = sy;
      g_anim.sub_prev_hw = shw;
    }
  } else if (g_active_page == UI_PAGE_STATS) {
    draw_center_divider_step(27U, COLOR_TILE_EDGE);
    (void)astra_ease_step(&g_anim.ret_len_q8, ASTRA_Q8(7), anim_gain(ASTRA_GAIN_MED));
    int16_t rlen = (int16_t)astra_round_q8(g_anim.ret_len_q8);
    if (rlen != g_anim.ret_prev_len && rlen > 0) {
      draw_corner_brackets(6U, 29U, 308U, 91U, (uint8_t)rlen, COLOR_CYAN);
      g_anim.ret_prev_len = rlen;
    }
  } else if (g_active_page == UI_PAGE_WAVE) {
    g_anim.unfold_q8 = ASTRA_Q8(152);
    (void)astra_ease_step(&g_anim.ret_len_q8, ASTRA_Q8(7), anim_gain(ASTRA_GAIN_MED));
    int16_t rlen = (int16_t)astra_round_q8(g_anim.ret_len_q8);
    if (rlen != g_anim.ret_prev_len && rlen > 0) {
      draw_corner_brackets(6U, 26U, 308U, 122U, (uint8_t)rlen, COLOR_CYAN);
      g_anim.ret_prev_len = rlen;
    }
  } else if (g_active_page == UI_PAGE_SET) {
    draw_center_divider_step(27U, COLOR_TILE_EDGE);

    /* Right scrollbar slides in from edge & thumb grows to selected index */
    int32_t scr_h_trg = ASTRA_Q8((int32_t)(((uint32_t)((uint8_t)st->set_item + 1U) * SET_LIST_H) / UI_SET_COUNT));
    bool sx_moved;
    bool sh_moved;
    if (!anim_enabled(UI_ANIM_DIS_LIST)) {
      sx_moved = (g_anim.set_scr_x_q8 != ASTRA_Q8(SET_SCR_X_TRG));
      sh_moved = (g_anim.set_scr_h_q8 != scr_h_trg);
      g_anim.set_scr_x_q8 = ASTRA_Q8(SET_SCR_X_TRG);
      g_anim.set_scr_h_q8 = scr_h_trg;
    } else {
      sx_moved = astra_ease_step(&g_anim.set_scr_x_q8, ASTRA_Q8(SET_SCR_X_TRG), anim_gain(ASTRA_GAIN_FAST));
      sh_moved = astra_ease_step(&g_anim.set_scr_h_q8, scr_h_trg, anim_gain(ASTRA_GAIN_SELECTOR));
    }
    if (sx_moved || sh_moved || g_anim.set_scr_prev_x < 0) {
      draw_set_scrollbar((int16_t)astra_round_q8(g_anim.set_scr_x_q8),
                         (int16_t)astra_round_q8(g_anim.set_scr_h_q8));
    }

    /* Sliding selector highlight band */
    int32_t hl_trg = ASTRA_Q8((int32_t)(SET_ROW_Y0 + (uint16_t)st->set_item * SET_ROW_PITCH));
    int16_t old_hl_y = g_anim.set_hl_prev_y;
    if (!anim_enabled(UI_ANIM_DIS_LIST)) {
      g_anim.set_hl_y_q8 = hl_trg;
    } else {
      (void)astra_ease_step(&g_anim.set_hl_y_q8, hl_trg, anim_gain(ASTRA_GAIN_SELECTOR));
    }
    int16_t cur_hl_y = (int16_t)astra_round_q8(g_anim.set_hl_y_q8);
    int16_t cur_hl_y1 = (int16_t)(cur_hl_y + SET_ROW_H);

    /* Eased backlight slider bar */
    int32_t bl_trg = ASTRA_Q8((int32_t)(((uint32_t)SET_BL_BAR_W * (uint32_t)cfg->backlight_pct) / 100U));
    bool bl_moved;
    if (!anim_enabled(UI_ANIM_DIS_BARS)) {
      bl_moved = (g_anim.set_bl_px_q8 != bl_trg);
      g_anim.set_bl_px_q8 = bl_trg;
    } else {
      bl_moved = astra_ease_step(&g_anim.set_bl_px_q8, bl_trg, anim_gain(ASTRA_GAIN_BAR));
    }
    int16_t bl_px = (int16_t)astra_round_q8(g_anim.set_bl_px_q8);

    /* Cascade unfold remaining rows cleanly (up to 2 rows per 33ms tick for snappy feel) */
    uint8_t prev_unfold = g_anim.set_unfold_row;
    if (g_anim.set_unfold_row < UI_SET_COUNT) {
      uint8_t next_unfold = (uint8_t)(g_anim.set_unfold_row + 2U);
      if (next_unfold > UI_SET_COUNT) next_unfold = UI_SET_COUNT;
      for (uint8_t r = prev_unfold; r < next_unfold; r++) {
        draw_set_row_data(r, cfg, st, cur_hl_y, cur_hl_y1, bl_px);
      }
      g_anim.set_unfold_row = next_unfold;
    }

    /* Redraw only rows intersected by the sliding highlight sweep */
    if (cur_hl_y != old_hl_y && old_hl_y >= 0) {
      int16_t min_y = (old_hl_y < cur_hl_y) ? old_hl_y : cur_hl_y;
      int16_t max_y = ((old_hl_y > cur_hl_y) ? old_hl_y : cur_hl_y) + (int16_t)SET_ROW_H;
      for (uint8_t r = 0U; r < prev_unfold; r++) {
        int16_t ry0 = (int16_t)(SET_ROW_Y0 + r * SET_ROW_PITCH);
        int16_t ry1 = (int16_t)(ry0 + SET_ROW_H);
        if (ry1 > min_y && ry0 < max_y) {
          draw_set_row_data(r, cfg, st, cur_hl_y, cur_hl_y1, bl_px);
        }
      }
      /* Keep 1px gap rows clean between highlight positions */
      for (uint8_t r = 0U; r + 1U < g_anim.set_unfold_row; r++) {
        int16_t gy = (int16_t)(SET_ROW_Y0 + r * SET_ROW_PITCH + SET_ROW_H);
        if (gy >= min_y && gy < max_y) {
          bool in_hl = (gy >= cur_hl_y && gy < cur_hl_y1);
          if (in_hl) {
            st7789_fill_rect(SET_ROW_X, (uint16_t)gy, 3U, 1U, COLOR_CYAN);
            st7789_fill_rect((uint16_t)(SET_ROW_X + 3U), (uint16_t)gy,
                             (uint16_t)(SET_ROW_W - 3U), 1U, COLOR_TILE_FILL);
          } else {
            st7789_fill_rect(SET_ROW_X, (uint16_t)gy, SET_ROW_W, 1U, COLOR_BLACK);
          }
        }
      }
      g_anim.set_hl_prev_y = cur_hl_y;
    } else if (bl_moved && prev_unfold > UI_SET_BL) {
      /* Differential backlight slider bar update */
      if (bl_px != g_anim.set_bl_prev_px) {
        int16_t by = (int16_t)(SET_ROW_Y0 + SET_BL_BAR_YOFF);
        int16_t old_p = (g_anim.set_bl_prev_px < 0) ? 0 : g_anim.set_bl_prev_px;
        if (bl_px > old_p) {
          st7789_fill_rect((uint16_t)(SET_BL_BAR_X + old_p), (uint16_t)by,
                           (uint16_t)(bl_px - old_p), SET_BL_BAR_H, COLOR_ORANGE);
        } else {
          st7789_fill_rect((uint16_t)(SET_BL_BAR_X + bl_px), (uint16_t)by,
                           (uint16_t)(old_p - bl_px), SET_BL_BAR_H, COLOR_GRID_DARK);
        }
        g_anim.set_bl_prev_px = bl_px;
      }
    }
  }

  /* Advance floating Astra popInfo() toast banner */
  bool was_visible = g_anim.toast_visible;
  toast_sync_and_step(st, g_active_page, false);
  /* If toast just finished closing and invalidated top strip, repaint cleanly right away */
  if (was_visible && !g_anim.toast_visible) {
    ui_frme_render_state(snap, cfg, st, usb_connected);
  }
}

void ui_frme_render_state(const MeterSnapshot_t *snap, const DeviceConfig_t *cfg,
                          const UiState_t *st, bool usb_connected) {
  if (!snap || !cfg || !st) return;

  if (st->page != g_active_page) {
    bool is_switch = (g_active_page != (UiPage_t)0xFFU);
    if (is_switch) {
      if (anim_enabled(UI_ANIM_DIS_WIPE)) {
        /* Fast Astra dithered shutter exit wipe */
        astra_exit_wipe();
      }
      if (!anim_enabled(UI_ANIM_DIS_PIPS)) {
        g_anim.pip_x_q8 = ASTRA_Q8((int32_t)(uint8_t)st->page * (int32_t)PIP_STEP);
        g_anim.pip_w_q8 = ASTRA_Q8(PIP_ACTIVE_W);
      }
    } else {
      g_anim.pip_x_q8 = ASTRA_Q8((int32_t)(uint8_t)st->page * (int32_t)PIP_STEP);
      g_anim.pip_w_q8 = ASTRA_Q8(PIP_ACTIVE_W);
    }
    /* Dismiss old toast cleanly across page change so it doesn't ghost */
    g_anim.toast_visible = false;
    g_anim.toast_closing = false;
    g_anim.toast_y_q8 = ASTRA_Q8(TOAST_Y_HIDDEN);
    g_anim.toast_prev_y = TOAST_Y_HIDDEN;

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

#endif /* UI_HOST_TEST */
