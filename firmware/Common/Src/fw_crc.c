#include "fw_crc.h"

uint32_t fw_crc32_update(uint32_t crc, const uint8_t *data, size_t len) {
  for (size_t i = 0; i < len; i++) {
    crc ^= (uint32_t)data[i];
    for (uint8_t b = 0; b < 8U; b++) {
      uint32_t mask = (uint32_t)(-(int32_t)(crc & 1U));
      crc = (crc >> 1U) ^ (0xEDB88320UL & mask);
    }
  }
  return crc;
}

uint32_t fw_crc32(const uint8_t *data, size_t len) {
  return fw_crc32_update(0xFFFFFFFFUL, data, len) ^ 0xFFFFFFFFUL;
}

uint16_t fw_crc16_ccitt(const uint8_t *data, size_t len) {
  uint16_t crc = 0xFFFFU;
  for (size_t i = 0; i < len; i++) {
    crc ^= (uint16_t)((uint16_t)data[i] << 8U);
    for (uint8_t b = 0; b < 8U; b++) {
      if (crc & 0x8000U) {
        crc = (uint16_t)((crc << 1U) ^ 0x1021U);
      } else {
        crc = (uint16_t)(crc << 1U);
      }
    }
  }
  return crc;
}
