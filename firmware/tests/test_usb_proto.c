#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "config_store.h"
#include "fw_crc.h"
#include "fw_layout.h"
#include "hist_logger.h"
#include "meter_engine.h"
#include "test_assert.h"
#include "usb_proto.h"

static uint8_t g_w25q[W25Q_TOTAL_SIZE];
static uint8_t g_tx_buf[2048];
static size_t  g_tx_len = 0;
static bool    g_reset_called = false;
static bool    g_energy_reset_called = false;
static bool    g_buz_test_called = false;
static bool    g_cfg_saved_called = false;
static uint8_t g_buz_test_snd = 0xFFU;
static uint8_t g_buz_test_vol = 0xFFU;
static DeviceConfig_t g_cfg;
static HistLogger_t g_log;
static MeterSnapshot_t g_live_snap;

static int sim_read(uint32_t addr, uint8_t *buf, size_t len) {
  if (addr + len > sizeof(g_w25q)) return -1;
  memcpy(buf, &g_w25q[addr], len);
  return 0;
}
static int sim_page_prog(uint32_t addr, const uint8_t *buf, size_t len) {
  if (addr + len > sizeof(g_w25q) || len == 0 || len > W25Q_PAGE_SIZE) return -1;
  for (size_t i = 0; i < len; i++) g_w25q[addr + i] &= buf[i];
  return 0;
}
static int sim_erase_start(uint32_t addr) {
  if ((addr % W25Q_SECTOR_SIZE) != 0 || addr + W25Q_SECTOR_SIZE > sizeof(g_w25q)) return -1;
  memset(&g_w25q[addr], 0xFF, W25Q_SECTOR_SIZE);
  return 0;
}
static bool sim_is_busy(void) { return false; }
static uint32_t sim_jedec(void) { return 0xEF4014UL; }

static const FlashDev_t g_dev = {
    .read = sim_read,
    .page_prog = sim_page_prog,
    .sector_erase_start = sim_erase_start,
    .is_busy = sim_is_busy,
    .jedec_id = sim_jedec,
};

static bool    g_tx_busy = false;

static bool mock_tx_is_busy(void) {
  return g_tx_busy;
}

static int mock_tx(const uint8_t *data, size_t len) {
  if (g_tx_len + len > sizeof(g_tx_buf)) return -1;
  memcpy(&g_tx_buf[g_tx_len], data, len);
  g_tx_len += len;
  return 0;
}

static void mock_get_live(MeterSnapshot_t *snap, uint32_t *uptime_100ms, uint8_t *keys_raw) {
  *snap = g_live_snap;
  *uptime_100ms = 42U;
  *keys_raw = 0x03U;
}

static void mock_apply_cfg(const DeviceConfig_t *cfg) {
  g_cfg = *cfg;
}

static void mock_on_cfg_saved(void) {
  g_cfg_saved_called = true;
}

static void mock_energy_reset(void) {
  g_energy_reset_called = true;
}

static void mock_buzzer_test(uint8_t sound_id, uint8_t volume) {
  g_buz_test_called = true;
  g_buz_test_snd = sound_id;
  g_buz_test_vol = volume;
}

static void mock_request_reset(void) {
  g_reset_called = true;
}

static size_t build_frame(uint8_t cmd, const uint8_t *payload, uint16_t len, uint8_t *out) {
  out[0] = 0xAAU;
  out[1] = 0x55U;
  out[2] = cmd;
  out[3] = (uint8_t)(len & 0xFFU);
  out[4] = (uint8_t)(len >> 8U);
  if (len > 0U && payload) memcpy(&out[5], payload, len);
  uint16_t crc = fw_crc16_ccitt(&out[2], (size_t)len + 3U);
  out[5U + len] = (uint8_t)(crc & 0xFFU);
  out[6U + len] = (uint8_t)(crc >> 8U);
  return (size_t)len + 7U;
}

static uint16_t rd_u16(const uint8_t *p) {
  return (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8U);
}
static uint32_t rd_u32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8U) | ((uint32_t)p[2] << 16U) | ((uint32_t)p[3] << 24U);
}

int main(void) {
  memset(g_w25q, 0xFF, sizeof(g_w25q));
  config_defaults(&g_cfg);
  hist_init(&g_log, &g_dev);
  memset(&g_live_snap, 0, sizeof(g_live_snap));
  g_live_snap.voltage_mv = 12345U;
  g_live_snap.current_ma = -2500;
  g_live_snap.power_mw = -30862;
  g_live_snap.ui_state = METER_STATE_CAU;
  g_live_snap.badge_code = METER_BADGE_OC;
  g_live_snap.vp_pct = 67U;
  g_live_snap.v_min_mv = 11200U;
  g_live_snap.v_max_mv = 12900U;
  g_live_snap.i_max_ma = 4200U;
  g_live_snap.p_max_mw = 51000U;
  g_live_snap.p_avg_mw = 28500U;
  g_live_snap.t_max_01c = 415;
  g_live_snap.session_s = 3661U;

  UsbProtoOps_t ops = {
      .flash = &g_dev,
      .hist = &g_log,
      .cfg = &g_cfg,
      .tx_send = mock_tx,
      .tx_is_busy = mock_tx_is_busy,
      .get_live = mock_get_live,
      .apply_cfg = mock_apply_cfg,
      .on_cfg_saved = mock_on_cfg_saved,
      .energy_reset = mock_energy_reset,
      .buzzer_test = mock_buzzer_test,
      .request_reset = mock_request_reset,
      .uid96 = {0x11, 0x22, 0x33},
  };
  UsbProto_t proto;
  usb_proto_init(&proto, &ops);
  proto.ui_page = 2U;
  proto.ui_sub_packed = (uint8_t)(1U | (3U << 2U) | 0x10U | (4U << 5U));
  proto.ui_meta = USB_UI_META_CFG_DIRTY | USB_UI_META_TOAST_ACTIVE | USB_UI_META_FLASH_OK;
  proto.toast_code = USB_TOAST_SAVED;

  uint8_t pkt[320];

  /* 1. GET_INFO */
  g_tx_len = 0U;
  size_t n = build_frame(USB_CMD_GET_INFO, NULL, 0U, pkt);
  usb_proto_feed_rx(&proto, pkt, n);
  usb_proto_poll(&proto);
  TEST_ASSERT(g_tx_len == 7U + 32U);
  TEST_ASSERT_EQ_U32(g_tx_buf[2], USB_CMD_GET_INFO | 0x80U);
  TEST_ASSERT_EQ_U32(g_tx_buf[5], USB_ST_OK);
  /* jedec_id at rsp payload offset 19..21 (frame offset 24..26) */
  uint32_t jedec = (uint32_t)g_tx_buf[5 + 19] | ((uint32_t)g_tx_buf[5 + 20] << 8U) |
                   ((uint32_t)g_tx_buf[5 + 21] << 16U);
  TEST_ASSERT_EQ_U32(jedec, 0xEF4014UL);

  /* 2. Fragmented + leading noise (ending with 0xAA!) + coalesced frames */
  g_tx_len = 0U;
  uint8_t noise_and_two[64];
  noise_and_two[0] = 0x11U;
  noise_and_two[1] = 0xAAU;
  noise_and_two[2] = 0xAAU; /* Sync must still lock onto noise_and_two[2..3] = AA 55! */
  size_t f1_len = build_frame(USB_CMD_GET_LIVE, NULL, 0U, &noise_and_two[2]);
  uint8_t en = 1U;
  size_t f2_len = build_frame(USB_CMD_STREAM_CTRL, &en, 1U, &noise_and_two[2 + f1_len]);
  size_t total_rx = 2U + f1_len + f2_len;
  usb_proto_feed_rx(&proto, noise_and_two, 5U);
  usb_proto_poll(&proto);
  TEST_ASSERT_EQ_U32((uint32_t)g_tx_len, 0U); /* Not complete yet */
  usb_proto_feed_rx(&proto, &noise_and_two[5], total_rx - 5U);
  usb_proto_poll(&proto);
  TEST_ASSERT_EQ_U32((uint32_t)g_tx_len, (7U + USB_LIVE_EXT_LEN) + (7U + 1U));
  TEST_ASSERT_EQ_U32(g_tx_buf[2], USB_CMD_GET_LIVE | 0x80U);
  TEST_ASSERT_EQ_U32(g_tx_buf[5], USB_ST_OK);
  TEST_ASSERT_EQ_U32(rd_u16(&g_tx_buf[5 + 5]), 12345U); /* voltage_mv */
  TEST_ASSERT_EQ_U32(g_tx_buf[5 + 32], 2U); /* ui_page */
  TEST_ASSERT_EQ_U32(g_tx_buf[5 + 33], proto.ui_sub_packed);
  TEST_ASSERT_EQ_U32((g_tx_buf[5 + 34] >> USB_UI_META_STATE_SHIFT) & 0x03U, METER_STATE_CAU);
  TEST_ASSERT_EQ_U32(g_tx_buf[5 + 35], METER_BADGE_OC);
  TEST_ASSERT_EQ_U32(g_tx_buf[5 + 36], 67U);
  TEST_ASSERT_EQ_U32(rd_u16(&g_tx_buf[5 + 37]), 11200U);
  TEST_ASSERT_EQ_U32(rd_u16(&g_tx_buf[5 + 39]), 12900U);
  TEST_ASSERT_EQ_U32(rd_u32(&g_tx_buf[5 + 41]), 4200U);
  TEST_ASSERT_EQ_U32(rd_u32(&g_tx_buf[5 + 45]), 51000U);
  TEST_ASSERT_EQ_U32(rd_u32(&g_tx_buf[5 + 49]), 28500U);
  TEST_ASSERT_EQ_U32(rd_u16(&g_tx_buf[5 + 53]), 415U);
  TEST_ASSERT_EQ_U32(rd_u32(&g_tx_buf[5 + 55]), 3661U);
  TEST_ASSERT_EQ_U32(g_tx_buf[5 + 59], USB_TOAST_SAVED);
  TEST_ASSERT_EQ_U32(g_tx_buf[7 + USB_LIVE_EXT_LEN + 2], USB_CMD_STREAM_CTRL | 0x80U);
  TEST_ASSERT(proto.stream_enabled);

  /* 3. Bad CRC frame -> BAD_CRC response and clean recovery */
  g_tx_len = 0U;
  n = build_frame(USB_CMD_GET_INFO, NULL, 0U, pkt);
  pkt[n - 1U] ^= 0xFFU;
  usb_proto_feed_rx(&proto, pkt, n);
  usb_proto_poll(&proto);
  TEST_ASSERT_EQ_U32((uint32_t)g_tx_len, 8U);
  TEST_ASSERT_EQ_U32(g_tx_buf[5], USB_ST_BAD_CRC);

  /* 4. CFG_SET valid & invalid length */
  g_tx_len = 0U;
  g_cfg_saved_called = false;
  uint8_t bad_cfg[10] = {0};
  n = build_frame(USB_CMD_CFG_SET, bad_cfg, 10U, pkt);
  usb_proto_feed_rx(&proto, pkt, n);
  usb_proto_poll(&proto);
  TEST_ASSERT_EQ_U32(g_tx_buf[5], USB_ST_BAD_PARAM);
  TEST_ASSERT(!g_cfg_saved_called);
  TEST_ASSERT((proto.ui_meta & USB_UI_META_CFG_DIRTY) != 0U);

  g_tx_len = 0U;
  DeviceConfig_t new_cfg = g_cfg;
  new_cfg.backlight_pct = 55U;
  new_cfg.boot_anim_disable = 1U;
  new_cfg.boot_anim_flags = BOOT_ANIM_DIS_CURTAIN;
  new_cfg.ui_anim_flags = UI_ANIM_DIS_LIST | UI_ANIM_DIS_SLIDE;
  new_cfg.anim_speed = ANIM_SPEED_SLOW;
  new_cfg.boot_anim_hold = BOOT_HOLD_LONG;
  n = build_frame(USB_CMD_CFG_SET, (const uint8_t *)&new_cfg, sizeof(new_cfg), pkt);
  usb_proto_feed_rx(&proto, pkt, n);
  usb_proto_poll(&proto);
  TEST_ASSERT_EQ_U32(g_tx_buf[5], USB_ST_OK);
  TEST_ASSERT(g_cfg_saved_called);
  TEST_ASSERT((proto.ui_meta & USB_UI_META_CFG_DIRTY) == 0U);
  TEST_ASSERT_EQ_U32(g_cfg.backlight_pct, 55U);
  TEST_ASSERT_EQ_U32(g_cfg.boot_anim_disable, 1U);
  TEST_ASSERT_EQ_U32(g_cfg.boot_anim_flags, BOOT_ANIM_DIS_CURTAIN);
  TEST_ASSERT_EQ_U32(g_cfg.ui_anim_flags, UI_ANIM_DIS_LIST | UI_ANIM_DIS_SLIDE);
  TEST_ASSERT_EQ_U32(g_cfg.anim_speed, ANIM_SPEED_SLOW);
  TEST_ASSERT_EQ_U32(g_cfg.boot_anim_hold, BOOT_HOLD_LONG);

  /* 5. Full OTA flow (600 bytes = 2*256 + 88) */
  uint8_t ota_img[600];
  for (size_t i = 0; i < sizeof(ota_img); i++) ota_img[i] = (uint8_t)(i ^ 0x5AU);
  uint32_t ota_crc = fw_crc32(ota_img, sizeof(ota_img));
  uint8_t beg[12];
  uint32_t sz = sizeof(ota_img), ver = 0x00010100UL;
  memcpy(&beg[0], &sz, 4U);
  memcpy(&beg[4], &ota_crc, 4U);
  memcpy(&beg[8], &ver, 4U);

  g_tx_len = 0U;
  n = build_frame(USB_CMD_OTA_BEGIN, beg, 12U, pkt);
  usb_proto_feed_rx(&proto, pkt, n);
  usb_proto_poll(&proto);
  TEST_ASSERT_EQ_U32(g_tx_buf[5], USB_ST_OK);

  for (uint32_t off = 0U; off < sz; off += 256U) {
    uint16_t chunk = (sz - off > 256U) ? 256U : (uint16_t)(sz - off);
    uint8_t dp[260];
    memcpy(&dp[0], &off, 4U);
    memcpy(&dp[4], &ota_img[off], chunk);
    g_tx_len = 0U;
    n = build_frame(USB_CMD_OTA_DATA, dp, (uint16_t)(4U + chunk), pkt);
    usb_proto_feed_rx(&proto, pkt, n);
    usb_proto_poll(&proto);
    TEST_ASSERT_EQ_U32(g_tx_buf[5], USB_ST_OK);
    TEST_ASSERT_EQ_U32(rd_u32(&g_tx_buf[6]), off + chunk);
  }

  g_tx_len = 0U;
  n = build_frame(USB_CMD_OTA_COMMIT, NULL, 0U, pkt);
  usb_proto_feed_rx(&proto, pkt, n);
  usb_proto_poll(&proto);
  TEST_ASSERT_EQ_U32(g_tx_buf[5], USB_ST_OK);
  TEST_ASSERT(g_reset_called);

  OtaHeader_t hdr;
  sim_read(W25Q_OTA_HDR_ADDR, (uint8_t *)&hdr, sizeof(hdr));
  TEST_ASSERT_EQ_U32(hdr.magic, OTA_MAGIC);
  TEST_ASSERT_EQ_U32(hdr.state, OTA_STATE_STAGED);
  TEST_ASSERT_EQ_U32(hdr.image_crc32, ota_crc);
  TEST_ASSERT_EQ_U32(hdr.image_size, sz);

  /* 6. Live stream drops cleanly when tx_is_busy() == true (prevents 20ms stall) */
  g_tx_len = 0U;
  g_tx_busy = true;
  usb_proto_send_live(&proto, &g_live_snap, 100U, 1U, 0U);
  TEST_ASSERT_EQ_U32((uint32_t)g_tx_len, 0U);
  g_tx_busy = false;
  usb_proto_send_live(&proto, &g_live_snap, 101U, 2U, 0U);
  TEST_ASSERT_EQ_U32((uint32_t)g_tx_len, 7U + USB_LIVE_EXT_LEN);

  /* 7. BUZZER_TEST command (valid 2B payload & invalid length) */
  g_tx_len = 0U;
  uint8_t buz_pl[2] = {3U, 2U};
  n = build_frame(USB_CMD_BUZZER_TEST, buz_pl, 2U, pkt);
  usb_proto_feed_rx(&proto, pkt, n);
  usb_proto_poll(&proto);
  TEST_ASSERT_EQ_U32(g_tx_buf[5], USB_ST_OK);
  TEST_ASSERT(g_buz_test_called);
  TEST_ASSERT_EQ_U32(g_buz_test_snd, 3U);
  TEST_ASSERT_EQ_U32(g_buz_test_vol, 2U);

  g_tx_len = 0U;
  n = build_frame(USB_CMD_BUZZER_TEST, buz_pl, 1U, pkt);
  usb_proto_feed_rx(&proto, pkt, n);
  usb_proto_poll(&proto);
  TEST_ASSERT_EQ_U32(g_tx_buf[5], USB_ST_BAD_PARAM);

  TEST_SUMMARY("test_usb_proto");
}
