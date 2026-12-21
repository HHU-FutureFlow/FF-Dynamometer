/**
 * @file key_input.h
 * @brief Dual-key debounce, short/long press, and combo state machine.
 */
#ifndef KEY_INPUT_H
#define KEY_INPUT_H

#include <stdbool.h>
#include <stdint.h>

#define KEY_MASK_1         0x01U
#define KEY_MASK_2         0x02U

#define KEY_DEBOUNCE_MS    20U
#define KEY_LONG_MS        700U
#define KEY_COMBO_LONG_MS  1000U

typedef enum {
  KEY_EVT_NONE = 0,
  KEY_EVT_KEY1_SHORT,
  KEY_EVT_KEY1_LONG,
  KEY_EVT_KEY2_SHORT,
  KEY_EVT_KEY2_LONG,
  KEY_EVT_COMBO_LONG,
} KeyEvent_t;

typedef struct {
  uint8_t  debounced;
  uint8_t  cand;
  uint16_t cand_ms;

  bool     pressed[2];
  bool     long_fired[2];
  uint16_t held_ms[2];

  bool     combo_active;
  bool     combo_fired;
  uint16_t combo_ms;

  bool     boot_checked;
  bool     boot_guard;
} KeyInput_t;

void key_input_init(KeyInput_t *k);
KeyEvent_t key_input_step(KeyInput_t *k, uint8_t raw_mask, uint32_t dt_ms);

#endif /* KEY_INPUT_H */
