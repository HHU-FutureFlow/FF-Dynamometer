#include "config_store.h"
#include "fw_crc.h"
#include <stdbool.h>
#include <string.h>

static bool config_is_valid(const DeviceConfig_t *cfg) {
  if (!cfg || cfg->magic != CFG_MAGIC) return false;
  uint32_t crc = fw_crc32((const uint8_t *)cfg, offsetof(DeviceConfig_t, crc32));
  return crc == cfg->crc32;
}

void config_defaults(DeviceConfig_t *cfg) {
  memset(cfg, 0, sizeof(*cfg));
  cfg->magic = CFG_MAGIC;
  cfg->seq = 0U;
  cfg->shunt_uohm = 500U;
  cfg->v_gain_ppm = 1000000U;
  cfg->v_offset_mv = 0;
  cfg->i_gain_ppm = 1000000U;
  cfg->i_offset_ma = 0;
  cfg->ovp_mv = 34000U;
  cfg->ocp_ma = 30000U;
  cfg->otp_01c = 600;
  cfg->vp_min_mv = 10000U;
  cfg->vp_max_mv = 29200U;
  cfg->backlight_pct = 100U;
  cfg->lcd_rotation = 0U;
  cfg->lcd_invert = 1U;
  cfg->lcd_bgr = 0U;
  cfg->boot_anim_disable = 0U;
  cfg->uvp_mv = 0U;
  cfg->opp_mw = 1000000U;
  cfg->buzzer_flags = 0U;
  cfg->buzzer_sound = 0U;
  cfg->buzzer_volume = 0U;
  cfg->crc32 = fw_crc32((const uint8_t *)cfg, offsetof(DeviceConfig_t, crc32));
}

int config_load(const FlashDev_t *dev, DeviceConfig_t *cfg) {
  if (!dev || !cfg) return -1;
  DeviceConfig_t a, b;
  bool va = (dev->read(W25Q_CFG_A_ADDR, (uint8_t *)&a, sizeof(a)) == 0) && config_is_valid(&a);
  bool vb = (dev->read(W25Q_CFG_B_ADDR, (uint8_t *)&b, sizeof(b)) == 0) && config_is_valid(&b);

  if (va && vb) {
    *cfg = (a.seq >= b.seq) ? a : b;
    return 0;
  }
  if (va) {
    *cfg = a;
    return 0;
  }
  if (vb) {
    *cfg = b;
    return 0;
  }
  config_defaults(cfg);
  return 0;
}

int config_save(const FlashDev_t *dev, DeviceConfig_t *cfg) {
  if (!dev || !cfg) return -1;
  while (dev->is_busy()) {}

  DeviceConfig_t a, b;
  bool va = (dev->read(W25Q_CFG_A_ADDR, (uint8_t *)&a, sizeof(a)) == 0) && config_is_valid(&a);
  bool vb = (dev->read(W25Q_CFG_B_ADDR, (uint8_t *)&b, sizeof(b)) == 0) && config_is_valid(&b);

  uint32_t next_seq = 1U;
  uint32_t target_addr = W25Q_CFG_A_ADDR;

  if (va && vb) {
    if (a.seq >= b.seq) {
      next_seq = a.seq + 1U;
      target_addr = W25Q_CFG_B_ADDR;
    } else {
      next_seq = b.seq + 1U;
      target_addr = W25Q_CFG_A_ADDR;
    }
  } else if (va) {
    next_seq = a.seq + 1U;
    target_addr = W25Q_CFG_B_ADDR;
  } else if (vb) {
    next_seq = b.seq + 1U;
    target_addr = W25Q_CFG_A_ADDR;
  }

  cfg->magic = CFG_MAGIC;
  cfg->seq = next_seq;
  cfg->crc32 = fw_crc32((const uint8_t *)cfg, offsetof(DeviceConfig_t, crc32));

  if (dev->sector_erase_start(target_addr) != 0) return -1;
  while (dev->is_busy()) {}
  return dev->page_prog(target_addr, (const uint8_t *)cfg, sizeof(*cfg));
}
