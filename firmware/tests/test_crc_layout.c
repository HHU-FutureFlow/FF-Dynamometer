#include <stddef.h>
#include <stdint.h>
#include "fw_crc.h"
#include "fw_layout.h"
#include "test_assert.h"

int main(void) {
  TEST_ASSERT_EQ_U32((uint32_t)sizeof(OtaHeader_t), 24U);
  TEST_ASSERT_EQ_U32((uint32_t)sizeof(DeviceConfig_t), 64U);
  TEST_ASSERT_EQ_U32((uint32_t)sizeof(HistRecord_t), 16U);

  TEST_ASSERT_EQ_U32((uint32_t)offsetof(OtaHeader_t, header_crc32), 20U);
  TEST_ASSERT_EQ_U32((uint32_t)offsetof(DeviceConfig_t, boot_anim_flags), 47U);
  TEST_ASSERT_EQ_U32((uint32_t)offsetof(DeviceConfig_t, ui_anim_flags), 48U);
  TEST_ASSERT_EQ_U32((uint32_t)offsetof(DeviceConfig_t, anim_speed), 49U);
  TEST_ASSERT_EQ_U32((uint32_t)offsetof(DeviceConfig_t, boot_anim_hold), 50U);
  TEST_ASSERT_EQ_U32((uint32_t)offsetof(DeviceConfig_t, uvp_mv), 51U);
  TEST_ASSERT_EQ_U32((uint32_t)offsetof(DeviceConfig_t, opp_mw), 53U);
  TEST_ASSERT_EQ_U32((uint32_t)offsetof(DeviceConfig_t, buzzer_flags), 57U);
  TEST_ASSERT_EQ_U32((uint32_t)offsetof(DeviceConfig_t, buzzer_sound), 58U);
  TEST_ASSERT_EQ_U32((uint32_t)offsetof(DeviceConfig_t, buzzer_volume), 59U);
  TEST_ASSERT_EQ_U32((uint32_t)offsetof(DeviceConfig_t, crc32), 60U);

  const uint8_t msg[] = "123456789";
  TEST_ASSERT_EQ_U32(fw_crc32(msg, 9U), 0xCBF43926U);
  TEST_ASSERT_EQ_U32(fw_crc16_ccitt(msg, 9U), 0x29B1U);

  /* Incremental CRC32 split across boundaries */
  uint32_t c = 0xFFFFFFFFU;
  c = fw_crc32_update(c, msg, 3U);
  c = fw_crc32_update(c, msg + 3U, 4U);
  c = fw_crc32_update(c, msg + 7U, 2U);
  c ^= 0xFFFFFFFFU;
  TEST_ASSERT_EQ_U32(c, 0xCBF43926U);

  TEST_SUMMARY("test_crc_layout");
}
