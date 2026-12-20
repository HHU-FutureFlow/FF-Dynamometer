#include "bl_ota.h"
#include "fw_crc.h"

static uint32_t calc_hdr_crc(const OtaHeader_t *hdr) {
  return fw_crc32((const uint8_t *)hdr, offsetof(OtaHeader_t, header_crc32));
}

static int write_hdr_state(const BlFlashOps_t *ops, OtaHeader_t *hdr, uint32_t new_state) {
  hdr->state = new_state;
  hdr->header_crc32 = calc_hdr_crc(hdr);
  if (ops->ext_erase_4k(W25Q_OTA_HDR_ADDR) != 0) {
    return -1;
  }
  return ops->ext_write(W25Q_OTA_HDR_ADDR, (const uint8_t *)hdr, sizeof(*hdr));
}

bool bl_ota_header_valid(const OtaHeader_t *hdr) {
  if (!hdr || hdr->magic != OTA_MAGIC) {
    return false;
  }
  return calc_hdr_crc(hdr) == hdr->header_crc32;
}

bool bl_app_vector_valid(uint32_t sp, uint32_t reset_vec) {
  if (sp < 0x20000000UL || sp > 0x20005000UL) {
    return false;
  }
  if (reset_vec < APP_FLASH_ORIGIN || reset_vec >= INT_FLASH_END) {
    return false;
  }
  return (reset_vec & 1UL) != 0UL; /* Thumb bit must be set */
}

int bl_ota_process(const BlFlashOps_t *ops) {
  OtaHeader_t hdr;
  uint8_t buf[W25Q_PAGE_SIZE];

  if (!ops || !ops->ext_read || !ops->ext_write || !ops->ext_erase_4k ||
      !ops->int_erase_1k || !ops->int_write_halfword || !ops->int_read) {
    return -1;
  }

  if (ops->ext_read(W25Q_OTA_HDR_ADDR, (uint8_t *)&hdr, sizeof(hdr)) != 0) {
    return -1;
  }
  if (!bl_ota_header_valid(&hdr) || hdr.state != OTA_STATE_STAGED) {
    return 0; /* Nothing staged */
  }

  if (hdr.image_size == 0U || hdr.image_size > APP_MAX_SIZE) {
    (void)write_hdr_state(ops, &hdr, OTA_STATE_FAIL);
    return -2;
  }

  /* 1. Verify staged image CRC32 in external W25Q80 */
  uint32_t crc = 0xFFFFFFFFUL;
  uint32_t off = 0U;
  while (off < hdr.image_size) {
    uint32_t chunk = hdr.image_size - off;
    if (chunk > sizeof(buf)) {
      chunk = sizeof(buf);
    }
    if (ops->ext_read(W25Q_OTA_IMG_ADDR + off, buf, chunk) != 0) {
      return -3;
    }
    crc = fw_crc32_update(crc, buf, chunk);
    off += chunk;
  }
  crc ^= 0xFFFFFFFFUL;
  if (crc != hdr.image_crc32) {
    (void)write_hdr_state(ops, &hdr, OTA_STATE_FAIL);
    return -4;
  }

  /* 2. Erase required internal Flash pages */
  for (uint32_t page = 0U; page < hdr.image_size; page += INT_FLASH_PAGE_SIZE) {
    if (ops->int_erase_1k(APP_FLASH_ORIGIN + page) != 0) {
      return -5;
    }
  }

  /* 3. Copy external staging image to internal Flash */
  off = 0U;
  while (off < hdr.image_size) {
    uint32_t chunk = hdr.image_size - off;
    if (chunk > sizeof(buf)) {
      chunk = sizeof(buf);
    }
    if (ops->ext_read(W25Q_OTA_IMG_ADDR + off, buf, chunk) != 0) {
      return -6;
    }
    if ((chunk & 1U) != 0U) {
      buf[chunk] = 0xFFU;
      chunk++;
    }
    for (uint32_t i = 0U; i < chunk; i += 2U) {
      uint16_t hw = (uint16_t)buf[i] | (uint16_t)((uint16_t)buf[i + 1U] << 8U);
      if (ops->int_write_halfword(APP_FLASH_ORIGIN + off + i, hw) != 0) {
        return -7;
      }
    }
    off += (chunk > hdr.image_size - off) ? (hdr.image_size - off) : chunk;
  }

  /* 4. Read-back verify internal Flash against image_crc32 */
  crc = 0xFFFFFFFFUL;
  off = 0U;
  while (off < hdr.image_size) {
    uint32_t chunk = hdr.image_size - off;
    if (chunk > sizeof(buf)) {
      chunk = sizeof(buf);
    }
    if (ops->int_read(APP_FLASH_ORIGIN + off, buf, chunk) != 0) {
      return -8;
    }
    crc = fw_crc32_update(crc, buf, chunk);
    off += chunk;
  }
  crc ^= 0xFFFFFFFFUL;
  if (crc != hdr.image_crc32) {
    return -9; /* Keep STAGED so next boot retries */
  }

  /* 5. Mark DONE in W25Q80 */
  return write_hdr_state(ops, &hdr, OTA_STATE_DONE);
}
