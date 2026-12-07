#include "ina226.h"

#define INA226_REG_CONFIG 0x00U
#define INA226_REG_SHUNTV 0x01U
#define INA226_REG_BUSV   0x02U

/* AVG=4 (001), VBUSCT=1.1ms (100), VSHCT=1.1ms (100), MODE=111 -> 0x4327 (~8.8ms) */
#define INA226_CFG_VAL    0x4327U

static int write_reg16(I2C_HandleTypeDef *hi2c, uint8_t reg, uint16_t val) {
  uint8_t buf[3] = {reg, (uint8_t)(val >> 8U), (uint8_t)(val & 0xFFU)};
  return (HAL_I2C_Master_Transmit(hi2c, INA226_I2C_ADDR_8BIT, buf, 3U, 10U) == HAL_OK) ? 0 : -1;
}

static int read_reg16(I2C_HandleTypeDef *hi2c, uint8_t reg, uint16_t *val) {
  uint8_t buf[2] = {0};
  if (HAL_I2C_Master_Transmit(hi2c, INA226_I2C_ADDR_8BIT, &reg, 1U, 10U) != HAL_OK) {
    return -1;
  }
  if (HAL_I2C_Master_Receive(hi2c, INA226_I2C_ADDR_8BIT, buf, 2U, 10U) != HAL_OK) {
    return -1;
  }
  *val = (uint16_t)(((uint16_t)buf[0] << 8U) | buf[1]);
  return 0;
}

int ina226_init(I2C_HandleTypeDef *hi2c) {
  if (!hi2c) return -1;
  return write_reg16(hi2c, INA226_REG_CONFIG, INA226_CFG_VAL);
}

int ina226_read_raw(I2C_HandleTypeDef *hi2c, int16_t *shunt_raw, uint16_t *bus_raw) {
  uint16_t s = 0U, b = 0U;
  if (!hi2c || !shunt_raw || !bus_raw) return -1;
  if (read_reg16(hi2c, INA226_REG_SHUNTV, &s) != 0) return -1;
  if (read_reg16(hi2c, INA226_REG_BUSV, &b) != 0) return -1;
  *shunt_raw = (int16_t)s;
  *bus_raw = b;
  return 0;
}
