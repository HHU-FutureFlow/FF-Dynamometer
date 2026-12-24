#include "config_store.h"
#include "fw_crc.h"
#include <stdbool.h>
#include <string.h>

#define CFG_PAYLOAD_OFF offsetof(DeviceConfig_t, shunt_uohm)
#define CFG_PAYLOAD_LEN (offsetof(DeviceConfig_t, crc32) - CFG_PAYLOAD_OFF)

static bool config_is_valid(const DeviceConfig_t *cfg) {
  if (!cfg || cfg->magic != CFG_MAGIC) return false;
  uint32_t crc = fw_crc32((const uint8_t *)cfg, offsetof(DeviceConfig_t, crc32));
  return crc == cfg->crc32;
}

static bool slot_is_erased(const uint8_t *buf, size_t len) {
  for (size_t i = 0U; i < len; i++) {
    if (buf[i] != 0xFFU) return false;
  }
  return true;
}

static bool config_payload_equal(const DeviceConfig_t *a, const DeviceConfig_t *b) {
  return memcmp((const uint8_t *)a + CFG_PAYLOAD_OFF,
                (const uint8_t *)b + CFG_PAYLOAD_OFF,
                CFG_PAYLOAD_LEN) == 0;
}

typedef struct {
  bool           has_valid;
  uint16_t       next_free;
  DeviceConfig_t latest;
} CfgSectorScan_t;

/* Scan all 64-byte slots in a 4 KB sector for the highest-seq valid record and
 * the next append-only free slot (skipping any torn/non-erased slots). */
static int scan_sector(const FlashDev_t *dev, uint32_t base_addr, CfgSectorScan_t *out) {
  memset(out, 0, sizeof(*out));
  DeviceConfig_t tmp;
  uint16_t last_used = 0U;
  bool any_used = false;

  for (uint16_t slot = 0U; slot < W25Q_CFG_SLOTS_PER_SECTOR; slot++) {
    uint32_t addr = base_addr + ((uint32_t)slot * sizeof(DeviceConfig_t));
    if (dev->read(addr, (uint8_t *)&tmp, sizeof(tmp)) != 0) {
      return -1;
    }
    if (config_is_valid(&tmp)) {
      any_used = true;
      last_used = slot;
      if (!out->has_valid || tmp.seq >= out->latest.seq) {
        out->latest = tmp;
        out->has_valid = true;
      }
    } else if (!slot_is_erased((const uint8_t *)&tmp, sizeof(tmp))) {
      any_used = true;
      last_used = slot;
    }
  }

  out->next_free = any_used ? (uint16_t)(last_used + 1U) : 0U;
  return 0;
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
  CfgSectorScan_t sa, sb;
  bool ok_a = (scan_sector(dev, W25Q_CFG_A_ADDR, &sa) == 0) && sa.has_valid;
  bool ok_b = (scan_sector(dev, W25Q_CFG_B_ADDR, &sb) == 0) && sb.has_valid;

  if (ok_a && ok_b) {
    *cfg = (sa.latest.seq >= sb.latest.seq) ? sa.latest : sb.latest;
    return 0;
  }
  if (ok_a) {
    *cfg = sa.latest;
    return 0;
  }
  if (ok_b) {
    *cfg = sb.latest;
    return 0;
  }
  config_defaults(cfg);
  return 0;
}

int config_save(const FlashDev_t *dev, DeviceConfig_t *cfg) {
  if (!dev || !cfg) return -1;
  while (dev->is_busy()) {}

  CfgSectorScan_t sa, sb;
  bool read_a = (scan_sector(dev, W25Q_CFG_A_ADDR, &sa) == 0);
  bool read_b = (scan_sector(dev, W25Q_CFG_B_ADDR, &sb) == 0);
  if (!read_a && !read_b) return -1;

  bool has_cur = false;
  bool cur_is_a = true;
  if (read_a && sa.has_valid && read_b && sb.has_valid) {
    has_cur = true;
    cur_is_a = (sa.latest.seq >= sb.latest.seq);
  } else if (read_a && sa.has_valid) {
    has_cur = true;
    cur_is_a = true;
  } else if (read_b && sb.has_valid) {
    has_cur = true;
    cur_is_a = false;
  }

  const CfgSectorScan_t *cur = cur_is_a ? &sa : &sb;
  const CfgSectorScan_t *alt = cur_is_a ? &sb : &sa;
  uint32_t cur_base = cur_is_a ? W25Q_CFG_A_ADDR : W25Q_CFG_B_ADDR;
  uint32_t alt_base = cur_is_a ? W25Q_CFG_B_ADDR : W25Q_CFG_A_ADDR;

  /* Skip Flash write/erase completely when persisted payload is identical */
  if (has_cur && config_payload_equal(cfg, &cur->latest)) {
    *cfg = cur->latest;
    return 0;
  }

  uint32_t next_seq = 1U;
  uint32_t target_addr = W25Q_CFG_A_ADDR;
  bool need_erase = (sa.next_free != 0U) || !read_a;

  if (has_cur) {
    next_seq = cur->latest.seq + 1U;
    if (cur->next_free < W25Q_CFG_SLOTS_PER_SECTOR) {
      /* Append inside active sector without erasing (64 slots per 4 KB sector) */
      target_addr = cur_base + ((uint32_t)cur->next_free * sizeof(DeviceConfig_t));
      need_erase = false;
    } else {
      /* Active sector full: roll over to alternate sector (skip erase if already virgin) */
      target_addr = alt_base;
      bool alt_read_ok = cur_is_a ? read_b : read_a;
      need_erase = !alt_read_ok || (alt->next_free != 0U);
    }
  }

  cfg->magic = CFG_MAGIC;
  cfg->seq = next_seq;
  cfg->crc32 = fw_crc32((const uint8_t *)cfg, offsetof(DeviceConfig_t, crc32));

  if (need_erase) {
    if (dev->sector_erase_start(target_addr) != 0) return -1;
    while (dev->is_busy()) {}
  }
  if (dev->page_prog(target_addr, (const uint8_t *)cfg, sizeof(*cfg)) != 0) {
    return -1;
  }

  /* Verify written slot via read-back */
  DeviceConfig_t verify;
  if (dev->read(target_addr, (uint8_t *)&verify, sizeof(verify)) != 0 ||
      memcmp(&verify, cfg, sizeof(verify)) != 0) {
    return -1;
  }
  return 0;
}
