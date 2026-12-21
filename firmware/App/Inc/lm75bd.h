/**
 * @file lm75bd.h
 * @brief NXP LM75BD I2C temperature sensor driver (0x48).
 */
#ifndef LM75BD_H
#define LM75BD_H

#include <stdint.h>

#define LM75BD_I2C_ADDR_8BIT (0x48U << 1U)

#ifndef HOST_TEST
#include "stm32f1xx_hal.h"
int lm75bd_read_temp_01c(I2C_HandleTypeDef *hi2c, int16_t *temp_01c);
#endif

#endif /* LM75BD_H */
