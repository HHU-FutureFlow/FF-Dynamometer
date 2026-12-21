#include <stdint.h>
#include "key_input.h"
#include "test_assert.h"

static KeyEvent_t hold_for(KeyInput_t *k, uint8_t mask, uint32_t total_ms) {
  KeyEvent_t last = KEY_EVT_NONE;
  for (uint32_t t = 0U; t < total_ms; t += 10U) {
    KeyEvent_t e = key_input_step(k, mask, 10U);
    if (e != KEY_EVT_NONE) last = e;
  }
  return last;
}

int main(void) {
  KeyInput_t k;
  key_input_init(&k);

  /* 1. Glitch shorter than debounce produces no event */
  TEST_ASSERT_EQ_U32(key_input_step(&k, KEY_MASK_1, 10U), KEY_EVT_NONE);
  TEST_ASSERT_EQ_U32(key_input_step(&k, 0U, 10U), KEY_EVT_NONE);
  TEST_ASSERT_EQ_U32(hold_for(&k, 0U, 50U), KEY_EVT_NONE);

  /* 2. KEY1 short press */
  TEST_ASSERT_EQ_U32(hold_for(&k, KEY_MASK_1, 100U), KEY_EVT_NONE);
  TEST_ASSERT_EQ_U32(hold_for(&k, 0U, 40U), KEY_EVT_KEY1_SHORT);

  /* 3. KEY2 long press fires once, no short press on release */
  TEST_ASSERT_EQ_U32(hold_for(&k, KEY_MASK_2, 750U), KEY_EVT_KEY2_LONG);
  TEST_ASSERT_EQ_U32(hold_for(&k, KEY_MASK_2, 300U), KEY_EVT_NONE);
  TEST_ASSERT_EQ_U32(hold_for(&k, 0U, 40U), KEY_EVT_NONE);

  /* 4. Combo KEY1+KEY2 long press fires COMBO_LONG and suppresses release shorts */
  TEST_ASSERT_EQ_U32(hold_for(&k, KEY_MASK_1 | KEY_MASK_2, 1050U), KEY_EVT_COMBO_LONG);
  TEST_ASSERT_EQ_U32(hold_for(&k, KEY_MASK_1, 60U), KEY_EVT_NONE);
  TEST_ASSERT_EQ_U32(hold_for(&k, 0U, 60U), KEY_EVT_NONE);

  /* 5. KEY1 long press */
  TEST_ASSERT_EQ_U32(hold_for(&k, KEY_MASK_1, 740U), KEY_EVT_KEY1_LONG);
  TEST_ASSERT_EQ_U32(hold_for(&k, 0U, 40U), KEY_EVT_NONE);

  /* 6. KEY2 short press */
  TEST_ASSERT_EQ_U32(hold_for(&k, KEY_MASK_2, 80U), KEY_EVT_NONE);
  TEST_ASSERT_EQ_U32(hold_for(&k, 0U, 40U), KEY_EVT_KEY2_SHORT);

  /* 7. Stuck-at-boot combo must NOT fire COMBO_LONG until released once */
  key_input_init(&k);
  TEST_ASSERT_EQ_U32(hold_for(&k, KEY_MASK_1 | KEY_MASK_2, 1500U), KEY_EVT_NONE);
  TEST_ASSERT_EQ_U32(hold_for(&k, 0U, 40U), KEY_EVT_NONE);
  TEST_ASSERT_EQ_U32(hold_for(&k, KEY_MASK_1, 80U), KEY_EVT_NONE);
  TEST_ASSERT_EQ_U32(hold_for(&k, 0U, 40U), KEY_EVT_KEY1_SHORT);

  TEST_SUMMARY("test_key_input");
}
