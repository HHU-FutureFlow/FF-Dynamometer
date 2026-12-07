#include "lm75bd.h"

int lm75bd_read_temp_01c(I2C_HandleTypeDef *hi2c, int16_t *temp_01c) {
  uint8_t reg = 0x00U;
  uint8_t buf[2] = {0};
  if (!hi2c || !temp_01c) return -1;
  if (HAL_I2C_Master_Transmit(hi2c, LM75BD_I2C_ADDR_8BIT, &reg, 1U, 10U) != HAL_OK) {
    return -1;
  }
  if (HAL_I2C_Master_Receive(hi2c, LM75BD_I2C_ADDR_8BIT, buf, 2U, 10U) != HAL_OK) {
    return -1;
  }
  int16_t raw = (int16_t)(((uint16_t)buf[0] << 8U) | buf[1]);
  /* 11-bit signed value in upper bits, 0.125 C/LSB */
  int32_t steps = (int32_t)(raw >> 5);
  *temp_01c = (int16_t)((steps * 125) / 100);
  return 0;
}
