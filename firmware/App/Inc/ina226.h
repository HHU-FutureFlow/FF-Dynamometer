/**
 * @file ina226.h
 * @brief TI INA226 I2C voltage/current monitor driver (0x40).
 */
#ifndef INA226_H
#define INA226_H

#include <stdint.h>

#define INA226_I2C_ADDR_8BIT (0x40U << 1U)

#ifndef HOST_TEST
#include "stm32f1xx_hal.h"
int ina226_init(I2C_HandleTypeDef *hi2c);
int ina226_read_raw(I2C_HandleTypeDef *hi2c, int16_t *shunt_raw, uint16_t *bus_raw);
#endif

#endif /* INA226_H */
