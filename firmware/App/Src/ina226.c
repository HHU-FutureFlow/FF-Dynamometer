#include "ina226.h"
#include <stdbool.h>

#define INA226_REG_CONFIG 0x00U
#define INA226_REG_SHUNTV 0x01U
#define INA226_REG_BUSV   0x02U

/* AVG=4 (001), VBUSCT=1.1ms (100), VSHCT=1.1ms (100), MODE=111 -> 0x4327 (~8.8ms) */
#define INA226_CFG_VAL    0x4327U

#define I2C_TIMEOUT_LOOPS 20000U

static int i2c1_wait_flag(uint32_t mask, bool check_af) {
  uint32_t guard = I2C_TIMEOUT_LOOPS;
  while ((I2C1->SR1 & mask) == 0U) {
    if (check_af && (I2C1->SR1 & I2C_SR1_AF) != 0U) {
      I2C1->SR1 &= ~I2C_SR1_AF;
      I2C1->CR1 |= I2C_CR1_STOP;
      return -1;
    }
    if (--guard == 0U) {
      I2C1->CR1 |= I2C_CR1_STOP;
      return -1;
    }
  }
  return 0;
}

static int i2c1_wait_not_busy(void) {
  uint32_t guard = I2C_TIMEOUT_LOOPS;
  while ((I2C1->SR2 & I2C_SR2_BUSY) != 0U) {
    if (--guard == 0U) return -1;
  }
  return 0;
}

static int i2c1_tx(uint8_t addr8, const uint8_t *buf, uint8_t len) {
  if (i2c1_wait_not_busy() != 0) return -1;
  I2C1->CR1 &= ~I2C_CR1_POS;
  I2C1->CR1 |= I2C_CR1_START;
  if (i2c1_wait_flag(I2C_SR1_SB, false) != 0) return -1;
  I2C1->DR = (uint32_t)(addr8 & 0xFEU);
  if (i2c1_wait_flag(I2C_SR1_ADDR, true) != 0) return -1;
  (void)I2C1->SR2;
  for (uint8_t i = 0U; i < len; i++) {
    if (i2c1_wait_flag(I2C_SR1_TXE, true) != 0) return -1;
    I2C1->DR = buf[i];
  }
  if (i2c1_wait_flag(I2C_SR1_BTF, true) != 0) return -1;
  I2C1->CR1 |= I2C_CR1_STOP;
  return 0;
}

int i2c1_read_reg16(uint8_t addr8, uint8_t reg, uint16_t *val) {
  if (i2c1_tx(addr8, &reg, 1U) != 0) return -1;
  if (i2c1_wait_not_busy() != 0) return -1;

  I2C1->CR1 |= I2C_CR1_POS | I2C_CR1_ACK | I2C_CR1_START;
  if (i2c1_wait_flag(I2C_SR1_SB, false) != 0) {
    I2C1->CR1 &= ~I2C_CR1_POS;
    return -1;
  }
  I2C1->DR = (uint32_t)(addr8 | 1U);
  if (i2c1_wait_flag(I2C_SR1_ADDR, true) != 0) {
    I2C1->CR1 &= ~I2C_CR1_POS;
    return -1;
  }
  __disable_irq();
  (void)I2C1->SR2;
  I2C1->CR1 &= ~I2C_CR1_ACK;
  __enable_irq();

  if (i2c1_wait_flag(I2C_SR1_BTF, false) != 0) {
    I2C1->CR1 &= ~I2C_CR1_POS;
    return -1;
  }
  __disable_irq();
  I2C1->CR1 |= I2C_CR1_STOP;
  uint8_t b0 = (uint8_t)I2C1->DR;
  __enable_irq();
  uint8_t b1 = (uint8_t)I2C1->DR;
  I2C1->CR1 &= ~I2C_CR1_POS;

  *val = (uint16_t)(((uint16_t)b0 << 8U) | b1);
  return 0;
}

int ina226_init(I2C_HandleTypeDef *hi2c) {
  (void)hi2c;
  uint8_t buf[3] = {
      INA226_REG_CONFIG,
      (uint8_t)(INA226_CFG_VAL >> 8U),
      (uint8_t)(INA226_CFG_VAL & 0xFFU),
  };
  return i2c1_tx(INA226_I2C_ADDR_8BIT, buf, 3U);
}

int ina226_read_raw(I2C_HandleTypeDef *hi2c, int16_t *shunt_raw, uint16_t *bus_raw) {
  (void)hi2c;
  uint16_t s = 0U, b = 0U;
  if (!shunt_raw || !bus_raw) return -1;
  if (i2c1_read_reg16(INA226_I2C_ADDR_8BIT, INA226_REG_SHUNTV, &s) != 0) return -1;
  if (i2c1_read_reg16(INA226_I2C_ADDR_8BIT, INA226_REG_BUSV, &b) != 0) return -1;
  *shunt_raw = (int16_t)s;
  *bus_raw = b;
  return 0;
}
