/**
 * @file usb_proto.h
 * @brief Binary USB CDC framing protocol (0xAA 0x55 sync, CRC-16/CCITT-FALSE).
 */
#ifndef USB_PROTO_H
#define USB_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "config_store.h"
#include "fw_layout.h"
#include "hist_logger.h"
#include "meter_engine.h"

#define USB_PROTO_MAX_PAYLOAD 264U
#define USB_PROTO_RX_RING_SZ  512U

/* GET_LIVE response lengths (legacy 33B header + 27B UI/stats extension = 60B; 67B wire frame) */
#define USB_LIVE_LEGACY_LEN   33U
#define USB_LIVE_EXT_LEN      60U

/* Toast codes carried in GET_LIVE extension byte 59 */
#define USB_TOAST_NONE        0U
#define USB_TOAST_ROT         1U
#define USB_TOAST_RST         2U
#define USB_TOAST_CLR         3U
#define USB_TOAST_SAVED       4U

/* ui_meta bits carried in GET_LIVE extension byte 34 */
#define USB_UI_META_CFG_DIRTY    (1U << 0)
#define USB_UI_META_TOAST_ACTIVE (1U << 1)
#define USB_UI_META_LOG_PAUSED   (1U << 2)
#define USB_UI_META_FLASH_OK     (1U << 3)
#define USB_UI_META_HOLD_ACTIVE  (1U << 4)
#define USB_UI_META_STATE_SHIFT  5U
#define USB_UI_META_STATE_MASK   (0x03U << USB_UI_META_STATE_SHIFT)

/* Commands */
#define USB_CMD_GET_INFO      0x01U
#define USB_CMD_GET_LIVE      0x02U
#define USB_CMD_STREAM_CTRL   0x03U
#define USB_CMD_LOG_INFO      0x10U
#define USB_CMD_LOG_READ      0x11U
#define USB_CMD_LOG_CLEAR     0x12U
#define USB_CMD_CFG_GET       0x20U
#define USB_CMD_CFG_SET       0x21U
#define USB_CMD_ENERGY_RESET  0x22U
#define USB_CMD_BUZZER_TEST   0x23U
#define USB_CMD_OTA_BEGIN     0x30U
#define USB_CMD_OTA_DATA      0x31U
#define USB_CMD_OTA_COMMIT    0x32U

/* Response status codes */
#define USB_ST_OK             0x00U
#define USB_ST_BAD_CRC        0x01U
#define USB_ST_BAD_PARAM      0x02U
#define USB_ST_UNKNOWN_CMD    0x03U
#define USB_ST_BUSY           0x04U
#define USB_ST_FLASH_ERR      0x05U

typedef struct {
  const FlashDev_t *flash;
  HistLogger_t     *hist;
  DeviceConfig_t   *cfg;
  int  (*tx_send)(const uint8_t *data, size_t len);
  bool (*tx_is_busy)(void);
  void (*get_live)(MeterSnapshot_t *snap, uint32_t *uptime_100ms, uint8_t *keys_raw);
  void (*apply_cfg)(const DeviceConfig_t *cfg);
  void (*on_cfg_saved)(void);
  void (*energy_reset)(void);
  void (*buzzer_test)(uint8_t sound_id, uint8_t volume);
  void (*request_reset)(void);
  uint8_t uid96[12];
} UsbProtoOps_t;

typedef enum {
  RX_SYNC1 = 0,
  RX_SYNC2,
  RX_CMD,
  RX_LEN_L,
  RX_LEN_H,
  RX_PAYLOAD,
  RX_CRC_L,
  RX_CRC_H
} UsbRxState_t;

typedef struct {
  UsbProtoOps_t ops;
  bool          stream_enabled;
  uint8_t       ui_page;
  uint8_t       ui_sub_packed;
  uint8_t       ui_meta;
  uint8_t       toast_code;

  /* SPSC RX ring */
  uint8_t           rx_ring[USB_PROTO_RX_RING_SZ];
  volatile uint16_t rx_head;
  volatile uint16_t rx_tail;

  /* Frame parser state */
  UsbRxState_t rx_state;
  uint8_t      cur_cmd;
  uint16_t     cur_len;
  uint16_t     cur_pos;
  uint16_t     cur_crc;
  uint8_t      rx_buf[3U + USB_PROTO_MAX_PAYLOAD]; /* [cmd, len_l, len_h, payload...] */
  uint8_t      tx_buf[7U + USB_PROTO_MAX_PAYLOAD];

  /* OTA session state */
  bool     ota_active;
  uint32_t ota_size;
  uint32_t ota_crc32;
  uint32_t ota_version;
  uint32_t ota_next_off;
} UsbProto_t;

void usb_proto_init(UsbProto_t *p, const UsbProtoOps_t *ops);
void usb_proto_feed_rx(UsbProto_t *p, const uint8_t *data, size_t len);
void usb_proto_poll(UsbProto_t *p);
void usb_proto_send_live(UsbProto_t *p, const MeterSnapshot_t *snap,
                         uint32_t uptime_100ms, uint32_t log_seq, uint8_t keys_raw);

#endif /* USB_PROTO_H */
