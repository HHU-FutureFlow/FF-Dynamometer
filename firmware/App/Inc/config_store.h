/**
 * @file config_store.h
 * @brief Dual-sector A/B ping-pong device configuration storage (CRC32).
 */
#ifndef CONFIG_STORE_H
#define CONFIG_STORE_H

#include "fw_layout.h"
#include "w25q80.h"

void config_defaults(DeviceConfig_t *cfg);
int  config_load(const FlashDev_t *dev, DeviceConfig_t *cfg);
int  config_save(const FlashDev_t *dev, DeviceConfig_t *cfg);

#endif /* CONFIG_STORE_H */
