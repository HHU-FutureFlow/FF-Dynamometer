/**
 * @file ui_anim.h
 * @brief Fixed-point Q8 exponential easing engine ported from oled-ui-astra.
 *
 * Mirrors astra::Animation::move() nonlinear damping without pulling in
 * software floating-point routines on Cortex-M3.
 */
#ifndef UI_ANIM_H
#define UI_ANIM_H

#include <stdbool.h>
#include <stdint.h>

#define ASTRA_Q8_SHIFT      8
#define ASTRA_Q8_ONE        256
#define ASTRA_Q8(x)         ((int32_t)(x) * ASTRA_Q8_ONE)

/* Target frame interval (~30 FPS) for non-blocking animation ticks */
#define ASTRA_FRAME_MS      33U

/* Q8 damping gains tuned for 33 ms ticks (equivalent to Astra 70..90 @120Hz) */
#define ASTRA_GAIN_FAST     112U /* ~44%/frame: page pips, corner brackets, popups */
#define ASTRA_GAIN_SELECTOR  96U /* ~38%/frame: list selector highlight & scroll */
#define ASTRA_GAIN_MED       84U /* ~33%/frame: text slide, divider unfold */
#define ASTRA_GAIN_BAR       76U /* ~30%/frame: progress / backlight sliders */
#define ASTRA_GAIN_STAR      68U /* ~27%/frame: boot starfield & horizon curtain */

/* Snap threshold: 0.75 px in Q8 */
#define ASTRA_SNAP_Q8       192

/**
 * @brief Scale an easing gain according to ANIM_SPEED_* preset (0=normal, 1=fast, 2=slow).
 */
static inline uint8_t astra_scale_gain(uint8_t base_gain, uint8_t speed_mode) {
  if (speed_mode == 1U) {
    uint32_t g = ((uint32_t)base_gain * 3U + 1U) / 2U;
    return (g > 220U) ? 220U : (uint8_t)g;
  }
  if (speed_mode == 2U) {
    uint32_t g = ((uint32_t)base_gain * 2U + 1U) / 3U;
    return (g < 24U) ? 24U : (uint8_t)g;
  }
  return base_gain;
}

static inline int32_t astra_round_q8(int32_t q8) {
  return (q8 >= 0) ? ((q8 + 128) >> ASTRA_Q8_SHIFT)
                   : -(((-q8) + 128) >> ASTRA_Q8_SHIFT);
}

static inline int32_t astra_abs_i32(int32_t v) {
  return (v < 0) ? -v : v;
}

/**
 * @brief Advance an eased Q8 coordinate one step toward trg_q8.
 * @return true if *pos_q8 changed, false if already settled at target.
 */
static inline bool astra_ease_step(int32_t *pos_q8, int32_t trg_q8, uint8_t gain_q8) {
  int32_t diff = trg_q8 - *pos_q8;
  if (diff == 0) return false;

  int32_t abs_d = astra_abs_i32(diff);
  if (abs_d <= ASTRA_SNAP_Q8) {
    *pos_q8 = trg_q8;
    return true;
  }

  int32_t step = (diff > 0) ? ((diff * (int32_t)gain_q8) >> ASTRA_Q8_SHIFT)
                            : -(((-diff) * (int32_t)gain_q8) >> ASTRA_Q8_SHIFT);
  if (step == 0) {
    step = (diff > 0) ? 1 : -1;
  }
  *pos_q8 += step;
  return true;
}

/**
 * @brief Advance an eased Q8 coordinate with explicit snap threshold.
 */
static inline bool astra_ease_step_snap(int32_t *pos_q8, int32_t trg_q8,
                                        uint8_t gain_q8, int32_t snap_q8) {
  int32_t diff = trg_q8 - *pos_q8;
  if (diff == 0) return false;

  int32_t abs_d = astra_abs_i32(diff);
  if (abs_d <= snap_q8) {
    *pos_q8 = trg_q8;
    return true;
  }

  int32_t step = (diff > 0) ? ((diff * (int32_t)gain_q8) >> ASTRA_Q8_SHIFT)
                            : -(((-diff) * (int32_t)gain_q8) >> ASTRA_Q8_SHIFT);
  if (step == 0) {
    step = (diff > 0) ? 1 : -1;
  }
  *pos_q8 += step;
  return true;
}

#endif /* UI_ANIM_H */
