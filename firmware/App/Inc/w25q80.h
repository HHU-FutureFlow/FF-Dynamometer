/**
 * @file w25q80.h
 * @brief Winbond W25Q80 1 MB SPI NOR Flash driver (SPI2).
 */
#ifndef W25Q80_H
#define W25Q80_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
  int      (*read)(uint32_t addr, uint8_t *buf, size_t len);
  int      (*page_prog)(uint32_t addr, const uint8_t *buf, size_t len);
  int      (*sector_erase_start)(uint32_t addr);
  bool     (*is_busy)(void);
  uint32_t (*jedec_id)(void);
} FlashDev_t;

#ifndef HOST_TEST
#include "stm32f1xx_hal.h"
const FlashDev_t *w25q80_init_and_get_dev(SPI_HandleTypeDef *hspi);
#endif

#endif /* W25Q80_H */
