#include "main.h"
#include "board_pins.h"

void HAL_MspInit(void) {
  RCC->APB2ENR |= RCC_APB2ENR_AFIOEN;
  RCC->APB1ENR |= RCC_APB1ENR_PWREN;
  AFIO->MAPR = (AFIO->MAPR & ~AFIO_MAPR_SWJ_CFG) | AFIO_MAPR_SWJ_CFG_JTAGDISABLE;
}

void HAL_I2C_MspInit(I2C_HandleTypeDef *hi2c) {
  if (hi2c->Instance == I2C1) {
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_I2C1_CLK_ENABLE();
    GPIO_InitTypeDef gi = {0};
    gi.Pin = SENS_I2C_SCL_PIN | SENS_I2C_SDA_PIN;
    gi.Mode = GPIO_MODE_AF_OD;
    gi.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(SENS_I2C_PORT, &gi);
  }
}
