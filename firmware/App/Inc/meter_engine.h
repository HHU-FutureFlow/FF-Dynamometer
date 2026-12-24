/**
 * @file meter_engine.h
 * @brief Fixed-point measurement, energy integration, statistics, and hysteresis alerts.
 */
#ifndef METER_ENGINE_H
#define METER_ENGINE_H

#include <stdbool.h>
#include <stdint.h>
#include "fw_layout.h"

#define METER_STATE_RUN 0U
#define METER_STATE_CAU 1U
#define METER_STATE_ERR 2U

#define METER_BADGE_NONE 0U
#define METER_BADGE_OV   1U
#define METER_BADGE_OC   2U
#define METER_BADGE_OT   3U
#define METER_BADGE_UV   4U
#define METER_BADGE_OP   5U

#define METER_DIR_NONE 0U
#define METER_DIR_FWD  1U
#define METER_DIR_REV  2U

#define METER_FLAG_OV            (1U << 0U)
#define METER_FLAG_OC            (1U << 1U)
#define METER_FLAG_OT            (1U << 2U)
#define METER_FLAG_ERR_INA226    (1U << 3U)
#define METER_FLAG_ERR_LM75      (1U << 4U)
#define METER_FLAG_ERR_FLASH     (1U << 5U)
#define METER_FLAG_LOG_ACTIVE    (1U << 6U)
#define METER_FLAG_USB_STREAM    (1U << 7U)
#define METER_FLAG_REV_CURRENT   (1U << 8U)
#define METER_FLAG_DEADBAND_NULL (1U << 9U)
#define METER_FLAG_DISPLAY_HOLD  (1U << 10U)
#define METER_FLAG_LOG_PAUSED    (1U << 11U)
#define METER_FLAG_UV            (1U << 12U)
#define METER_FLAG_OP            (1U << 13U)

typedef struct {
  uint16_t voltage_mv;
  int32_t  current_ma;
  int32_t  power_mw;
  int16_t  temp_01c;
  uint32_t mah;
  uint32_t mwh;
  uint16_t status_flags;
  uint8_t  ui_state;
  uint8_t  badge_code;
  uint8_t  dir;
  bool     is_null;
  uint8_t  vp_pct;

  /* Session statistics */
  uint16_t v_min_mv;
  uint16_t v_max_mv;
  uint32_t i_max_ma;
  uint32_t p_max_mw;
  uint32_t p_avg_mw;
  int16_t  t_max_01c;
  uint32_t r_load_mohm;
  uint32_t session_s;
} MeterSnapshot_t;

typedef struct {
  const DeviceConfig_t *cfg;
  int64_t  v_sum_mv;
  int64_t  i_sum_ma;
  uint32_t win_cnt;
  uint16_t last_v_mv;
  int32_t  last_i_ma;
  int16_t  last_temp_01c;

  uint64_t uas_acc;
  uint64_t uws_acc;
  uint32_t mah;
  uint32_t mwh;

  bool     has_stats;
  bool     has_temp;
  uint16_t v_min_mv;
  uint16_t v_max_mv;
  uint32_t i_max_ma;
  uint32_t p_max_mw;
  int16_t  t_max_01c;
  uint64_t p_sum_mw;
  uint32_t stat_cnt;
  uint32_t session_ms;

  uint8_t  ina_err_cnt;
  uint8_t  lm75_err_cnt;
  bool     ov_active;
  bool     oc_active;
  bool     ot_active;
  bool     uv_active;
  bool     op_active;
} MeterEngine_t;

void meter_init(MeterEngine_t *m, const DeviceConfig_t *cfg);
void meter_update_cfg(MeterEngine_t *m, const DeviceConfig_t *cfg);
void meter_step_10ms(MeterEngine_t *m, int16_t shunt_raw, uint16_t bus_raw,
                     bool ina_ok, int16_t temp_01c, bool lm75_ok, uint32_t dt_ms);
void meter_get_snapshot_100ms(MeterEngine_t *m, MeterSnapshot_t *out);
bool meter_should_buzz(uint16_t status_flags, uint8_t ui_state, uint8_t buzzer_flags);
void meter_reset_energy(MeterEngine_t *m);
void meter_reset_stats(MeterEngine_t *m);

#endif /* METER_ENGINE_H */
