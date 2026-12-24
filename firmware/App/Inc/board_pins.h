/**
 * @file board_pins.h
 * @brief STM32F103C8T6 hardware pin mapping for FF-PowerMeter.
 */
#ifndef BOARD_PINS_H
#define BOARD_PINS_H

#include "stm32f1xx_hal.h"

/* ST7789V LCD (PA2..PA7) */
#define LCD_BLK_PORT     GPIOA
#define LCD_BLK_PIN      GPIO_PIN_2   /* Active-LOW via P-MOS FQ1 (TIM2_CH3) */
#define LCD_CS_PORT      GPIOA
#define LCD_CS_PIN       GPIO_PIN_3
#define LCD_DC_PORT      GPIOA
#define LCD_DC_PIN       GPIO_PIN_4
#define LCD_RES_PORT     GPIOA
#define LCD_RES_PIN      GPIO_PIN_5
#define LCD_SDA_PORT     GPIOA
#define LCD_SDA_PIN      GPIO_PIN_6   /* Bit-bang MOSI */
#define LCD_SCL_PORT     GPIOA
#define LCD_SCL_PIN      GPIO_PIN_7   /* Bit-bang SCK */

/* Buttons (PB0, PB1 - active-LOW with external 10k + internal pull-up) */
#define KEY1_PORT        GPIOB
#define KEY1_PIN         GPIO_PIN_0
#define KEY2_PORT        GPIOB
#define KEY2_PIN         GPIO_PIN_1

/* USB FS (PA11=DM, PA12=DP) */
#define USB_DM_PORT      GPIOA
#define USB_DM_PIN       GPIO_PIN_11
#define USB_DP_PORT      GPIOA
#define USB_DP_PIN       GPIO_PIN_12

/* I2C1 (PB6=SCL, PB7=SDA): INA226 (0x40), LM75BD (0x48) */
#define SENS_I2C_PORT    GPIOB
#define SENS_I2C_SCL_PIN GPIO_PIN_6
#define SENS_I2C_SDA_PIN GPIO_PIN_7

/* SPI2 (PB12..PB15): W25Q80 1MB Flash */
#define FLASH_CS_PORT    GPIOB
#define FLASH_CS_PIN     GPIO_PIN_12
#define FLASH_SCK_PORT   GPIOB
#define FLASH_SCK_PIN    GPIO_PIN_13
#define FLASH_MISO_PORT  GPIOB
#define FLASH_MISO_PIN   GPIO_PIN_14
#define FLASH_MOSI_PORT  GPIOB
#define FLASH_MOSI_PIN   GPIO_PIN_15

/* Passive electromagnetic buzzer (PB10 -> R14 22R -> Q1 MMBT3904M -> DET402, active-HIGH) */
#define BUZZER_PORT      GPIOB
#define BUZZER_PIN       GPIO_PIN_10

#endif /* BOARD_PINS_H */
