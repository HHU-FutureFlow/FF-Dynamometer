#include "lm75bd.h"

extern int i2c1_read_reg16(uint8_t addr8, uint8_t reg, uint16_t *val);

int lm75bd_read_temp_01c(I2C_HandleTypeDef *hi2c, int16_t *temp_01c) {
  (void)hi2c;
  uint16_t raw_u = 0U;
  if (!temp_01c) return -1;
  if (i2c1_read_reg16(LM75BD_I2C_ADDR_8BIT, 0x00U, &raw_u) != 0) {
    return -1;
  }
  int16_t raw = (int16_t)raw_u;
  /* 11-bit signed value in upper bits, 0.125 C/LSB */
  int32_t steps = (int32_t)(raw >> 5);
  *temp_01c = (int16_t)((steps * 125) / 100);
  return 0;
}
