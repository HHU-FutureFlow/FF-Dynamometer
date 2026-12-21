/**
 * @file bl_ota.h
 * @brief Power-fail-safe W25Q80 OTA verification and internal Flash updater.
 */
#ifndef BL_OTA_H
#define BL_OTA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "fw_layout.h"

typedef struct {
  int (*ext_read)(uint32_t addr, uint8_t *buf, size_t len);
  int (*ext_write)(uint32_t addr, const uint8_t *buf, size_t len);
  int (*ext_erase_4k)(uint32_t addr);
  int (*int_erase_1k)(uint32_t addr);
  int (*int_write_halfword)(uint32_t addr, uint16_t hw);
  int (*int_read)(uint32_t addr, uint8_t *buf, size_t len);
} BlFlashOps_t;

bool bl_ota_header_valid(const OtaHeader_t *hdr);
int  bl_ota_process(const BlFlashOps_t *ops);
bool bl_app_vector_valid(uint32_t sp, uint32_t reset_vec);

#endif /* BL_OTA_H */
