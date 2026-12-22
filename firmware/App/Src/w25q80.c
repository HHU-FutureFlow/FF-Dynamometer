#include "w25q80.h"
#include "board_pins.h"
#include "fw_layout.h"

#define FLASH_CS_LOW()  (FLASH_CS_PORT->BRR = FLASH_CS_PIN)
#define FLASH_CS_HIGH() (FLASH_CS_PORT->BSRR = FLASH_CS_PIN)

static uint8_t spi2_xfer(uint8_t tx) {
  uint32_t g = 20000U;
  while ((SPI2->SR & SPI_SR_TXE) == 0U && --g > 0U) {}
  SPI2->DR = tx;
  g = 20000U;
  while ((SPI2->SR & SPI_SR_RXNE) == 0U && --g > 0U) {}
  return (uint8_t)SPI2->DR;
}

static void send_cmd_addr(uint8_t cmd, uint32_t addr) {
  (void)spi2_xfer(cmd);
  (void)spi2_xfer((uint8_t)(addr >> 16U));
  (void)spi2_xfer((uint8_t)(addr >> 8U));
  (void)spi2_xfer((uint8_t)addr);
}

static void write_enable(void) {
  FLASH_CS_LOW();
  (void)spi2_xfer(0x06U);
  FLASH_CS_HIGH();
}

static bool hw_is_busy(void) {
  FLASH_CS_LOW();
  (void)spi2_xfer(0x05U);
  uint8_t sr = spi2_xfer(0xFFU);
  FLASH_CS_HIGH();
  return (sr & 0x01U) != 0U;
}

static void wait_ready(void) {
  uint32_t guard = 200000U;
  while (hw_is_busy() && guard-- > 0U) {}
}

static uint32_t hw_jedec_id(void) {
  wait_ready();
  FLASH_CS_LOW();
  (void)spi2_xfer(0x9FU);
  uint32_t id = ((uint32_t)spi2_xfer(0xFFU) << 16U);
  id |= ((uint32_t)spi2_xfer(0xFFU) << 8U);
  id |= (uint32_t)spi2_xfer(0xFFU);
  FLASH_CS_HIGH();
  return id;
}

static int hw_read(uint32_t addr, uint8_t *buf, size_t len) {
  if (!buf || addr + len > W25Q_TOTAL_SIZE) return -1;
  wait_ready();
  FLASH_CS_LOW();
  send_cmd_addr(0x03U, addr);
  for (size_t i = 0U; i < len; i++) {
    buf[i] = spi2_xfer(0xFFU);
  }
  FLASH_CS_HIGH();
  return 0;
}

static int hw_page_prog(uint32_t addr, const uint8_t *buf, size_t len) {
  if (!buf || len == 0U || len > W25Q_PAGE_SIZE || addr + len > W25Q_TOTAL_SIZE) {
    return -1;
  }
  wait_ready();
  write_enable();
  FLASH_CS_LOW();
  send_cmd_addr(0x02U, addr);
  for (size_t i = 0U; i < len; i++) {
    (void)spi2_xfer(buf[i]);
  }
  FLASH_CS_HIGH();
  wait_ready();
  return 0;
}

static int hw_sector_erase_start(uint32_t addr) {
  if ((addr % W25Q_SECTOR_SIZE) != 0U || addr >= W25Q_TOTAL_SIZE) return -1;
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
  (void)hspi;
  FLASH_CS_HIGH();
  return &g_w25q_dev;
}
