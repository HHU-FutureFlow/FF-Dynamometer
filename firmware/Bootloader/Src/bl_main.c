#include <stdint.h>
#include "stm32f1xx.h"
#include "bl_ota.h"
#include "fw_layout.h"

#define CS_LOW()  (GPIOB->BRR = GPIO_BRR_BR12)
#define CS_HIGH() (GPIOB->BSRR = GPIO_BSRR_BS12)

static void spi2_init(void) {
  RCC->APB2ENR |= RCC_APB2ENR_IOPBEN;
  RCC->APB1ENR |= RCC_APB1ENR_SPI2EN;

  /* PB12=CS(PP 50M), PB13=SCK(AF PP), PB14=MISO(In PU), PB15=MOSI(AF PP) */
  GPIOB->CRH = (GPIOB->CRH & 0x0000FFFFUL) | 0xB8B30000UL;
  GPIOB->BSRR = GPIO_BSRR_BS12 | GPIO_BSRR_BS14;

  SPI2->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI | SPI_CR1_SPE;
}

static void spi2_deinit(void) {
  SPI2->CR1 = 0U;
  RCC->APB1RSTR |= RCC_APB1RSTR_SPI2RST;
  RCC->APB1RSTR &= ~RCC_APB1RSTR_SPI2RST;
  RCC->APB1ENR &= ~RCC_APB1ENR_SPI2EN;
  RCC->APB2RSTR |= RCC_APB2RSTR_IOPBRST;
  RCC->APB2RSTR &= ~RCC_APB2RSTR_IOPBRST;
  RCC->APB2ENR &= ~RCC_APB2ENR_IOPBEN;
}

static uint8_t spi2_xfer(uint8_t tx) {
  while ((SPI2->SR & SPI_SR_TXE) == 0U) {}
  *(volatile uint8_t *)&SPI2->DR = tx;
  while ((SPI2->SR & SPI_SR_RXNE) == 0U) {}
  return *(volatile uint8_t *)&SPI2->DR;
}

static void w25q_wait_busy(void) {
  uint8_t sr;
  do {
    CS_LOW();
    (void)spi2_xfer(0x05U);
    sr = spi2_xfer(0xFFU);
    CS_HIGH();
  } while (sr & 0x01U);
}

static void w25q_write_en(void) {
  CS_LOW();
  (void)spi2_xfer(0x06U);
  CS_HIGH();
}

static void w25q_send_cmd_addr(uint8_t cmd, uint32_t addr) {
  (void)spi2_xfer(cmd);
  (void)spi2_xfer((uint8_t)(addr >> 16U));
  (void)spi2_xfer((uint8_t)(addr >> 8U));
  (void)spi2_xfer((uint8_t)addr);
}

static int hw_ext_read(uint32_t addr, uint8_t *buf, size_t len) {
  CS_LOW();
  w25q_send_cmd_addr(0x03U, addr);
  for (size_t i = 0U; i < len; i++) {
    buf[i] = spi2_xfer(0xFFU);
  }
  CS_HIGH();
  return 0;
}

static int hw_ext_erase_4k(uint32_t addr) {
  w25q_write_en();
  CS_LOW();
  w25q_send_cmd_addr(0x20U, addr);
  CS_HIGH();
  w25q_wait_busy();
  return 0;
}

static int hw_ext_write(uint32_t addr, const uint8_t *buf, size_t len) {
  w25q_write_en();
  CS_LOW();
  w25q_send_cmd_addr(0x02U, addr);
  for (size_t i = 0U; i < len; i++) {
    (void)spi2_xfer(buf[i]);
  }
  CS_HIGH();
  w25q_wait_busy();
  return 0;
}

static void flash_unlock(void) {
  if (FLASH->CR & FLASH_CR_LOCK) {
    FLASH->KEYR = 0x45670123UL;
    FLASH->KEYR = 0xCDEF89ABUL;
  }
}

static int hw_int_erase_1k(uint32_t addr) {
  flash_unlock();
  while (FLASH->SR & FLASH_SR_BSY) {}
  FLASH->CR |= FLASH_CR_PER;
  FLASH->AR = addr;
  FLASH->CR |= FLASH_CR_STRT;
  while (FLASH->SR & FLASH_SR_BSY) {}
  FLASH->CR &= ~FLASH_CR_PER;
  return (FLASH->SR & (FLASH_SR_PGERR | FLASH_SR_WRPRTERR)) ? -1 : 0;
}

static int hw_int_write_hw(uint32_t addr, uint16_t hw) {
  flash_unlock();
  while (FLASH->SR & FLASH_SR_BSY) {}
  FLASH->CR |= FLASH_CR_PG;
  *(volatile uint16_t *)addr = hw;
  while (FLASH->SR & FLASH_SR_BSY) {}
  FLASH->CR &= ~FLASH_CR_PG;
  return (*(volatile uint16_t *)addr == hw) ? 0 : -1;
}

static int hw_int_read(uint32_t addr, uint8_t *buf, size_t len) {
  const volatile uint8_t *src = (const volatile uint8_t *)addr;
  for (size_t i = 0U; i < len; i++) {
    buf[i] = src[i];
  }
  return 0;
}

typedef void (*pFunction)(void);

int main(void) {
  static const BlFlashOps_t ops = {
      .ext_read = hw_ext_read,
      .ext_write = hw_ext_write,
      .ext_erase_4k = hw_ext_erase_4k,
      .int_erase_1k = hw_int_erase_1k,
      .int_write_halfword = hw_int_write_hw,
      .int_read = hw_int_read,
  };

  spi2_init();

  /* Check if W25Q80 responds (JEDEC ID != 0x00/0xFF) before running OTA */
  CS_LOW();
  (void)spi2_xfer(0x9FU);
  uint8_t mfr = spi2_xfer(0xFFU);
  (void)spi2_xfer(0xFFU);
  (void)spi2_xfer(0xFFU);
  CS_HIGH();

  if (mfr != 0x00U && mfr != 0xFFU) {
    (void)bl_ota_process(&ops);
  }

  FLASH->CR |= FLASH_CR_LOCK;
  spi2_deinit();

  uint32_t app_sp = *(volatile uint32_t *)APP_FLASH_ORIGIN;
  uint32_t app_pc = *(volatile uint32_t *)(APP_FLASH_ORIGIN + 4U);

  if (bl_app_vector_valid(app_sp, app_pc)) {
    __disable_irq();
    SCB->VTOR = APP_FLASH_ORIGIN;
    __set_MSP(app_sp);
    __enable_irq();
    ((pFunction)app_pc)();
  }

  while (1) {
  }
}
