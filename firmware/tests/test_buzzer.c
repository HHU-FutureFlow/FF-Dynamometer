#include <stdbool.h>
#include <stdint.h>
#include "buzzer.h"
#include "test_assert.h"

int main(void) {
  /* Duty cycle safety cap (<= 45% for R14 = 22 Ohm) */
  TEST_ASSERT_EQ_U32(buzzer_vol_to_duty(BUZ_VOL_NORMAL), 25U);
  TEST_ASSERT_EQ_U32(buzzer_vol_to_duty(BUZ_VOL_LOW), 10U);
  TEST_ASSERT_EQ_U32(buzzer_vol_to_duty(BUZ_VOL_HIGH), 45U);
  TEST_ASSERT_EQ_U32(buzzer_vol_to_duty(99U), 25U);

  /* Every sound effect must produce at least one audible tone within its cycle */
  for (uint8_t s = 0U; s < BUZ_SND_COUNT; s++) {
    uint16_t f0 = 0U;
    uint32_t cyc = 0U;
    buzzer_eval_pattern(s, 0U, &f0, &cyc);
    TEST_ASSERT(cyc > 0U);
    bool heard = false;
    for (uint32_t t = 0U; t < cyc; t += 10U) {
      uint16_t f = 0U;
      buzzer_eval_pattern(s, t, &f, NULL);
      if (f > 0U) {
        TEST_ASSERT(f >= 1000U && f <= 5000U);
        heard = true;
      }
    }
    TEST_ASSERT(heard);
  }

  /* Siren sweeps up then down */
  uint16_t f_start = 0U, f_mid = 0U, f_end = 0U;
  buzzer_eval_pattern(BUZ_SND_SIREN, 0U, &f_start, NULL);
  buzzer_eval_pattern(BUZ_SND_SIREN, 400U, &f_mid, NULL);
  buzzer_eval_pattern(BUZ_SND_SIREN, 700U, &f_end, NULL);
  TEST_ASSERT(f_mid > f_start && f_end < f_mid);

  /* Double beep has on-off-on-off rhythm */
  BuzzerState_t st;
  buzzer_state_init(&st);
  buzzer_state_step(&st, false, BUZ_SND_DOUBLE, BUZ_VOL_NORMAL, 10U);
  TEST_ASSERT_EQ_U32(st.out_freq_hz, 0U);
  TEST_ASSERT_EQ_U32(st.out_duty_pct, 0U);

  buzzer_state_step(&st, true, BUZ_SND_DOUBLE, BUZ_VOL_HIGH, 10U);
  TEST_ASSERT_EQ_U32(st.out_freq_hz, BUZ_RESONANT_HZ);
  TEST_ASSERT_EQ_U32(st.out_duty_pct, 45U);

  buzzer_state_step(&st, true, BUZ_SND_DOUBLE, BUZ_VOL_HIGH, 120U);
  TEST_ASSERT_EQ_U32(st.out_freq_hz, 0U); /* gap at t=120ms */

  buzzer_state_step(&st, true, BUZ_SND_DOUBLE, BUZ_VOL_HIGH, 80U);
  TEST_ASSERT_EQ_U32(st.out_freq_hz, BUZ_RESONANT_HZ); /* 2nd beep at t=200ms */

  /* Alarm stop immediately silences */
  buzzer_state_step(&st, false, BUZ_SND_DOUBLE, BUZ_VOL_HIGH, 10U);
  TEST_ASSERT_EQ_U32(st.out_freq_hz, 0U);
  TEST_ASSERT_EQ_U32(st.out_duty_pct, 0U);

  /* Preview plays one full cycle then auto-stops even with alarm_active=false */
  buzzer_state_preview(&st, BUZ_SND_CONTINUOUS, BUZ_VOL_LOW);
  TEST_ASSERT(st.preview_active);
  TEST_ASSERT_EQ_U32(st.out_freq_hz, BUZ_RESONANT_HZ);
  TEST_ASSERT_EQ_U32(st.out_duty_pct, 10U);
  buzzer_state_step(&st, false, BUZ_SND_DOUBLE, BUZ_VOL_HIGH, 150U);
  TEST_ASSERT(st.preview_active);
  TEST_ASSERT_EQ_U32(st.out_freq_hz, 0U); /* off tail of 200ms cycle */
  buzzer_state_step(&st, false, BUZ_SND_DOUBLE, BUZ_VOL_HIGH, 60U);
  TEST_ASSERT(!st.preview_active);
  TEST_ASSERT_EQ_U32(st.out_freq_hz, 0U);
  TEST_ASSERT_EQ_U32(st.out_duty_pct, 0U);

  TEST_SUMMARY("test_buzzer");
}
