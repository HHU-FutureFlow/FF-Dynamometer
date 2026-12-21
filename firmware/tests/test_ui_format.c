#include <stdbool.h>
#include <stdint.h>
#include "meter_engine.h"
#include "st7789.h"
#include "test_assert.h"
#include "ui_anim.h"
#include "ui_frme.h"

int main(void) {
  MeterSnapshot_t s = {
      .voltage_mv = 11920U,
      .current_ma = 50017,
      .power_mw = 596200,
      .temp_01c = 580,
      .mah = 1234U,
      .mwh = 28450U,
      .status_flags = METER_FLAG_OC,
      .ui_state = METER_STATE_CAU,
      .badge_code = METER_BADGE_OC,
      .dir = METER_DIR_FWD,
      .is_null = false,
      .vp_pct = 69U,
  };
  UiRenderModel_t m;
  ui_format_model(&s, 600, false, true, &m);

  TEST_ASSERT_EQ_STR(m.u_str, "11.920");
  TEST_ASSERT_EQ_STR(m.i_str, "50.017");
  TEST_ASSERT_EQ_STR(m.p_str, "596.20");
  TEST_ASSERT_EQ_STR(m.vp_str, "VP 69%");
  TEST_ASSERT_EQ_STR(m.temp_str, "58");
  TEST_ASSERT_EQ_STR(m.state_str, "WARN");
  TEST_ASSERT_EQ_STR(m.tile1, ">>>");
  TEST_ASSERT_EQ_STR(m.tile2, "");
  TEST_ASSERT_EQ_STR(m.tile3, "REC");
  TEST_ASSERT_EQ_STR(m.energy_str, "1.23Ah 28.4Wh");

  /* Deadband displays 0.000 instead of cryptic NULL; USB & REC stay visible */
  s.is_null = true;
  s.dir = METER_DIR_NONE;
  s.ui_state = METER_STATE_RUN;
  s.badge_code = METER_BADGE_NONE;
  s.temp_01c = 310;
  ui_format_model(&s, 600, true, true, &m);
  TEST_ASSERT_EQ_STR(m.i_str, "0.000");
  TEST_ASSERT_EQ_STR(m.p_str, "0.000");
  TEST_ASSERT_EQ_STR(m.tile1, "---");
  TEST_ASSERT_EQ_STR(m.tile2, "USB");
  TEST_ASSERT_EQ_STR(m.tile3, "REC");
  TEST_ASSERT_EQ_STR(m.temp_str, "31");
  TEST_ASSERT_EQ_STR(m.state_str, "RUN");

  /* Alarm must NOT hide USB or REC tiles */
  s.is_null = false;
  s.dir = METER_DIR_FWD;
  s.ui_state = METER_STATE_CAU;
  s.badge_code = METER_BADGE_OC;
  ui_format_model(&s, 600, true, true, &m);
  TEST_ASSERT_EQ_STR(m.state_str, "WARN");
  TEST_ASSERT_EQ_STR(m.tile2, "USB");
  TEST_ASSERT_EQ_STR(m.tile3, "REC");

  /* P >= 1000 W auto-format & reverse current unsigned display */
  s.is_null = false;
  s.dir = METER_DIR_REV;
  s.voltage_mv = 25000U;
  s.current_ma = -12345;
  s.power_mw = -1254800; /* 1254.8 W */
  ui_format_model(&s, 600, false, false, &m);
  TEST_ASSERT_EQ_STR(m.i_str, "12.345");
  TEST_ASSERT_EQ_STR(m.p_str, "1254.8");
  TEST_ASSERT_EQ_STR(m.tile1, "<<<");
  TEST_ASSERT_EQ_STR(m.tile2, "");
  TEST_ASSERT_EQ_STR(m.tile3, "");

  /* Custom otp_01c = 450 (45.0C) -> temp_01c = 460 must turn COLOR_RED */
  s.temp_01c = 460;
  ui_format_model(&s, 450, false, false, &m);
  TEST_ASSERT_EQ_U32(m.temp_color, COLOR_RED);

  /* Resistance and uptime helpers */
  char rbuf[12], ubuf[12];
  ui_fmt_resistance(0U, true, rbuf);
  TEST_ASSERT_EQ_STR(rbuf, "OPEN");
  ui_fmt_resistance(240U, false, rbuf);
  TEST_ASSERT_EQ_STR(rbuf, "240mR");
  ui_fmt_resistance(3125U, false, rbuf);
  TEST_ASSERT_EQ_STR(rbuf, "3.12R");
  ui_fmt_resistance(1200000U, false, rbuf);
  TEST_ASSERT_EQ_STR(rbuf, "1.2k");
  ui_fmt_uptime(3725U, ubuf);
  TEST_ASSERT_EQ_STR(ubuf, "01:02:05");

  /* Astra fixed-point Q8 exponential easing tests */
  int32_t pos = ASTRA_Q8(0);
  int32_t trg = ASTRA_Q8(100);
  TEST_ASSERT(astra_ease_step(&pos, trg, ASTRA_GAIN_FAST));
  TEST_ASSERT(pos > ASTRA_Q8(30) && pos < trg);
  int32_t prev_step = pos;
  TEST_ASSERT(astra_ease_step(&pos, trg, ASTRA_GAIN_FAST));
  TEST_ASSERT((pos - prev_step) < prev_step); /* exponential deceleration */
  for (int k = 0; k < 40; k++) {
    (void)astra_ease_step(&pos, trg, ASTRA_GAIN_FAST);
  }
  TEST_ASSERT(pos == trg);
  TEST_ASSERT(!astra_ease_step(&pos, trg, ASTRA_GAIN_FAST));

  /* Negative direction convergence (no overshoot) */
  pos = ASTRA_Q8(50);
  trg = ASTRA_Q8(-24);
  for (int k = 0; k < 40; k++) {
    (void)astra_ease_step(&pos, trg, ASTRA_GAIN_SELECTOR);
    TEST_ASSERT(pos >= trg);
  }
  TEST_ASSERT(pos == trg);

  /* Snap threshold */
  pos = ASTRA_Q8(10) - ASTRA_SNAP_Q8;
  TEST_ASSERT(astra_ease_step(&pos, ASTRA_Q8(10), ASTRA_GAIN_MED));
  TEST_ASSERT(pos == ASTRA_Q8(10));

  /* Animation speed gain scaling */
  TEST_ASSERT_EQ_U32(astra_scale_gain(ASTRA_GAIN_FAST, 0U), ASTRA_GAIN_FAST);
  TEST_ASSERT(astra_scale_gain(ASTRA_GAIN_FAST, 1U) > ASTRA_GAIN_FAST);
  TEST_ASSERT(astra_scale_gain(ASTRA_GAIN_FAST, 1U) <= 220U);
  TEST_ASSERT(astra_scale_gain(ASTRA_GAIN_STAR, 2U) < ASTRA_GAIN_STAR);
  TEST_ASSERT(astra_scale_gain(10U, 2U) >= 24U);

  TEST_SUMMARY("test_ui_format");
}
