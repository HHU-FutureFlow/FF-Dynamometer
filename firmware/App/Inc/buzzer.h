/**
 * @file buzzer.h
 * @brief Passive buzzer PWM driver (PB10 via TIM3 IRQ) and alarm sound effects.
 */
#ifndef BUZZER_H
#define BUZZER_H

#include <stdbool.h>
#include <stdint.h>

/* Sound effect presets (persisted in DeviceConfig_t.buzzer_sound) */
#define BUZ_SND_DOUBLE      0U /* Classic double-beep @ 2731 Hz */
#define BUZ_SND_CONTINUOUS  1U /* Urgent rapid pulse @ 2731 Hz */
#define BUZ_SND_SIREN       2U /* Rising-falling siren 1900..3500 Hz */
#define BUZ_SND_CHIRP       3U /* Triple ascending chirp */
#define BUZ_SND_PULSE       4U /* Slow gentle pulse @ 2200 Hz */
#define BUZ_SND_SOS         5U /* Morse SOS pattern @ 2731 Hz */
#define BUZ_SND_HI_LO       6U /* Alternating two-tone 2900/2100 Hz */
#define BUZ_SND_COUNT       7U

/* Volume presets mapped to safe PWM duty cycles (<= 45% for R14 = 22 Ohm) */
#define BUZ_VOL_NORMAL      0U /* 25% duty (default) */
#define BUZ_VOL_LOW         1U /* 10% duty (quiet) */
#define BUZ_VOL_HIGH        2U /* 45% duty (loud) */

#define BUZ_RESONANT_HZ     2731U /* DET402 SMD passive buzzer resonant peak */

typedef struct {
  bool     alarm_playing;
  bool     preview_active;
  uint8_t  active_sound;
  uint8_t  preview_sound;
  uint8_t  preview_vol;
  uint32_t elapsed_ms;
  uint16_t out_freq_hz;
  uint8_t  out_duty_pct;
} BuzzerState_t;

uint8_t buzzer_vol_to_duty(uint8_t vol);
void    buzzer_eval_pattern(uint8_t sound_id, uint32_t t_ms,
                            uint16_t *out_freq_hz, uint32_t *out_cycle_ms);

void buzzer_state_init(BuzzerState_t *st);
void buzzer_state_preview(BuzzerState_t *st, uint8_t sound_id, uint8_t vol);
void buzzer_state_step(BuzzerState_t *st, bool alarm_active,
                       uint8_t sound_id, uint8_t vol, uint32_t dt_ms);

#ifndef HOST_TEST
void buzzer_init(void);
void buzzer_preview(uint8_t sound_id, uint8_t vol);
void buzzer_step(bool alarm_active, uint8_t sound_id, uint8_t vol, uint32_t dt_ms);
void buzzer_tim3_irq_handler(void);
#endif

#endif /* BUZZER_H */
