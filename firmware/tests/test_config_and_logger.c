#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "config_store.h"
#include "fw_crc.h"
#include "fw_layout.h"
#include "hist_logger.h"
#include "test_assert.h"

static uint8_t g_w25q[W25Q_TOTAL_SIZE];
static int g_busy_polls = 0;
static uint32_t g_erase_count = 0;
static uint32_t g_prog_count = 0;

static int sim_read(uint32_t addr, uint8_t *buf, size_t len) {
  if (addr + len > sizeof(g_w25q)) return -1;
  memcpy(buf, &g_w25q[addr], len);
  return 0;
}

static int sim_page_prog(uint32_t addr, const uint8_t *buf, size_t len) {
  if (addr + len > sizeof(g_w25q) || len == 0 || len > W25Q_PAGE_SIZE) return -1;
  /* Assert no 256-byte page boundary crossing */
  if ((addr / W25Q_PAGE_SIZE) != ((addr + len - 1U) / W25Q_PAGE_SIZE)) return -2;
  for (size_t i = 0; i < len; i++) {
    g_w25q[addr + i] &= buf[i];
  }
  g_prog_count++;
  return 0;
}

static int sim_erase_start(uint32_t addr) {
  if ((addr % W25Q_SECTOR_SIZE) != 0 || addr + W25Q_SECTOR_SIZE > sizeof(g_w25q)) return -1;
  memset(&g_w25q[addr], 0xFF, W25Q_SECTOR_SIZE);
  g_busy_polls = 20; /* Simulate 20 poll cycles of erase WIP */
  g_erase_count++;
  return 0;
}

static bool sim_is_busy(void) {
  if (g_busy_polls > 0) {
    g_busy_polls--;
    return true;
  }
  return false;
}

static uint32_t sim_jedec(void) {
  return 0xEF4014UL;
}

static const FlashDev_t g_sim_dev = {
    .read = sim_read,
    .page_prog = sim_page_prog,
    .sector_erase_start = sim_erase_start,
    .is_busy = sim_is_busy,
    .jedec_id = sim_jedec,
};

static void reset_flash(void) {
  memset(g_w25q, 0xFF, sizeof(g_w25q));
  g_busy_polls = 0;
  g_erase_count = 0;
  g_prog_count = 0;
}

int main(void) {
  /* 1. Config store: defaults, ping-pong A/B save, corrupt fallback */
  reset_flash();
  DeviceConfig_t cfg;
  TEST_ASSERT_EQ_I32(config_load(&g_sim_dev, &cfg), 0);
  TEST_ASSERT_EQ_U32(cfg.shunt_uohm, 500U);
  TEST_ASSERT_EQ_U32(cfg.ocp_ma, 30000U);
  TEST_ASSERT_EQ_U32(cfg.ovp_mv, 34000U);
  TEST_ASSERT_EQ_I32(cfg.otp_01c, 600);
  TEST_ASSERT_EQ_U32(cfg.lcd_invert, 1U);
  TEST_ASSERT_EQ_U32(cfg.boot_anim_disable, 0U);
  TEST_ASSERT_EQ_U32(cfg.boot_anim_flags, 0U);
  TEST_ASSERT_EQ_U32(cfg.ui_anim_flags, 0U);
  TEST_ASSERT_EQ_U32(cfg.anim_speed, ANIM_SPEED_NORMAL);
  TEST_ASSERT_EQ_U32(cfg.boot_anim_hold, BOOT_HOLD_NORMAL);
  TEST_ASSERT_EQ_U32(cfg.uvp_mv, 0U);
  TEST_ASSERT_EQ_U32(cfg.opp_mw, 1000000U);
  TEST_ASSERT_EQ_U32(cfg.buzzer_flags, 0U);
  TEST_ASSERT_EQ_U32(cfg.buzzer_sound, 0U);
  TEST_ASSERT_EQ_U32(cfg.buzzer_volume, 0U);

  cfg.backlight_pct = 75U;
  cfg.boot_anim_disable = 1U;
  cfg.boot_anim_flags = BOOT_ANIM_DIS_STARS | BOOT_ANIM_DIS_SHIMMER;
  cfg.ui_anim_flags = UI_ANIM_DIS_WIPE | UI_ANIM_DIS_TOAST;
  cfg.anim_speed = ANIM_SPEED_FAST;
  cfg.boot_anim_hold = BOOT_HOLD_SHORT;
  cfg.uvp_mv = 10500U;
  cfg.opp_mw = 250000U;
  cfg.buzzer_flags = BUZ_DIS_OT | BUZ_DIS_UV;
  cfg.buzzer_sound = 3U;
  cfg.buzzer_volume = 2U;
  TEST_ASSERT_EQ_I32(config_save(&g_sim_dev, &cfg), 0);
  while (sim_is_busy()) {}
  uint32_t seq1 = cfg.seq;
  /* First write on virgin sector A must skip erase and use slot 0 */
  TEST_ASSERT_EQ_U32(g_erase_count, 0U);
  TEST_ASSERT_EQ_U32(g_prog_count, 1U);

  /* Saving identical payload must perform zero Flash writes and zero erases */
  TEST_ASSERT_EQ_I32(config_save(&g_sim_dev, &cfg), 0);
  TEST_ASSERT_EQ_U32(cfg.seq, seq1);
  TEST_ASSERT_EQ_U32(g_erase_count, 0U);
  TEST_ASSERT_EQ_U32(g_prog_count, 1U);

  /* Second changed save appends to slot 1 inside sector A (still 0 erases!) */
  cfg.backlight_pct = 42U;
  TEST_ASSERT_EQ_I32(config_save(&g_sim_dev, &cfg), 0);
  while (sim_is_busy()) {}
  TEST_ASSERT(cfg.seq == seq1 + 1U);
  TEST_ASSERT_EQ_U32(g_erase_count, 0U);
  TEST_ASSERT_EQ_U32(g_prog_count, 2U);

  DeviceConfig_t cfg2;
  TEST_ASSERT_EQ_I32(config_load(&g_sim_dev, &cfg2), 0);
  TEST_ASSERT_EQ_U32(cfg2.backlight_pct, 42U);
  TEST_ASSERT_EQ_U32(cfg2.boot_anim_disable, 1U);
  TEST_ASSERT_EQ_U32(cfg2.boot_anim_flags, BOOT_ANIM_DIS_STARS | BOOT_ANIM_DIS_SHIMMER);
  TEST_ASSERT_EQ_U32(cfg2.ui_anim_flags, UI_ANIM_DIS_WIPE | UI_ANIM_DIS_TOAST);
  TEST_ASSERT_EQ_U32(cfg2.anim_speed, ANIM_SPEED_FAST);
  TEST_ASSERT_EQ_U32(cfg2.boot_anim_hold, BOOT_HOLD_SHORT);
  TEST_ASSERT_EQ_U32(cfg2.uvp_mv, 10500U);
  TEST_ASSERT_EQ_U32(cfg2.opp_mw, 250000U);
  TEST_ASSERT_EQ_U32(cfg2.buzzer_flags, BUZ_DIS_OT | BUZ_DIS_UV);
  TEST_ASSERT_EQ_U32(cfg2.buzzer_sound, 3U);
  TEST_ASSERT_EQ_U32(cfg2.buzzer_volume, 2U);

  /* Corrupt newer slot (slot 1 in A when seq=2) -> must fall back to slot 0 (backlight=75) */
  g_w25q[W25Q_CFG_A_ADDR + sizeof(DeviceConfig_t) + 10U] ^= 0xFFU;
  TEST_ASSERT_EQ_I32(config_load(&g_sim_dev, &cfg2), 0);
  TEST_ASSERT_EQ_U32(cfg2.backlight_pct, 75U);
  TEST_ASSERT_EQ_U32(cfg2.boot_anim_disable, 1U);

  /* Next save skips torn slot 1 and writes cleanly to slot 2 without erasing */
  cfg2.backlight_pct = 33U;
  TEST_ASSERT_EQ_I32(config_save(&g_sim_dev, &cfg2), 0);
  TEST_ASSERT_EQ_U32(g_erase_count, 0U);
  TEST_ASSERT_EQ_U32(g_prog_count, 3U);
  DeviceConfig_t cfg_check;
  TEST_ASSERT_EQ_I32(config_load(&g_sim_dev, &cfg_check), 0);
  TEST_ASSERT_EQ_U32(cfg_check.backlight_pct, 33U);
  TEST_ASSERT_EQ_U32(cfg_check.seq, 2U);

  /* Fill remaining slots of sector A (slots 3..63) + roll over to virgin B (0 erases)
   * + fill B (slots 1..63) + wrap back to A (exactly 1 erase!) */
  reset_flash();
  config_defaults(&cfg);
  uint32_t expected_total = (W25Q_CFG_SLOTS_PER_SECTOR * 2U) + 1U; /* 129 writes */
  for (uint32_t i = 0U; i < expected_total; i++) {
    cfg.backlight_pct = (uint8_t)((i % 100U) + 1U);
    TEST_ASSERT_EQ_I32(config_save(&g_sim_dev, &cfg), 0);
  }
  TEST_ASSERT_EQ_U32(g_prog_count, expected_total);
  TEST_ASSERT_EQ_U32(g_erase_count, 1U); /* Only 1 erase across 129 distinct saves! */
  TEST_ASSERT_EQ_U32(cfg.seq, expected_total);
  TEST_ASSERT_EQ_I32(config_load(&g_sim_dev, &cfg2), 0);
  TEST_ASSERT_EQ_U32(cfg2.seq, expected_total);
  TEST_ASSERT_EQ_U32(cfg2.backlight_pct, (uint8_t)(((expected_total - 1U) % 100U) + 1U));

  /* Upgrade compatibility: legacy v1.4.1 single-slot A/B layout (seq 5 in A, seq 6 in B) */
  reset_flash();
  DeviceConfig_t leg_a, leg_b;
  config_defaults(&leg_a);
  leg_a.seq = 5U;
  leg_a.backlight_pct = 20U;
  leg_a.crc32 = fw_crc32((const uint8_t *)&leg_a, offsetof(DeviceConfig_t, crc32));
  config_defaults(&leg_b);
  leg_b.seq = 6U;
  leg_b.backlight_pct = 88U;
  leg_b.crc32 = fw_crc32((const uint8_t *)&leg_b, offsetof(DeviceConfig_t, crc32));
  memcpy(&g_w25q[W25Q_CFG_A_ADDR], &leg_a, sizeof(leg_a));
  memcpy(&g_w25q[W25Q_CFG_B_ADDR], &leg_b, sizeof(leg_b));
  TEST_ASSERT_EQ_I32(config_load(&g_sim_dev, &cfg2), 0);
  TEST_ASSERT_EQ_U32(cfg2.seq, 6U);
  TEST_ASSERT_EQ_U32(cfg2.backlight_pct, 88U);
  cfg2.backlight_pct = 91U;
  TEST_ASSERT_EQ_I32(config_save(&g_sim_dev, &cfg2), 0);
  TEST_ASSERT_EQ_U32(cfg2.seq, 7U);
  TEST_ASSERT_EQ_U32(g_erase_count, 0U); /* Appends to B slot 1 without erasing */
  /* Corrupt newer B slot 1 -> falls back cleanly to legacy B slot 0 (backlight=88) */
  g_w25q[W25Q_CFG_B_ADDR + sizeof(DeviceConfig_t) + 12U] ^= 0xFFU;
  TEST_ASSERT_EQ_I32(config_load(&g_sim_dev, &cfg_check), 0);
  TEST_ASSERT_EQ_U32(cfg_check.seq, 6U);
  TEST_ASSERT_EQ_U32(cfg_check.backlight_pct, 88U);

  /* 2. HistLogger: blank boot, push 20 samples, flush, read_seq */
  reset_flash();
  HistLogger_t log;
  hist_init(&log, &g_sim_dev);
  uint32_t oldest = 99, newest = 99, count = 99;
  hist_get_info(&log, &oldest, &newest, &count);
  TEST_ASSERT_EQ_U32(count, 0U);

  for (uint32_t i = 0; i < 20U; i++) {
    hist_push_sample(&log, i, (int32_t)(1000 + i), (uint16_t)(12000 + i), 250);
    hist_poll(&log);
  }
  TEST_ASSERT_EQ_I32(hist_flush(&log), 0);
  hist_get_info(&log, &oldest, &newest, &count);
  TEST_ASSERT_EQ_U32(oldest, 0U);
  TEST_ASSERT_EQ_U32(newest, 19U);
  TEST_ASSERT_EQ_U32(count, 20U);

  HistRecord_t out[15];
  uint8_t got = 0;
  TEST_ASSERT_EQ_I32(hist_read_seq(&log, 5U, out, 15U, &got), 0);
  TEST_ASSERT_EQ_U32(got, 15U);
  TEST_ASSERT_EQ_U32(out[0].seq, 5U);
  TEST_ASSERT_EQ_I32(out[0].current_ma, 1005);
  TEST_ASSERT_EQ_U32(out[14].seq, 19U);

  /* 3. Non-blocking erase overflow FIFO across sector boundary (256 records = 1 sector) */
  reset_flash();
  hist_init(&log, &g_sim_dev);
  /* Push 256 samples -> fills sector 0 cleanly */
  for (uint32_t i = 0; i < 256U; i++) {
    hist_push_sample(&log, i, (int32_t)i, 12000U, 300);
    for (int p = 0; p < 25; p++) hist_poll(&log);
  }
  /* Now cross into sector 1 while sector 1 erase holds is_busy()=true for 20 polls */
  for (uint32_t i = 256U; i < 276U; i++) {
    hist_push_sample(&log, i, (int32_t)i, 12000U, 300);
    hist_poll(&log); /* Only 1 poll per sample: busy stays true across several samples! */
  }
  /* Drain remaining polls */
  for (int p = 0; p < 40; p++) hist_poll(&log);
  TEST_ASSERT_EQ_I32(hist_flush(&log), 0);
  hist_get_info(&log, &oldest, &newest, &count);
  TEST_ASSERT_EQ_U32(count, 276U);
  TEST_ASSERT_EQ_U32(newest, 275U);
  TEST_ASSERT_EQ_I32(hist_read_seq(&log, 256U, out, 15U, &got), 0);
  TEST_ASSERT_EQ_U32(got, 15U);
  TEST_ASSERT_EQ_U32(out[0].seq, 256U);
  TEST_ASSERT_EQ_U32(out[14].seq, 270U);

  /* 4. Wrap-around past 238 sectors (238*256 + 40 = 60968) & boot recovery */
  reset_flash();
  hist_init(&log, &g_sim_dev);
  g_busy_polls = 0;
  uint32_t total = W25Q_LOG_SECTOR_COUNT * W25Q_LOG_RECORDS_PER_SECTOR + 40U;
  for (uint32_t i = 0; i < total; i++) {
    hist_push_sample(&log, i, (int32_t)(i - 100), 24000U, 350);
    if ((i % 16U) == 15U) {
      hist_poll(&log);
      while (sim_is_busy()) {}
      hist_poll(&log);
    }
  }
  TEST_ASSERT_EQ_I32(hist_flush(&log), 0);
  hist_get_info(&log, &oldest, &newest, &count);
  TEST_ASSERT_EQ_U32(oldest, 256U); /* Sector 0 was overwritten */
  TEST_ASSERT_EQ_U32(newest, total - 1U);
  TEST_ASSERT_EQ_U32(count, total - 256U);

  /* Reboot recovery from simulated flash */
  HistLogger_t log2;
  hist_init(&log2, &g_sim_dev);
  uint32_t o2 = 0, n2 = 0, c2 = 0;
  hist_get_info(&log2, &o2, &n2, &c2);
  TEST_ASSERT_EQ_U32(o2, 256U);
  TEST_ASSERT_EQ_U32(n2, total - 1U);
  TEST_ASSERT_EQ_U32(c2, total - 256U);
  TEST_ASSERT_EQ_I32(hist_read_seq(&log2, total - 5U, out, 10U, &got), 0);
  TEST_ASSERT_EQ_U32(got, 5U);
  TEST_ASSERT_EQ_U32(out[4].seq, total - 1U);

  TEST_SUMMARY("test_config_and_logger");
}
