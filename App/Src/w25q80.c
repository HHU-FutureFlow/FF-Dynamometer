#include "w25q80.h"
#include "board_pins.h"
#include "fw_layout.h"

static SPI_HandleTypeDef *g_hspi = NULL;

#define FLASH_CS_LOW()  (FLASH_CS_PORT->BRR = FLASH_CS_PIN)
#define FLASH_CS_HIGH() (FLASH_CS_PORT->BSRR = FLASH_CS_PIN)

static uint8_t spi_xfer(uint8_t tx) {
  uint8_t rx = 0xFFU;
  (void)HAL_SPI_TransmitReceive(g_hspi, &tx, &rx, 1U, 10U);
  return rx;
}

static void send_cmd_addr(uint8_t cmd, uint32_t addr) {
  uint8_t hdr[4] = {
      cmd,
      (uint8_t)(addr >> 16U),
      (uint8_t)(addr >> 8U),
      (uint8_t)addr,
  };
  (void)HAL_SPI_Transmit(g_hspi, hdr, 4U, 10U);
}

static void write_enable(void) {
  uint8_t cmd = 0x06U;
  FLASH_CS_LOW();
  (void)HAL_SPI_Transmit(g_hspi, &cmd, 1U, 10U);
  FLASH_CS_HIGH();
}

static bool hw_is_busy(void) {
  uint8_t cmd = 0x05U;
  uint8_t sr = 0x01U;
  FLASH_CS_LOW();
  (void)HAL_SPI_Transmit(g_hspi, &cmd, 1U, 10U);
  (void)HAL_SPI_Receive(g_hspi, &sr, 1U, 10U);
  FLASH_CS_HIGH();
  return (sr & 0x01U) != 0U;
}

static void wait_ready(void) {
  uint32_t guard = 200000U;
  while (hw_is_busy() && guard-- > 0U) {}
}

static uint32_t hw_jedec_id(void) {
  uint8_t cmd = 0x9FU;
  uint8_t id[3] = {0};
  wait_ready();
  FLASH_CS_LOW();
  (void)HAL_SPI_Transmit(g_hspi, &cmd, 1U, 10U);
  (void)HAL_SPI_Receive(g_hspi, id, 3U, 10U);
  FLASH_CS_HIGH();
  return ((uint32_t)id[0] << 16U) | ((uint32_t)id[1] << 8U) | (uint32_t)id[2];
}

static int hw_read(uint32_t addr, uint8_t *buf, size_t len) {
  if (!g_hspi || !buf || addr + len > W25Q_TOTAL_SIZE) return -1;
  wait_ready();
  FLASH_CS_LOW();
  send_cmd_addr(0x03U, addr);
  HAL_StatusTypeDef st = HAL_SPI_Receive(g_hspi, buf, (uint16_t)len, 100U);
  FLASH_CS_HIGH();
  return (st == HAL_OK) ? 0 : -1;
}

static int hw_page_prog(uint32_t addr, const uint8_t *buf, size_t len) {
  if (!g_hspi || !buf || len == 0U || len > W25Q_PAGE_SIZE || addr + len > W25Q_TOTAL_SIZE) {
    return -1;
  }
  wait_ready();
  write_enable();
  FLASH_CS_LOW();
  send_cmd_addr(0x02U, addr);
  HAL_StatusTypeDef st = HAL_SPI_Transmit(g_hspi, (uint8_t *)buf, (uint16_t)len, 50U);
  FLASH_CS_HIGH();
  wait_ready();
  (void)spi_xfer;
  return (st == HAL_OK) ? 0 : -1;
}

static int hw_sector_erase_start(uint32_t addr) {
  if (!g_hspi || (addr % W25Q_SECTOR_SIZE) != 0U || addr >= W25Q_TOTAL_SIZE) return -1;
  wait_ready();
  write_enable();
  FLASH_CS_LOW();
  send_cmd_addr(0x20U, addr);
  FLASH_CS_HIGH();
  return 0;
}

static const FlashDev_t g_w25q_dev = {
    .read = hw_read,
    .page_prog = hw_page_prog,
    .sector_erase_start = hw_sector_erase_start,
    .is_busy = hw_is_busy,
    .jedec_id = hw_jedec_id,
};

const FlashDev_t *w25q80_init_and_get_dev(SPI_HandleTypeDef *hspi) {
  g_hspi = hspi;
  FLASH_CS_HIGH();
  return &g_w25q_dev;
}
