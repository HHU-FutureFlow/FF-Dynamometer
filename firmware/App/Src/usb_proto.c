#include "usb_proto.h"
#include "fw_crc.h"
#include <string.h>

static void wr_u16(uint8_t *p, uint16_t v) {
  p[0] = (uint8_t)(v & 0xFFU);
  p[1] = (uint8_t)(v >> 8U);
}

static void wr_u32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)(v & 0xFFU);
  p[1] = (uint8_t)((v >> 8U) & 0xFFU);
  p[2] = (uint8_t)((v >> 16U) & 0xFFU);
  p[3] = (uint8_t)((v >> 24U) & 0xFFU);
}

static void wr_i32(uint8_t *p, int32_t v) {
  wr_u32(p, (uint32_t)v);
}

static uint32_t rd_u32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8U) |
         ((uint32_t)p[2] << 16U) | ((uint32_t)p[3] << 24U);
}

static void send_frame(UsbProto_t *p, uint8_t cmd, const uint8_t *payload, uint16_t len) {
  if (!p->ops.tx_send || len > USB_PROTO_MAX_PAYLOAD) return;
  p->tx_buf[0] = 0xAAU;
  p->tx_buf[1] = 0x55U;
  p->tx_buf[2] = cmd;
  p->tx_buf[3] = (uint8_t)(len & 0xFFU);
  p->tx_buf[4] = (uint8_t)(len >> 8U);
  if (len > 0U && payload) {
    memcpy(&p->tx_buf[5], payload, len);
  }
  uint16_t crc = fw_crc16_ccitt(&p->tx_buf[2], (size_t)len + 3U);
  p->tx_buf[5U + len] = (uint8_t)(crc & 0xFFU);
  p->tx_buf[6U + len] = (uint8_t)(crc >> 8U);
  (void)p->ops.tx_send(p->tx_buf, (size_t)len + 7U);
}

static void send_status(UsbProto_t *p, uint8_t req_cmd, uint8_t status) {
  send_frame(p, (uint8_t)(req_cmd | 0x80U), &status, 1U);
}

static void fill_live_payload(const UsbProto_t *p, uint8_t *dst, const MeterSnapshot_t *snap,
                              uint32_t uptime_100ms, uint32_t log_seq,
                              uint8_t keys_raw) {
  wr_u32(&dst[0], uptime_100ms);
  wr_u16(&dst[4], snap->voltage_mv);
  wr_u16(&dst[6], (uint16_t)snap->temp_01c);
  wr_i32(&dst[8], snap->current_ma);
  wr_i32(&dst[12], snap->power_mw);
  wr_u32(&dst[16], snap->mah);
  wr_u32(&dst[20], snap->mwh);
  wr_u32(&dst[24], log_seq);
  wr_u16(&dst[28], snap->status_flags);
  dst[30] = keys_raw;
  dst[31] = p->ui_page;

  /* Extension tail (rsp[33..60]) for full real-time sub-state & stats mirror */
  dst[32] = p->ui_sub_packed;
  dst[33] = (uint8_t)((p->ui_meta & (uint8_t)(~USB_UI_META_STATE_MASK)) |
                      (uint8_t)((snap->ui_state & 0x03U) << USB_UI_META_STATE_SHIFT));
  dst[34] = snap->badge_code;
  dst[35] = snap->vp_pct;
  wr_u16(&dst[36], snap->v_min_mv);
  wr_u16(&dst[38], snap->v_max_mv);
  wr_u32(&dst[40], snap->i_max_ma);
  wr_u32(&dst[44], snap->p_max_mw);
  wr_u32(&dst[48], snap->p_avg_mw);
  wr_u16(&dst[52], (uint16_t)snap->t_max_01c);
  wr_u32(&dst[54], snap->session_s);
  dst[58] = p->toast_code;
}

static int ext_write_split(const FlashDev_t *dev, uint32_t addr, const uint8_t *buf, size_t len) {
  size_t off = 0U;
  while (off < len) {
    uint32_t cur = addr + (uint32_t)off;
    size_t page_rem = W25Q_PAGE_SIZE - (cur % W25Q_PAGE_SIZE);
    size_t chunk = len - off;
    if (chunk > page_rem) chunk = page_rem;
    if (dev->page_prog(cur, buf + off, chunk) != 0) return -1;
    off += chunk;
  }
  return 0;
}

static void handle_frame(UsbProto_t *p) {
  uint8_t cmd = p->cur_cmd;
  uint16_t len = p->cur_len;
  const uint8_t *pl = &p->rx_buf[3];
  uint8_t rsp[USB_PROTO_MAX_PAYLOAD];
  uint8_t rcmd = (uint8_t)(cmd | 0x80U);

  switch (cmd) {
    case USB_CMD_GET_INFO: {
      if (len != 0U) { send_status(p, cmd, USB_ST_BAD_PARAM); return; }
      memset(rsp, 0, 32U);
      rsp[0] = USB_ST_OK;
      wr_u32(&rsp[1], FW_VERSION_U32);
      wr_u16(&rsp[5], BL_VERSION_U16);
      memcpy(&rsp[7], p->ops.uid96, 12U);
      uint32_t jedec = p->ops.flash ? p->ops.flash->jedec_id() : 0U;
      rsp[19] = (uint8_t)(jedec & 0xFFU);
      rsp[20] = (uint8_t)((jedec >> 8U) & 0xFFU);
      rsp[21] = (uint8_t)((jedec >> 16U) & 0xFFU);
      MeterSnapshot_t snap;
      uint32_t up = 0U;
      uint8_t keys = 0U;
      if (p->ops.get_live) p->ops.get_live(&snap, &up, &keys);
      rsp[22] = (uint8_t)(snap.status_flags & 0xFFU);
      uint32_t oldest = 0U, newest = 0U, cnt = 0U;
      if (p->ops.hist) hist_get_info(p->ops.hist, &oldest, &newest, &cnt);
      wr_u32(&rsp[23], cnt);
      wr_u32(&rsp[27], newest);
      rsp[31] = 0U;
      send_frame(p, rcmd, rsp, 32U);
      break;
    }

    case USB_CMD_GET_LIVE: {
      if (len != 0U || !p->ops.get_live) { send_status(p, cmd, USB_ST_BAD_PARAM); return; }
      MeterSnapshot_t snap;
      uint32_t up = 0U;
      uint8_t keys = 0U;
      p->ops.get_live(&snap, &up, &keys);
      uint32_t oldest = 0U, newest = 0U, cnt = 0U;
      if (p->ops.hist) hist_get_info(p->ops.hist, &oldest, &newest, &cnt);
      rsp[0] = USB_ST_OK;
      fill_live_payload(p, &rsp[1], &snap, up, newest, keys);
      send_frame(p, rcmd, rsp, USB_LIVE_EXT_LEN);
      break;
    }

    case USB_CMD_STREAM_CTRL: {
      if (len != 1U) { send_status(p, cmd, USB_ST_BAD_PARAM); return; }
      p->stream_enabled = (pl[0] != 0U);
      send_status(p, cmd, USB_ST_OK);
      break;
    }

    case USB_CMD_LOG_INFO: {
      if (len != 0U || !p->ops.hist) { send_status(p, cmd, USB_ST_BAD_PARAM); return; }
      uint32_t oldest = 0U, newest = 0U, cnt = 0U;
      hist_get_info(p->ops.hist, &oldest, &newest, &cnt);
      rsp[0] = USB_ST_OK;
      wr_u32(&rsp[1], oldest);
      wr_u32(&rsp[5], newest);
      wr_u32(&rsp[9], cnt);
      send_frame(p, rcmd, rsp, 13U);
      break;
    }

    case USB_CMD_LOG_READ: {
      if (len != 6U || !p->ops.hist || pl[4] > 15U) {
        send_status(p, cmd, USB_ST_BAD_PARAM);
        return;
      }
      uint32_t start_seq = rd_u32(&pl[0]);
      uint8_t req_cnt = pl[4];
      HistRecord_t recs[15];
      uint8_t actual = 0U;
      if (hist_read_seq(p->ops.hist, start_seq, recs, req_cnt, &actual) != 0) {
        send_status(p, cmd, USB_ST_FLASH_ERR);
        return;
      }
      rsp[0] = USB_ST_OK;
      rsp[1] = actual;
      rsp[2] = 0U;
      rsp[3] = 0U;
      rsp[4] = 0U;
      if (actual > 0U) {
        memcpy(&rsp[5], recs, (size_t)actual * sizeof(HistRecord_t));
      }
      send_frame(p, rcmd, rsp, (uint16_t)(5U + (uint16_t)actual * sizeof(HistRecord_t)));
      break;
    }

    case USB_CMD_LOG_CLEAR: {
      if (len != 0U || !p->ops.hist) { send_status(p, cmd, USB_ST_BAD_PARAM); return; }
      if (hist_clear(p->ops.hist) != 0) { send_status(p, cmd, USB_ST_FLASH_ERR); return; }
      send_status(p, cmd, USB_ST_OK);
      break;
    }

    case USB_CMD_CFG_GET: {
      if (len != 0U || !p->ops.cfg) { send_status(p, cmd, USB_ST_BAD_PARAM); return; }
      rsp[0] = USB_ST_OK;
      memcpy(&rsp[1], p->ops.cfg, sizeof(DeviceConfig_t));
      send_frame(p, rcmd, rsp, 1U + (uint16_t)sizeof(DeviceConfig_t));
      break;
    }

    case USB_CMD_CFG_SET: {
      if (len != sizeof(DeviceConfig_t) || !p->ops.cfg || !p->ops.flash) {
        send_status(p, cmd, USB_ST_BAD_PARAM);
        return;
      }
      DeviceConfig_t tmp;
      memcpy(&tmp, pl, sizeof(tmp));
      if (config_save(p->ops.flash, &tmp) != 0) {
        send_status(p, cmd, USB_ST_FLASH_ERR);
        return;
      }
      *p->ops.cfg = tmp;
      if (p->ops.apply_cfg) p->ops.apply_cfg(p->ops.cfg);
      send_status(p, cmd, USB_ST_OK);
      break;
    }

    case USB_CMD_ENERGY_RESET: {
      if (len != 0U) { send_status(p, cmd, USB_ST_BAD_PARAM); return; }
      if (p->ops.energy_reset) p->ops.energy_reset();
      send_status(p, cmd, USB_ST_OK);
      break;
    }

    case USB_CMD_OTA_BEGIN: {
      if (len != 12U || !p->ops.flash) { send_status(p, cmd, USB_ST_BAD_PARAM); return; }
      uint32_t sz = rd_u32(&pl[0]);
      uint32_t crc = rd_u32(&pl[4]);
      uint32_t ver = rd_u32(&pl[8]);
      if (sz == 0U || sz > APP_MAX_SIZE) { send_status(p, cmd, USB_ST_BAD_PARAM); return; }

      while (p->ops.flash->is_busy()) {}
      uint32_t sectors = (sz + W25Q_SECTOR_SIZE - 1U) / W25Q_SECTOR_SIZE;
      for (uint32_t s = 0U; s < sectors; s++) {
        if (p->ops.flash->sector_erase_start(W25Q_OTA_IMG_ADDR + s * W25Q_SECTOR_SIZE) != 0) {
          send_status(p, cmd, USB_ST_FLASH_ERR);
          return;
        }
        while (p->ops.flash->is_busy()) {}
      }
      p->ota_active = true;
      p->ota_size = sz;
      p->ota_crc32 = crc;
      p->ota_version = ver;
      p->ota_next_off = 0U;
      send_status(p, cmd, USB_ST_OK);
      break;
    }

    case USB_CMD_OTA_DATA: {
      if (!p->ota_active || len < 5U || len > 260U || !p->ops.flash) {
        send_status(p, cmd, USB_ST_BAD_PARAM);
        return;
      }
      uint32_t off = rd_u32(&pl[0]);
      uint16_t dlen = (uint16_t)(len - 4U);
      if (off != p->ota_next_off || off + dlen > p->ota_size) {
        send_status(p, cmd, USB_ST_BAD_PARAM);
        return;
      }
      if (ext_write_split(p->ops.flash, W25Q_OTA_IMG_ADDR + off, &pl[4], dlen) != 0) {
        send_status(p, cmd, USB_ST_FLASH_ERR);
        return;
      }
      p->ota_next_off += dlen;
      rsp[0] = USB_ST_OK;
      wr_u32(&rsp[1], p->ota_next_off);
      send_frame(p, rcmd, rsp, 5U);
      break;
    }

    case USB_CMD_OTA_COMMIT: {
      if (len != 0U || !p->ota_active || p->ota_next_off != p->ota_size || !p->ops.flash) {
        send_status(p, cmd, USB_ST_BAD_PARAM);
        return;
      }
      uint8_t buf[W25Q_PAGE_SIZE];
      uint32_t crc = 0xFFFFFFFFUL;
      uint32_t off = 0U;
      while (off < p->ota_size) {
        uint32_t chunk = p->ota_size - off;
        if (chunk > sizeof(buf)) chunk = sizeof(buf);
        if (p->ops.flash->read(W25Q_OTA_IMG_ADDR + off, buf, chunk) != 0) {
          send_status(p, cmd, USB_ST_FLASH_ERR);
          return;
        }
        crc = fw_crc32_update(crc, buf, chunk);
        off += chunk;
      }
      crc ^= 0xFFFFFFFFUL;
      if (crc != p->ota_crc32) {
        p->ota_active = false;
        send_status(p, cmd, USB_ST_BAD_CRC);
        return;
      }

      OtaHeader_t hdr = {
          .magic = OTA_MAGIC,
          .version = p->ota_version,
          .image_size = p->ota_size,
          .image_crc32 = p->ota_crc32,
          .state = OTA_STATE_STAGED,
          .header_crc32 = 0U,
      };
      hdr.header_crc32 = fw_crc32((const uint8_t *)&hdr, offsetof(OtaHeader_t, header_crc32));
      if (p->ops.flash->sector_erase_start(W25Q_OTA_HDR_ADDR) != 0) {
        send_status(p, cmd, USB_ST_FLASH_ERR);
        return;
      }
      while (p->ops.flash->is_busy()) {}
      if (p->ops.flash->page_prog(W25Q_OTA_HDR_ADDR, (const uint8_t *)&hdr, sizeof(hdr)) != 0) {
        send_status(p, cmd, USB_ST_FLASH_ERR);
        return;
      }
      p->ota_active = false;
      send_status(p, cmd, USB_ST_OK);
      if (p->ops.request_reset) p->ops.request_reset();
      break;
    }

    default:
      send_status(p, cmd, USB_ST_UNKNOWN_CMD);
      break;
  }
}

void usb_proto_init(UsbProto_t *p, const UsbProtoOps_t *ops) {
  memset(p, 0, sizeof(*p));
  if (ops) p->ops = *ops;
}

void usb_proto_feed_rx(UsbProto_t *p, const uint8_t *data, size_t len) {
  if (!p || !data) return;
  for (size_t i = 0U; i < len; i++) {
    uint16_t next = (uint16_t)((p->rx_head + 1U) % USB_PROTO_RX_RING_SZ);
    if (next == p->rx_tail) break; /* Drop on overflow */
    p->rx_ring[p->rx_head] = data[i];
    p->rx_head = next;
  }
}

void usb_proto_poll(UsbProto_t *p) {
  if (!p) return;
  while (p->rx_tail != p->rx_head) {
    uint8_t b = p->rx_ring[p->rx_tail];
    p->rx_tail = (uint16_t)((p->rx_tail + 1U) % USB_PROTO_RX_RING_SZ);

    switch (p->rx_state) {
      case RX_SYNC1:
        if (b == 0xAAU) p->rx_state = RX_SYNC2;
        break;
      case RX_SYNC2:
        if (b == 0x55U) {
          p->rx_state = RX_CMD;
        } else if (b != 0xAAU) {
          p->rx_state = RX_SYNC1;
        }
        break;
      case RX_CMD:
        p->cur_cmd = b;
        p->rx_buf[0] = b;
        p->rx_state = RX_LEN_L;
        break;
      case RX_LEN_L:
        p->cur_len = b;
        p->rx_buf[1] = b;
        p->rx_state = RX_LEN_H;
        break;
      case RX_LEN_H:
        p->cur_len |= (uint16_t)((uint16_t)b << 8U);
        p->rx_buf[2] = b;
        if (p->cur_len > USB_PROTO_MAX_PAYLOAD) {
          p->rx_state = RX_SYNC1;
        } else if (p->cur_len == 0U) {
          p->cur_pos = 0U;
          p->rx_state = RX_CRC_L;
        } else {
          p->cur_pos = 0U;
          p->rx_state = RX_PAYLOAD;
        }
        break;
      case RX_PAYLOAD:
        p->rx_buf[3U + p->cur_pos++] = b;
        if (p->cur_pos >= p->cur_len) {
          p->rx_state = RX_CRC_L;
        }
        break;
      case RX_CRC_L:
        p->cur_crc = b;
        p->rx_state = RX_CRC_H;
        break;
      case RX_CRC_H: {
        p->cur_crc |= (uint16_t)((uint16_t)b << 8U);
        uint16_t calc = fw_crc16_ccitt(p->rx_buf, (size_t)p->cur_len + 3U);
        p->rx_state = RX_SYNC1;
        if (calc == p->cur_crc) {
          handle_frame(p);
        } else {
          send_status(p, p->cur_cmd, USB_ST_BAD_CRC);
        }
        break;
      }
    }
  }
}

void usb_proto_send_live(UsbProto_t *p, const MeterSnapshot_t *snap,
                         uint32_t uptime_100ms, uint32_t log_seq, uint8_t keys_raw) {
  if (!p || !p->stream_enabled || !snap) return;
  if (p->ops.tx_is_busy && p->ops.tx_is_busy()) return;
  uint8_t rsp[USB_LIVE_EXT_LEN];
  rsp[0] = USB_ST_OK;
  fill_live_payload(p, &rsp[1], snap, uptime_100ms, log_seq, keys_raw);
  send_frame(p, (uint8_t)(USB_CMD_GET_LIVE | 0x80U), rsp, USB_LIVE_EXT_LEN);
}
