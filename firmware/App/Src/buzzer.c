#include "buzzer.h"
#include <string.h>

#ifndef HOST_TEST
#include "board_pins.h"
#include "stm32f1xx.h"
#endif

uint8_t buzzer_vol_to_duty(uint8_t vol) {
  if (vol == BUZ_VOL_LOW) return 10U;
  if (vol == BUZ_VOL_HIGH) return 45U;
  return 25U;
}

void buzzer_eval_pattern(uint8_t sound_id, uint32_t t_ms,
                         uint16_t *out_freq_hz, uint32_t *out_cycle_ms) {
  uint16_t freq = 0U;
  uint32_t cyc = 1000U;
  if (sound_id >= BUZ_SND_COUNT) sound_id = BUZ_SND_DOUBLE;

  switch (sound_id) {
    case BUZ_SND_DOUBLE: {
      cyc = 1000U;
      uint32_t p = t_ms % cyc;
      if (p < 100U || (p >= 180U && p < 280U)) freq = BUZ_RESONANT_HZ;
      break;
    }
    case BUZ_SND_CONTINUOUS: {
      cyc = 200U;
      uint32_t p = t_ms % cyc;
      if (p < 120U) freq = BUZ_RESONANT_HZ;
      break;
    }
    case BUZ_SND_SIREN: {
      cyc = 900U;
      uint32_t p = t_ms % cyc;
      if (p < 400U) {
        freq = (uint16_t)(1900U + p * 4U);
      } else if (p < 800U) {
        freq = (uint16_t)(3500U - (p - 400U) * 4U);
      }
      break;
    }
    case BUZ_SND_CHIRP: {
      cyc = 900U;
      uint32_t p = t_ms % cyc;
      if (p < 70U) freq = 2200U;
      else if (p >= 110U && p < 180U) freq = BUZ_RESONANT_HZ;
      else if (p >= 220U && p < 310U) freq = 3300U;
      break;
    }
    case BUZ_SND_PULSE: {
      cyc = 1200U;
      uint32_t p = t_ms % cyc;
      if (p < 220U) freq = 2200U;
      break;
    }
    case BUZ_SND_SOS: {
      cyc = 2200U;
      uint32_t p = t_ms % cyc;
      /* ... --- ... */
      if (p < 80U || (p >= 140U && p < 220U) || (p >= 280U && p < 360U) ||
          (p >= 500U && p < 700U) || (p >= 760U && p < 960U) || (p >= 1020U && p < 1220U) ||
          (p >= 1360U && p < 1440U) || (p >= 1500U && p < 1580U) || (p >= 1640U && p < 1720U)) {
        freq = BUZ_RESONANT_HZ;
      }
      break;
    }
    case BUZ_SND_HI_LO: {
      cyc = 800U;
      uint32_t p = t_ms % cyc;
      freq = ((p / 200U) & 1U) ? 2100U : 2900U;
      break;
    }
    default:
      break;
  }

  if (out_freq_hz) *out_freq_hz = freq;
  if (out_cycle_ms) *out_cycle_ms = cyc;
}

void buzzer_state_init(BuzzerState_t *st) {
  if (!st) return;
  memset(st, 0, sizeof(*st));
}

void buzzer_state_preview(BuzzerState_t *st, uint8_t sound_id, uint8_t vol) {
  if (!st) return;
  st->preview_active = true;
  st->preview_sound = (sound_id < BUZ_SND_COUNT) ? sound_id : BUZ_SND_DOUBLE;
  st->preview_vol = vol;
  st->elapsed_ms = 0U;
  st->alarm_playing = false;

  uint16_t freq = 0U;
  buzzer_eval_pattern(st->preview_sound, 0U, &freq, NULL);
  st->out_freq_hz = freq;
  st->out_duty_pct = (freq > 0U) ? buzzer_vol_to_duty(vol) : 0U;
}

void buzzer_state_step(BuzzerState_t *st, bool alarm_active,
                       uint8_t sound_id, uint8_t vol, uint32_t dt_ms) {
  if (!st) return;
  if (dt_ms > 200U) dt_ms = 200U;
  if (sound_id >= BUZ_SND_COUNT) sound_id = BUZ_SND_DOUBLE;

  if (st->preview_active) {
    uint16_t freq = 0U;
    uint32_t cyc = 1000U;
    st->elapsed_ms += dt_ms;
    buzzer_eval_pattern(st->preview_sound, st->elapsed_ms, &freq, &cyc);
    if (st->elapsed_ms >= cyc) {
      st->preview_active = false;
      st->elapsed_ms = 0U;
      st->alarm_playing = false;
      st->out_freq_hz = 0U;
      st->out_duty_pct = 0U;
    } else {
      st->out_freq_hz = freq;
      st->out_duty_pct = (freq > 0U) ? buzzer_vol_to_duty(st->preview_vol) : 0U;
      return;
    }
  }

  if (!alarm_active) {
    st->alarm_playing = false;
    st->elapsed_ms = 0U;
    st->out_freq_hz = 0U;
    st->out_duty_pct = 0U;
    return;
  }

  uint16_t freq = 0U;
  uint32_t cyc = 1000U;
  if (!st->alarm_playing || st->active_sound != sound_id) {
    st->alarm_playing = true;
    st->active_sound = sound_id;
    st->elapsed_ms = 0U;
  } else {
    st->elapsed_ms += dt_ms;
  }
  buzzer_eval_pattern(sound_id, st->elapsed_ms, &freq, &cyc);
  if (st->elapsed_ms >= cyc) {
    st->elapsed_ms %= cyc;
  }
  st->out_freq_hz = freq;
  st->out_duty_pct = (freq > 0U) ? buzzer_vol_to_duty(vol) : 0U;
}

#ifndef HOST_TEST

static BuzzerState_t     g_buz_state;
static volatile uint8_t  g_buz_hw_active = 0U;
static volatile uint8_t  g_buz_pin_high = 0U;
static volatile uint16_t g_buz_high_us = 91U;
static volatile uint16_t g_buz_low_us = 275U;
static uint16_t          g_buz_last_freq = 0U;
static uint8_t           g_buz_last_duty = 0U;

static void buzzer_hw_apply(uint16_t freq_hz, uint8_t duty_pct) {
  if (freq_hz == g_buz_last_freq && duty_pct == g_buz_last_duty) {
    return;
  }
  g_buz_last_freq = freq_hz;
  g_buz_last_duty = duty_pct;

  if (freq_hz == 0U || duty_pct == 0U) {
    g_buz_hw_active = 0U;
    TIM3->CR1 &= ~TIM_CR1_CEN;
    TIM3->SR = (uint16_t)~TIM_SR_UIF;
    BUZZER_PORT->BRR = BUZZER_PIN;
    g_buz_pin_high = 0U;
    return;
  }

  if (freq_hz < 200U) freq_hz = 200U;
  if (freq_hz > 6000U) freq_hz = 6000U;
  if (duty_pct > 45U) duty_pct = 45U;

  uint32_t period_us = 1000000U / (uint32_t)freq_hz;
  uint32_t high_us = (period_us * (uint32_t)duty_pct) / 100U;
  if (high_us < 10U) high_us = 10U;
  if (high_us >= period_us - 10U) high_us = period_us - 10U;
  uint32_t low_us = period_us - high_us;

  g_buz_high_us = (uint16_t)high_us;
  g_buz_low_us = (uint16_t)low_us;

  if (!g_buz_hw_active) {
    g_buz_pin_high = 0U;
    BUZZER_PORT->BRR = BUZZER_PIN;
    TIM3->CNT = 0U;
    TIM3->ARR = (uint16_t)(low_us - 1U);
    TIM3->SR = (uint16_t)~TIM_SR_UIF;
    g_buz_hw_active = 1U;
    TIM3->CR1 |= TIM_CR1_CEN;
  }
}

void buzzer_init(void) {
  buzzer_state_init(&g_buz_state);
  g_buz_hw_active = 0U;
  g_buz_pin_high = 0U;
  g_buz_last_freq = 0U;
  g_buz_last_duty = 0U;

  /* PB10: Push-pull output 2 MHz (CRH bits [11:8] = 0x2), strictly LOW at idle */
  RCC->APB2ENR |= RCC_APB2ENR_IOPBEN;
  BUZZER_PORT->BRR = BUZZER_PIN;
  GPIOB->CRH = (GPIOB->CRH & ~(0x0FU << 8U)) | (0x02U << 8U);

  /* TIM3: 72 MHz / 72 = 1 MHz (1 us tick), lower priority than USB */
  RCC->APB1ENR |= RCC_APB1ENR_TIM3EN;
  TIM3->CR1 = 0U;
  TIM3->PSC = 71U;
  TIM3->ARR = 999U;
  TIM3->EGR = TIM_EGR_UG;
  TIM3->SR = (uint16_t)~TIM_SR_UIF;
  TIM3->DIER = TIM_DIER_UIE;
  NVIC_SetPriority(TIM3_IRQn, 3U);
  NVIC_EnableIRQ(TIM3_IRQn);
}

void buzzer_preview(uint8_t sound_id, uint8_t vol) {
  buzzer_state_preview(&g_buz_state, sound_id, vol);
  buzzer_hw_apply(g_buz_state.out_freq_hz, g_buz_state.out_duty_pct);
}

void buzzer_step(bool alarm_active, uint8_t sound_id, uint8_t vol, uint32_t dt_ms) {
  buzzer_state_step(&g_buz_state, alarm_active, sound_id, vol, dt_ms);
  buzzer_hw_apply(g_buz_state.out_freq_hz, g_buz_state.out_duty_pct);
}

void buzzer_tim3_irq_handler(void) {
  if ((TIM3->SR & TIM_SR_UIF) == 0U) return;
  TIM3->SR = (uint16_t)~TIM_SR_UIF;
  if (!g_buz_hw_active) {
    BUZZER_PORT->BRR = BUZZER_PIN;
    g_buz_pin_high = 0U;
    TIM3->CR1 &= ~TIM_CR1_CEN;
    return;
  }
  if (g_buz_pin_high) {
    BUZZER_PORT->BRR = BUZZER_PIN;
    g_buz_pin_high = 0U;
    TIM3->ARR = (uint16_t)(g_buz_low_us - 1U);
  } else {
    BUZZER_PORT->BSRR = BUZZER_PIN;
    g_buz_pin_high = 1U;
    TIM3->ARR = (uint16_t)(g_buz_high_us - 1U);
  }
}

#endif /* !HOST_TEST */
