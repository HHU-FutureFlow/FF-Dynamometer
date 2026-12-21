#include "key_input.h"
#include <string.h>

void key_input_init(KeyInput_t *k) {
  if (!k) return;
  memset(k, 0, sizeof(*k));
}

KeyEvent_t key_input_step(KeyInput_t *k, uint8_t raw_mask, uint32_t dt_ms) {
  if (!k) return KEY_EVT_NONE;
  uint8_t m = (uint8_t)(raw_mask & (KEY_MASK_1 | KEY_MASK_2));
  if (dt_ms > 200U) dt_ms = 200U;

  /* 1. Debounce */
  if (m != k->debounced) {
    if (m != k->cand) {
      k->cand = m;
      k->cand_ms = (uint16_t)dt_ms;
    } else {
      uint32_t total = (uint32_t)k->cand_ms + dt_ms;
      k->cand_ms = (total > 65535U) ? 65535U : (uint16_t)total;
    }
    if (k->cand_ms >= KEY_DEBOUNCE_MS) {
      k->debounced = m;
      k->cand_ms = 0U;
    }
  } else {
    k->cand = m;
    k->cand_ms = 0U;
  }

  uint8_t cur = k->debounced;
  KeyEvent_t evt = KEY_EVT_NONE;

  /* Ignore keys already asserted at power-on until fully released once
   * (prevents stuck/floating/miswired pins from firing COMBO_LONG after 1s). */
  if (!k->boot_checked) {
    k->boot_checked = true;
    if (m != 0U) {
      k->boot_guard = true;
    }
  }
  if (k->boot_guard) {
    if (cur == 0U && m == 0U) {
      k->boot_guard = false;
    }
    return KEY_EVT_NONE;
  }

  /* 2. Combo handling: once both keys are down, suppress single-key events until full release */
  if (cur == (KEY_MASK_1 | KEY_MASK_2)) {
    if (!k->combo_active) {
      k->combo_active = true;
      k->combo_fired = false;
      k->combo_ms = 0U;
      k->pressed[0] = false;
      k->pressed[1] = false;
      k->long_fired[0] = false;
      k->long_fired[1] = false;
      k->held_ms[0] = 0U;
      k->held_ms[1] = 0U;
    } else if (!k->combo_fired) {
      uint32_t total = (uint32_t)k->combo_ms + dt_ms;
      k->combo_ms = (total > 65535U) ? 65535U : (uint16_t)total;
      if (k->combo_ms >= KEY_COMBO_LONG_MS) {
        k->combo_fired = true;
        evt = KEY_EVT_COMBO_LONG;
      }
    }
    return evt;
  }

  if (k->combo_active) {
    if (cur == 0U) {
      k->combo_active = false;
      k->combo_fired = false;
      k->combo_ms = 0U;
    }
    return KEY_EVT_NONE;
  }

  /* 3. Individual KEY1 / KEY2 short & long detection */
  for (uint8_t i = 0U; i < 2U; i++) {
    uint8_t bit = (uint8_t)(1U << i);
    bool down = ((cur & bit) != 0U);
    if (down) {
      if (!k->pressed[i]) {
        k->pressed[i] = true;
        k->long_fired[i] = false;
        k->held_ms[i] = 0U;
      } else if (!k->long_fired[i]) {
        uint32_t total = (uint32_t)k->held_ms[i] + dt_ms;
        k->held_ms[i] = (total > 65535U) ? 65535U : (uint16_t)total;
        if (k->held_ms[i] >= KEY_LONG_MS) {
          k->long_fired[i] = true;
          if (evt == KEY_EVT_NONE) {
            evt = (i == 0U) ? KEY_EVT_KEY1_LONG : KEY_EVT_KEY2_LONG;
          }
        }
      }
    } else if (k->pressed[i]) {
      if (!k->long_fired[i] && evt == KEY_EVT_NONE) {
        evt = (i == 0U) ? KEY_EVT_KEY1_SHORT : KEY_EVT_KEY2_SHORT;
      }
      k->pressed[i] = false;
      k->long_fired[i] = false;
      k->held_ms[i] = 0U;
    }
  }

  return evt;
}
