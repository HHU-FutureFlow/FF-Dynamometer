#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "bl_ota.h"
#include "fw_crc.h"
#include "fw_layout.h"
#include "test_assert.h"

static uint8_t g_ext_flash[W25Q_TOTAL_SIZE];
static uint8_t g_int_flash[64U * 1024U];

static int mock_ext_read(uint32_t addr, uint8_t *buf, size_t len) {
  if (addr + len > sizeof(g_ext_flash)) return -1;
  memcpy(buf, &g_ext_flash[addr], len);
  return 0;
}

static int mock_ext_write(uint32_t addr, const uint8_t *buf, size_t len) {
  if (addr + len > sizeof(g_ext_flash)) return -1;
  for (size_t i = 0; i < len; i++) {
    g_ext_flash[addr + i] &= buf[i]; /* NOR flash AND semantics */
  }
  return 0;
}

static int mock_ext_erase_4k(uint32_t addr) {
  if ((addr % W25Q_SECTOR_SIZE) != 0 || addr + W25Q_SECTOR_SIZE > sizeof(g_ext_flash)) return -1;
  memset(&g_ext_flash[addr], 0xFF, W25Q_SECTOR_SIZE);
  return 0;
}

static int mock_int_erase_1k(uint32_t addr) {
  if (addr < APP_FLASH_ORIGIN || addr >= INT_FLASH_END || (addr % INT_FLASH_PAGE_SIZE) != 0) return -1;
  memset(&g_int_flash[addr - BL_FLASH_ORIGIN], 0xFF, INT_FLASH_PAGE_SIZE);
  return 0;
}

static int mock_int_write_hw(uint32_t addr, uint16_t hw) {
  if (addr < APP_FLASH_ORIGIN || addr + 2U > INT_FLASH_END || (addr & 1U) != 0) return -1;
  uint32_t off = addr - BL_FLASH_ORIGIN;
  g_int_flash[off] &= (uint8_t)(hw & 0xFFU);
  g_int_flash[off + 1U] &= (uint8_t)(hw >> 8U);
  return 0;
}

static int mock_int_read(uint32_t addr, uint8_t *buf, size_t len) {
  if (addr < BL_FLASH_ORIGIN || addr + len > INT_FLASH_END) return -1;
  memcpy(buf, &g_int_flash[addr - BL_FLASH_ORIGIN], len);
  return 0;
}

static const BlFlashOps_t g_ops = {
    .ext_read = mock_ext_read,
    .ext_write = mock_ext_write,
    .ext_erase_4k = mock_ext_erase_4k,
    .int_erase_1k = mock_int_erase_1k,
    .int_write_halfword = mock_int_write_hw,
    .int_read = mock_int_read,
};

static void reset_mems(void) {
  memset(g_ext_flash, 0xFF, sizeof(g_ext_flash));
  memset(g_int_flash, 0xAA, sizeof(g_int_flash));
}

static void stage_ota_image(const uint8_t *img, uint32_t size, uint32_t crc_override, bool bad_crc) {
  mock_ext_erase_4k(W25Q_OTA_HDR_ADDR);
  for (uint32_t a = 0; a < size; a += W25Q_SECTOR_SIZE) {
    mock_ext_erase_4k(W25Q_OTA_IMG_ADDR + a);
  }
  mock_ext_write(W25Q_OTA_IMG_ADDR, img, size);
  OtaHeader_t hdr = {
      .magic = OTA_MAGIC,
      .version = FW_VERSION_U32 + 1U,
      .image_size = size,
      .image_crc32 = bad_crc ? crc_override : fw_crc32(img, size),
      .state = OTA_STATE_STAGED,
      .header_crc32 = 0U,
  };
  hdr.header_crc32 = fw_crc32((const uint8_t *)&hdr, offsetof(OtaHeader_t, header_crc32));
  mock_ext_write(W25Q_OTA_HDR_ADDR, (const uint8_t *)&hdr, sizeof(hdr));
}

int main(void) {
  /* Test 1: blank external flash -> no-op, internal flash untouched */
  reset_mems();
  TEST_ASSERT_EQ_I32(bl_ota_process(&g_ops), 0);
  TEST_ASSERT_EQ_U32(g_int_flash[APP_FLASH_ORIGIN - BL_FLASH_ORIGIN], 0xAAU);

  /* Test 2: valid 8 KB + 3 bytes (odd size!) staged image -> updates internal flash & marks DONE */
  reset_mems();
  uint8_t new_app[8195];
  for (size_t i = 0; i < sizeof(new_app); i++) {
    new_app[i] = (uint8_t)((i * 37U + 13U) & 0xFFU);
  }
  stage_ota_image(new_app, (uint32_t)sizeof(new_app), 0U, false);
  TEST_ASSERT_EQ_I32(bl_ota_process(&g_ops), 0);
  TEST_ASSERT(memcmp(&g_int_flash[APP_FLASH_ORIGIN - BL_FLASH_ORIGIN], new_app, sizeof(new_app)) == 0);
  OtaHeader_t hdr_after;
  mock_ext_read(W25Q_OTA_HDR_ADDR, (uint8_t *)&hdr_after, sizeof(hdr_after));
  TEST_ASSERT(bl_ota_header_valid(&hdr_after));
  TEST_ASSERT_EQ_U32(hdr_after.state, OTA_STATE_DONE);

  /* Test 3: corrupt image CRC -> marks FAIL, existing app untouched */
  reset_mems();
  stage_ota_image(new_app, 1024U, 0xDEADBEEFU, true);
  TEST_ASSERT(bl_ota_process(&g_ops) < 0);
  TEST_ASSERT_EQ_U32(g_int_flash[APP_FLASH_ORIGIN - BL_FLASH_ORIGIN], 0xAAU);
  mock_ext_read(W25Q_OTA_HDR_ADDR, (uint8_t *)&hdr_after, sizeof(hdr_after));
  TEST_ASSERT(bl_ota_header_valid(&hdr_after));
  TEST_ASSERT_EQ_U32(hdr_after.state, OTA_STATE_FAIL);

  /* Test 4: invalid image_size (0 or > APP_MAX_SIZE) -> rejected safely */
  reset_mems();
  stage_ota_image(new_app, 0U, 0U, false);
  TEST_ASSERT(bl_ota_process(&g_ops) < 0);
  reset_mems();
  OtaHeader_t oversized = {
      .magic = OTA_MAGIC,
      .version = 1U,
      .image_size = APP_MAX_SIZE + 4U,
      .image_crc32 = 0U,
      .state = OTA_STATE_STAGED,
      .header_crc32 = 0U,
  };
  oversized.header_crc32 = fw_crc32((const uint8_t *)&oversized, offsetof(OtaHeader_t, header_crc32));
  mock_ext_write(W25Q_OTA_HDR_ADDR, (const uint8_t *)&oversized, sizeof(oversized));
  TEST_ASSERT(bl_ota_process(&g_ops) < 0);

  /* Test 5: App vector validation */
  TEST_ASSERT(bl_app_vector_valid(0x20005000UL, 0x080010C1UL));
  TEST_ASSERT(!bl_app_vector_valid(0xFFFFFFFFUL, 0xFFFFFFFFUL));
  TEST_ASSERT(!bl_app_vector_valid(0x20005000UL, 0x08000501UL)); /* inside BL */
  TEST_ASSERT(!bl_app_vector_valid(0x1FFF0000UL, 0x080010C1UL)); /* outside RAM */

  TEST_SUMMARY("test_bl_ota");
}
