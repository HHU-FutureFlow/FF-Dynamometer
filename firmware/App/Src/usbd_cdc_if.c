#include "usbd_cdc_if.h"
#include "board_pins.h"
#include "usbd_core.h"
#include "usbd_desc.h"

USBD_HandleTypeDef hUsbDeviceFS;
static UsbProto_t *g_proto = NULL;
static uint8_t g_rx_pkt[CDC_DATA_FS_MAX_PACKET_SIZE];
static uint8_t g_tx_dma_buf[7U + USB_PROTO_MAX_PAYLOAD];

static USBD_CDC_LineCodingTypeDef g_linecoding = {
    115200U,
    0x00U,
    0x00U,
    0x08U,
};

static int8_t CDC_Init_FS(void) {
  USBD_CDC_SetRxBuffer(&hUsbDeviceFS, g_rx_pkt);
  return (int8_t)USBD_OK;
}

static int8_t CDC_DeInit_FS(void) {
  return (int8_t)USBD_OK;
}

static int8_t CDC_Control_FS(uint8_t cmd, uint8_t *pbuf, uint16_t length) {
  (void)length;
  switch (cmd) {
    case CDC_SET_LINE_CODING:
      g_linecoding.bitrate = (uint32_t)pbuf[0] | ((uint32_t)pbuf[1] << 8U) |
                             ((uint32_t)pbuf[2] << 16U) | ((uint32_t)pbuf[3] << 24U);
      g_linecoding.format = pbuf[4];
      g_linecoding.paritytype = pbuf[5];
      g_linecoding.datatype = pbuf[6];
      break;
    case CDC_GET_LINE_CODING:
      pbuf[0] = (uint8_t)(g_linecoding.bitrate);
      pbuf[1] = (uint8_t)(g_linecoding.bitrate >> 8U);
      pbuf[2] = (uint8_t)(g_linecoding.bitrate >> 16U);
      pbuf[3] = (uint8_t)(g_linecoding.bitrate >> 24U);
      pbuf[4] = g_linecoding.format;
      pbuf[5] = g_linecoding.paritytype;
      pbuf[6] = g_linecoding.datatype;
      break;
    default:
      break;
  }
  return (int8_t)USBD_OK;
}

static int8_t CDC_Receive_FS(uint8_t *Buf, uint32_t *Len) {
  if (g_proto && Buf && Len && *Len > 0U) {
    usb_proto_feed_rx(g_proto, Buf, *Len);
  }
  USBD_CDC_SetRxBuffer(&hUsbDeviceFS, &Buf[0]);
  USBD_CDC_ReceivePacket(&hUsbDeviceFS);
  return (int8_t)USBD_OK;
}

static USBD_CDC_ItfTypeDef g_cdc_fops = {
    CDC_Init_FS,
    CDC_DeInit_FS,
    CDC_Control_FS,
    CDC_Receive_FS,
};

void usb_cdc_device_init(UsbProto_t *proto) {
  g_proto = proto;

  /* Pulse PA12 (D+) LOW for 20 ms to encourage host re-enumeration */
  __HAL_RCC_GPIOA_CLK_ENABLE();
  GPIO_InitTypeDef gi = {0};
  gi.Pin = USB_DP_PIN;
  gi.Mode = GPIO_MODE_OUTPUT_PP;
  gi.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(USB_DP_PORT, &gi);
  HAL_GPIO_WritePin(USB_DP_PORT, USB_DP_PIN, GPIO_PIN_RESET);
  HAL_Delay(20U);

  gi.Mode = GPIO_MODE_INPUT;
  gi.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(USB_DP_PORT, &gi);

  USBD_Init(&hUsbDeviceFS, &FS_Desc, 0U);
  USBD_RegisterClass(&hUsbDeviceFS, &USBD_CDC);
  USBD_CDC_RegisterInterface(&hUsbDeviceFS, &g_cdc_fops);
  USBD_Start(&hUsbDeviceFS);
}

int usb_cdc_tx_send(const uint8_t *buf, size_t len) {
  if (hUsbDeviceFS.dev_state != USBD_STATE_CONFIGURED || !hUsbDeviceFS.pClassData ||
      !buf || len == 0U || len > sizeof(g_tx_dma_buf)) {
    return -1;
  }
  USBD_CDC_HandleTypeDef *hcdc = (USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;
  uint32_t start = HAL_GetTick();
  while (hcdc->TxState != 0U) {
    if ((HAL_GetTick() - start) > 20U) {
      return -1;
    }
  }
  memcpy(g_tx_dma_buf, buf, len);
  USBD_CDC_SetTxBuffer(&hUsbDeviceFS, g_tx_dma_buf, (uint16_t)len);
  return (USBD_CDC_TransmitPacket(&hUsbDeviceFS) == USBD_OK) ? 0 : -1;
}

bool usb_cdc_tx_is_busy(void) {
  if (hUsbDeviceFS.dev_state != USBD_STATE_CONFIGURED || !hUsbDeviceFS.pClassData) {
    return true;
  }
  const USBD_CDC_HandleTypeDef *hcdc = (const USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;
  return (hcdc->TxState != 0U);
}

bool usb_cdc_is_configured(void) {
  return (hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED);
}
