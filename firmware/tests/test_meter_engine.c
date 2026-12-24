#include <stdbool.h>
#include <stdint.h>
#include "fw_layout.h"
#include "meter_engine.h"
#include "test_assert.h"

static void default_cfg(DeviceConfig_t *cfg) {
  cfg->magic = CFG_MAGIC;
  cfg->seq = 0U;
  cfg->shunt_uohm = 500U;
  cfg->v_gain_ppm = 1000000U;
  cfg->v_offset_mv = 0;
  cfg->i_gain_ppm = 1000000U;
  cfg->i_offset_ma = 0;
  cfg->ovp_mv = 34000U;
  cfg->ocp_ma = 30000U;
  cfg->otp_01c = 600;
  cfg->vp_min_mv = 10000U;
  cfg->vp_max_mv = 29200U;
  cfg->uvp_mv = 0U;
  cfg->opp_mw = 0U;
  cfg->buzzer_flags = 0U;
}

int main(void) {
  DeviceConfig_t cfg;
  default_cfg(&cfg);
  MeterEngine_t m;
  MeterSnapshot_t s;

  /* 1. 0.5 mOhm scaling, forward & reverse */
  meter_init(&m, &cfg);
  meter_step_10ms(&m, 4000, 9536, true, 250, true, 10U);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_U32(s.voltage_mv, 11920U);
  TEST_ASSERT_EQ_I32(s.current_ma, 20000);
  TEST_ASSERT_EQ_I32(s.power_mw, 238400);
  TEST_ASSERT_EQ_U32(s.dir, METER_DIR_FWD);
  TEST_ASSERT(!s.is_null);

  meter_step_10ms(&m, -4000, 9536, true, 250, true, 10U);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_I32(s.current_ma, -20000);
  TEST_ASSERT_EQ_I32(s.power_mw, -238400);
  TEST_ASSERT_EQ_U32(s.dir, METER_DIR_REV);
  TEST_ASSERT((s.status_flags & METER_FLAG_REV_CURRENT) != 0U);

  /* 2. Deadband < 10 mA -> NULL, no mAh accumulation */
  meter_init(&m, &cfg);
  for (int i = 0; i < 1000; i++) {
    meter_step_10ms(&m, 1, 9536, true, 250, true, 10U); /* 5 mA */
  }
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT(s.is_null);
  TEST_ASSERT_EQ_U32(s.dir, METER_DIR_NONE);
  TEST_ASSERT_EQ_U32(s.mah, 0U);
  TEST_ASSERT((s.status_flags & METER_FLAG_DEADBAND_NULL) != 0U);

  /* 3. 64-bit overflow safety at max range (40.96V, 163.835A) */
  meter_init(&m, &cfg);
  meter_step_10ms(&m, 32767, 32768, true, 250, true, 10U);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_U32(s.voltage_mv, 40960U);
  TEST_ASSERT_EQ_I32(s.current_ma, 163835);
  TEST_ASSERT_EQ_I32(s.power_mw, 6710681); /* 40.960 * 163.835 * 1000 = 6710681.6 -> 6710681 */

  /* 4. mAh / mWh integration (3600s at 1000mA, 10000mV -> 1000 mAh, 10000 mWh) */
  meter_init(&m, &cfg);
  for (int i = 0; i < 360000; i++) {
    meter_step_10ms(&m, 200, 8000, true, 250, true, 10U); /* 1000 mA, 10000 mV */
  }
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_U32(s.mah, 1000U);
  TEST_ASSERT_EQ_U32(s.mwh, 10000U);

  /* Reverse current also adds |I| throughput */
  for (int i = 0; i < 360000; i++) {
    meter_step_10ms(&m, -200, 8000, true, 250, true, 10U);
  }
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_U32(s.mah, 2000U);
  TEST_ASSERT_EQ_U32(s.mwh, 20000U);

  meter_reset_energy(&m);
  meter_step_10ms(&m, 0, 8000, true, 250, true, 10U);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_U32(s.mah, 0U);
  TEST_ASSERT_EQ_U32(s.mwh, 0U);

  /* 5. Alert priority (OC > OV > OT) & hysteresis & ERR state */
  meter_init(&m, &cfg);
  /* 34.5V (27600), 30.5A (6100), 61.0C (610) */
  meter_step_10ms(&m, 6100, 27600, true, 610, true, 10U);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_U32(s.ui_state, METER_STATE_CAU);
  TEST_ASSERT_EQ_U32(s.badge_code, METER_BADGE_OC);
  TEST_ASSERT((s.status_flags & (METER_FLAG_OV | METER_FLAG_OC | METER_FLAG_OT)) ==
              (METER_FLAG_OV | METER_FLAG_OC | METER_FLAG_OT));

  /* Drop current to 29.8A (5960) -> still within 500mA hysteresis -> OC persists */
  meter_step_10ms(&m, 5960, 24000, true, 400, true, 10U);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_U32(s.ui_state, METER_STATE_CAU);
  TEST_ASSERT_EQ_U32(s.badge_code, METER_BADGE_OC);

  /* Drop current to 29.4A (5880) -> clears OC -> back to RUN */
  meter_step_10ms(&m, 5880, 24000, true, 400, true, 10U);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_U32(s.ui_state, METER_STATE_RUN);
  TEST_ASSERT_EQ_U32(s.badge_code, METER_BADGE_NONE);

  /* 3 consecutive INA226 errors -> ERR */
  meter_step_10ms(&m, 0, 0, false, 250, true, 10U);
  meter_step_10ms(&m, 0, 0, false, 250, true, 10U);
  meter_step_10ms(&m, 0, 0, false, 250, true, 10U);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_U32(s.ui_state, METER_STATE_ERR);
  TEST_ASSERT((s.status_flags & METER_FLAG_ERR_INA226) != 0U);

  /* vp_max_mv <= vp_min_mv -> safe 0% (no div-by-zero) */
  cfg.vp_min_mv = 20000U;
  cfg.vp_max_mv = 20000U;
  meter_init(&m, &cfg);
  meter_step_10ms(&m, 0, 16000, true, 250, true, 10U);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_U32(s.vp_pct, 0U);

  /* Long stall dt_ms = 30000 ms (e.g., LOG_CLEAR) must cap dt_ms <= 100 ms */
  default_cfg(&cfg);
  meter_init(&m, &cfg);
  meter_step_10ms(&m, 200, 8000, true, 250, true, 30000U); /* 1000mA, 10V */
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_U32(s.mah, 0U); /* <= 100ms * 1000mA < 1 mAh (not 8 mAh!) */

  /* 6. Session stats (Vmin/Vmax/Imax/Pmax/Pavg/Tmax/Rload) & reset_stats */
  meter_init(&m, &cfg);
  meter_step_10ms(&m, 400, 8000, true, 300, true, 10U);  /* 10.0V, 2.0A, 20W, 30C */
  meter_step_10ms(&m, 1200, 12000, true, 425, true, 10U); /* 15.0V, 6.0A, 90W, 42.5C */
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_U32(s.v_min_mv, 10000U);
  TEST_ASSERT_EQ_U32(s.v_max_mv, 15000U);
  TEST_ASSERT_EQ_U32(s.i_max_ma, 6000U);
  TEST_ASSERT_EQ_U32(s.p_max_mw, 90000U);
  TEST_ASSERT_EQ_U32(s.p_avg_mw, 55000U);
  TEST_ASSERT_EQ_I32(s.t_max_01c, 425);
  /* Average snapshot is 12.5V / 4.0A = 3.125 Ohm = 3125 mOhm */
  TEST_ASSERT_EQ_U32(s.r_load_mohm, 3125U);

  meter_reset_stats(&m);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_U32(s.v_min_mv, 0U);
  TEST_ASSERT_EQ_U32(s.v_max_mv, 0U);
  TEST_ASSERT_EQ_U32(s.i_max_ma, 0U);
  TEST_ASSERT_EQ_U32(s.p_max_mw, 0U);
  TEST_ASSERT_EQ_U32(s.p_avg_mw, 0U);
  TEST_ASSERT_EQ_U32(s.mah, 0U);
  TEST_ASSERT_EQ_U32(s.mwh, 0U);

  /* 7. Under-voltage (UV) & over-power (OP) hysteresis & meter_should_buzz */
  default_cfg(&cfg);
  cfg.uvp_mv = 11000U;   /* 11.0 V */
  cfg.opp_mw = 100000U;  /* 100.0 W */
  meter_init(&m, &cfg);
  /* 10.5 V (8400), 1.0 A (200) -> UV active, OP inactive */
  meter_step_10ms(&m, 200, 8400, true, 250, true, 10U);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_U32(s.ui_state, METER_STATE_CAU);
  TEST_ASSERT_EQ_U32(s.badge_code, METER_BADGE_UV);
  TEST_ASSERT((s.status_flags & METER_FLAG_UV) != 0U);
  TEST_ASSERT((s.status_flags & METER_FLAG_OP) == 0U);
  TEST_ASSERT(meter_should_buzz(s.status_flags, s.ui_state, 0U));
  TEST_ASSERT(!meter_should_buzz(s.status_flags, s.ui_state, BUZ_DIS_ALL));
  TEST_ASSERT(!meter_should_buzz(s.status_flags, s.ui_state, BUZ_DIS_UV));

  /* Rise to 11.3 V (9040) -> still within 500 mV hysteresis -> UV persists */
  meter_step_10ms(&m, 200, 9040, true, 250, true, 10U);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT((s.status_flags & METER_FLAG_UV) != 0U);

  /* Rise to 11.6 V (9280) -> clears UV */
  meter_step_10ms(&m, 200, 9280, true, 250, true, 10U);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT((s.status_flags & METER_FLAG_UV) == 0U);
  TEST_ASSERT_EQ_U32(s.ui_state, METER_STATE_RUN);

  /* Over-power: 20.0 V (16000), 5.5 A (1100) -> 110 W >= 100 W -> OP active */
  meter_step_10ms(&m, 1100, 16000, true, 250, true, 10U);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT_EQ_U32(s.badge_code, METER_BADGE_OP);
  TEST_ASSERT((s.status_flags & METER_FLAG_OP) != 0U);
  TEST_ASSERT(meter_should_buzz(s.status_flags, s.ui_state, BUZ_DIS_UV));
  TEST_ASSERT(!meter_should_buzz(s.status_flags, s.ui_state, BUZ_DIS_OP));

  /* Drop to 99.5 W (20.0 V, 4.975 A ~ 995 raw) -> hysteresis holds OP */
  meter_step_10ms(&m, 995, 16000, true, 250, true, 10U);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT((s.status_flags & METER_FLAG_OP) != 0U);

  /* Drop to 98.0 W (20.0 V, 4.9 A = 980 raw) -> clears OP */
  meter_step_10ms(&m, 980, 16000, true, 250, true, 10U);
  meter_get_snapshot_100ms(&m, &s);
  TEST_ASSERT((s.status_flags & METER_FLAG_OP) == 0U);
  TEST_ASSERT_EQ_U32(s.ui_state, METER_STATE_RUN);

  TEST_SUMMARY("test_meter_engine");
}
