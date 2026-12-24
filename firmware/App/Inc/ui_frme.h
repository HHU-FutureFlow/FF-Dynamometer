/**
 * @file ui_frme.h
 * @brief Multi-page ST7789V (320x172) instrument UI formatter and renderer.
 */
#ifndef UI_FRME_H
#define UI_FRME_H

#include <stdbool.h>
#include <stdint.h>
#include "fw_layout.h"
#include "meter_engine.h"

#define UI_WAVE_LEN 120U

typedef enum {
  UI_PAGE_MAIN  = 0,
  UI_PAGE_STATS = 1,
  UI_PAGE_WAVE  = 2,
  UI_PAGE_SET   = 3,
  UI_PAGE_COUNT = 4,
} UiPage_t;

typedef enum {
  UI_MAIN_SUB_ENERGY = 0,
  UI_MAIN_SUB_PEAK   = 1,
  UI_MAIN_SUB_LOAD   = 2,
  UI_MAIN_SUB_COUNT  = 3,
} UiMainSub_t;

typedef enum {
  UI_WAVE_CH_P = 0,
  UI_WAVE_CH_I = 1,
  UI_WAVE_CH_U = 2,
  UI_WAVE_CH_T = 3,
  UI_WAVE_CH_COUNT = 4,
} UiWaveCh_t;

typedef enum {
  UI_SET_BL    = 0,
  UI_SET_ROT   = 1,
  UI_SET_INV   = 2,
  UI_SET_BOOT  = 3,
  UI_SET_BUZ   = 4,
  UI_SET_LOG   = 5,
  UI_SET_CLR   = 6,
  UI_SET_EXIT  = 7,
  UI_SET_COUNT = 8,
} UiSetItem_t;

typedef struct {
  char     u_str[8];
  char     i_str[8];
  char     p_str[8];
  char     vp_str[10];
  char     energy_str[16];
  char     temp_str[8];
  char     state_str[6];
  uint16_t state_color;
  uint16_t temp_color;
  const char *tile1;
  uint16_t    tile1_color;
  const char *tile2;
  uint16_t    tile2_color;
  const char *tile3;
  uint16_t    tile3_color;
} UiRenderModel_t;

typedef struct {
  UiPage_t    page;
  UiMainSub_t main_sub;
  UiWaveCh_t  wave_ch;
  bool        wave_slow;
  UiSetItem_t set_item;
  bool        hold_active;
  bool        log_paused;
  bool        cfg_dirty;
  uint8_t     toast_ticks; /* 100ms ticks remaining for transient badge */
  const char *toast_text;
  uint16_t    toast_color;
  uint32_t    log_count;
  bool        flash_ok;
} UiState_t;

void ui_format_model(const MeterSnapshot_t *snap, int16_t otp_01c,
                     bool usb_connected, bool log_active, UiRenderModel_t *out);
void ui_fmt_resistance(uint32_t r_mohm, bool is_null, char out[12]);
void ui_fmt_uptime(uint32_t seconds, char out[12]);

#ifndef UI_HOST_TEST
void ui_frme_init(void);
void ui_frme_set_anim_cfg(uint8_t ui_anim_flags, uint8_t anim_speed);
void ui_frme_invalidate(void);
void ui_frme_wave_push(const MeterSnapshot_t *snap);
void ui_frme_wave_clear(void);
void ui_frme_wave_set_half_step(uint8_t half_step);
void ui_frme_render_state(const MeterSnapshot_t *snap, const DeviceConfig_t *cfg,
                          const UiState_t *st, bool usb_connected);
bool ui_frme_anim_active(void);
void ui_frme_anim_tick(const MeterSnapshot_t *snap, const DeviceConfig_t *cfg,
                       const UiState_t *st, bool usb_connected);
#endif

#endif /* UI_FRME_H */
