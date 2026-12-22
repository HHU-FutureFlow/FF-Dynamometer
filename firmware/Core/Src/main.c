#include "main.h"
#include "board_pins.h"
#include "config_store.h"
#include "fw_layout.h"
#include "hist_logger.h"
#include "ina226.h"
#include "key_input.h"
#include "lm75bd.h"
#include "meter_engine.h"
#include "st7789.h"
#include "ui_boot_logos.h"
#include "ui_frme.h"
#include "usb_proto.h"
#include "usbd_cdc_if.h"
#include "w25q80.h"
#include <string.h>

I2C_HandleTypeDef hi2c1;
SPI_HandleTypeDef hspi2;
TIM_HandleTypeDef htim2;

static const FlashDev_t *g_flash = NULL;
static DeviceConfig_t    g_cfg;
static HistLogger_t      g_hist;
static MeterEngine_t     g_meter;
static MeterSnapshot_t   g_snap;
static MeterSnapshot_t   g_disp_snap;
static UsbProto_t        g_usb_proto;
static KeyInput_t        g_keys;
static UiState_t         g_ui;
static uint32_t          g_uptime_100ms = 0U;
static bool              g_flash_ok = false;

void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_I2C1_Init(void);
static void MX_SPI2_Init(void);
static void MX_TIM2_Init(void);

static uint8_t read_keys_raw(void) {
  uint8_t k = 0U;
  if (HAL_GPIO_ReadPin(KEY1_PORT, KEY1_PIN) == GPIO_PIN_RESET) k |= KEY_MASK_1;
  if (HAL_GPIO_ReadPin(KEY2_PORT, KEY2_PIN) == GPIO_PIN_RESET) k |= KEY_MASK_2;
  return k;
}

static void proto_get_live(MeterSnapshot_t *snap, uint32_t *uptime_100ms, uint8_t *keys_raw) {
  if (snap) *snap = g_snap;
  if (uptime_100ms) *uptime_100ms = g_uptime_100ms;
  if (keys_raw) *keys_raw = read_keys_raw();
}

static uint8_t g_prev_lcd_rot = 0xFFU;
static uint8_t g_prev_lcd_inv = 0xFFU;
static uint8_t g_prev_lcd_bgr = 0xFFU;

static void proto_apply_cfg(const DeviceConfig_t *cfg) {
  meter_update_cfg(&g_meter, cfg);
  ui_frme_set_anim_cfg(cfg->ui_anim_flags, cfg->anim_speed);
  if (cfg->lcd_rotation != g_prev_lcd_rot || cfg->lcd_invert != g_prev_lcd_inv ||
      cfg->lcd_bgr != g_prev_lcd_bgr) {
    g_prev_lcd_rot = cfg->lcd_rotation;
    g_prev_lcd_inv = cfg->lcd_invert;
    g_prev_lcd_bgr = cfg->lcd_bgr;
    st7789_init(cfg->lcd_rotation, cfg->lcd_invert, cfg->lcd_bgr);
    ui_frme_init();
  }
  st7789_set_backlight(cfg->backlight_pct);
}

static void proto_energy_reset(void) {
  meter_reset_stats(&g_meter);
  ui_frme_wave_clear();
}

static void proto_request_reset(void) {
  HAL_Delay(60U);
  NVIC_SystemReset();
}

static void save_cfg_if_dirty(void) {
  if (!g_ui.cfg_dirty) return;
  if (g_flash_ok) {
    (void)config_save(g_flash, &g_cfg);
  }
  g_ui.cfg_dirty = false;
}

static uint8_t encode_toast_code(const char *txt, uint8_t ticks) {
  if (ticks == 0U || !txt) return USB_TOAST_NONE;
  if (strcmp(txt, "ROT") == 0) return USB_TOAST_ROT;
  if (strcmp(txt, "RST") == 0) return USB_TOAST_RST;
  if (strcmp(txt, "CLR") == 0) return USB_TOAST_CLR;
  if (strcmp(txt, "SAVED") == 0) return USB_TOAST_SAVED;
  return USB_TOAST_NONE;
}

static void sync_usb_ui_mirror(void) {
  g_usb_proto.ui_page = (uint8_t)g_ui.page;
  g_usb_proto.ui_sub_packed =
      (uint8_t)(((uint8_t)g_ui.main_sub & 0x03U) |
                (((uint8_t)g_ui.wave_ch & 0x03U) << 2U) |
                (g_ui.wave_slow ? 0x10U : 0x00U) |
                (((uint8_t)g_ui.set_item & 0x07U) << 5U));
  uint8_t meta = 0U;
  if (g_ui.cfg_dirty) meta |= USB_UI_META_CFG_DIRTY;
  if (g_ui.toast_ticks > 0U && g_ui.toast_text != NULL) meta |= USB_UI_META_TOAST_ACTIVE;
  if (g_ui.log_paused) meta |= USB_UI_META_LOG_PAUSED;
  if (g_ui.flash_ok) meta |= USB_UI_META_FLASH_OK;
  if (g_ui.hold_active) meta |= USB_UI_META_HOLD_ACTIVE;
  g_usb_proto.ui_meta = meta;
  g_usb_proto.toast_code = encode_toast_code(g_ui.toast_text, g_ui.toast_ticks);
}

static void trigger_toast(const char *txt, uint16_t color) {
  g_ui.toast_text = txt;
  g_ui.toast_color = color;
  g_ui.toast_ticks = 12U;
}

static void handle_key_event(KeyEvent_t evt) {
  if (evt == KEY_EVT_NONE) return;

  if (evt == KEY_EVT_COMBO_LONG) {
    g_cfg.lcd_rotation = g_cfg.lcd_rotation ? 0U : 1U;
    proto_apply_cfg(&g_cfg);
    if (g_flash_ok) (void)config_save(g_flash, &g_cfg);
    g_ui.cfg_dirty = false;
    trigger_toast("ROT", COLOR_CYAN);
    return;
  }

  switch (g_ui.page) {
    case UI_PAGE_MAIN:
      if (evt == KEY_EVT_KEY1_SHORT) {
        g_ui.page = UI_PAGE_STATS;
      } else if (evt == KEY_EVT_KEY1_LONG) {
        g_ui.hold_active = !g_ui.hold_active;
        if (!g_ui.hold_active) g_disp_snap = g_snap;
      } else if (evt == KEY_EVT_KEY2_SHORT) {
        g_ui.main_sub = (UiMainSub_t)((g_ui.main_sub + 1U) % UI_MAIN_SUB_COUNT);
      } else if (evt == KEY_EVT_KEY2_LONG) {
        meter_reset_stats(&g_meter);
        ui_frme_wave_clear();
        trigger_toast("RST", COLOR_GREEN);
      }
      break;

    case UI_PAGE_STATS:
      if (evt == KEY_EVT_KEY1_SHORT) {
        g_ui.page = UI_PAGE_WAVE;
      } else if (evt == KEY_EVT_KEY1_LONG || evt == KEY_EVT_KEY2_SHORT) {
        g_ui.hold_active = !g_ui.hold_active;
        if (!g_ui.hold_active) g_disp_snap = g_snap;
      } else if (evt == KEY_EVT_KEY2_LONG) {
        meter_reset_stats(&g_meter);
        ui_frme_wave_clear();
        trigger_toast("RST", COLOR_GREEN);
      }
      break;

    case UI_PAGE_WAVE:
      if (evt == KEY_EVT_KEY1_SHORT) {
        g_ui.page = UI_PAGE_SET;
      } else if (evt == KEY_EVT_KEY1_LONG) {
        g_ui.hold_active = !g_ui.hold_active;
        if (!g_ui.hold_active) g_disp_snap = g_snap;
      } else if (evt == KEY_EVT_KEY2_SHORT) {
        g_ui.wave_ch = (UiWaveCh_t)((g_ui.wave_ch + 1U) % UI_WAVE_CH_COUNT);
      } else if (evt == KEY_EVT_KEY2_LONG) {
        g_ui.wave_slow = !g_ui.wave_slow;
      }
      break;

    case UI_PAGE_SET:
      if (evt == KEY_EVT_KEY1_SHORT) {
        g_ui.set_item = (UiSetItem_t)((g_ui.set_item + 1U) % UI_SET_COUNT);
      } else if (evt == KEY_EVT_KEY1_LONG) {
        save_cfg_if_dirty();
        g_ui.page = UI_PAGE_MAIN;
      } else if (evt == KEY_EVT_KEY2_SHORT) {
        switch (g_ui.set_item) {
          case UI_SET_BL: {
            static const uint8_t bl_steps[4] = {15U, 40U, 70U, 100U};
            uint8_t next = bl_steps[0];
            for (uint8_t i = 0U; i < 4U; i++) {
              if (g_cfg.backlight_pct < bl_steps[i]) {
                next = bl_steps[i];
                break;
              }
            }
            g_cfg.backlight_pct = next;
            st7789_set_backlight(g_cfg.backlight_pct);
            g_ui.cfg_dirty = true;
            break;
          }
          case UI_SET_ROT:
            g_cfg.lcd_rotation = g_cfg.lcd_rotation ? 0U : 1U;
            proto_apply_cfg(&g_cfg);
            g_ui.cfg_dirty = true;
            break;
          case UI_SET_INV:
            g_cfg.lcd_invert = g_cfg.lcd_invert ? 0U : 1U;
            proto_apply_cfg(&g_cfg);
            g_ui.cfg_dirty = true;
            break;
          case UI_SET_BOOT:
            g_cfg.boot_anim_disable = g_cfg.boot_anim_disable ? 0U : 1U;
            g_ui.cfg_dirty = true;
            break;
          case UI_SET_LOG:
            if (g_flash_ok) g_ui.log_paused = !g_ui.log_paused;
            break;
          case UI_SET_CLR:
            meter_reset_stats(&g_meter);
            ui_frme_wave_clear();
            trigger_toast("CLR", COLOR_GREEN);
            break;
          case UI_SET_EXIT:
            save_cfg_if_dirty();
            g_ui.page = UI_PAGE_MAIN;
            break;
          default:
            break;
        }
      } else if (evt == KEY_EVT_KEY2_LONG) {
        save_cfg_if_dirty();
        trigger_toast("SAVED", COLOR_GREEN);
      }
      break;

    default:
      g_ui.page = UI_PAGE_MAIN;
      break;
  }

  sync_usb_ui_mirror();
}

int main(void) {
  HAL_Init();
  SystemClock_Config();
  MX_GPIO_Init();
  MX_TIM2_Init();
  MX_I2C1_Init();
  MX_SPI2_Init();

  st7789_set_backlight(0U);

  g_flash = w25q80_init_and_get_dev(&hspi2);
  uint32_t jedec = g_flash ? g_flash->jedec_id() : 0U;
  g_flash_ok = (jedec != 0U && jedec != 0xFFFFFFUL);

  if (g_flash_ok) {
    (void)config_load(g_flash, &g_cfg);
    hist_init(&g_hist, g_flash);
  } else {
    config_defaults(&g_cfg);
    hist_init(&g_hist, NULL);
  }

  memset(&g_ui, 0, sizeof(g_ui));
  g_ui.page = UI_PAGE_MAIN;
  g_ui.main_sub = UI_MAIN_SUB_ENERGY;
  g_ui.wave_ch = UI_WAVE_CH_P;
  g_ui.flash_ok = g_flash_ok;
  key_input_init(&g_keys);

  meter_update_cfg(&g_meter, &g_cfg);
  st7789_init(g_cfg.lcd_rotation, g_cfg.lcd_invert, g_cfg.lcd_bgr);
  if (!g_cfg.boot_anim_disable) {
    ui_boot_play_cfg(g_cfg.backlight_pct, &g_cfg, read_keys_raw);
  }
  g_prev_lcd_rot = g_cfg.lcd_rotation;
  g_prev_lcd_inv = g_cfg.lcd_invert;
  g_prev_lcd_bgr = g_cfg.lcd_bgr;
  ui_frme_set_anim_cfg(g_cfg.ui_anim_flags, g_cfg.anim_speed);
  ui_frme_init();
  st7789_set_backlight(g_cfg.backlight_pct);

  (void)ina226_init(&hi2c1);
  meter_init(&g_meter, &g_cfg);

  int16_t last_temp = 0;
  bool lm75_ok = (lm75bd_read_temp_01c(&hi2c1, &last_temp) == 0);

  UsbProtoOps_t usb_ops = {
      .flash = g_flash,
      .hist = &g_hist,
      .cfg = &g_cfg,
      .tx_send = usb_cdc_tx_send,
      .tx_is_busy = usb_cdc_tx_is_busy,
      .get_live = proto_get_live,
      .apply_cfg = proto_apply_cfg,
      .energy_reset = proto_energy_reset,
      .request_reset = proto_request_reset,
      .uid96 = {0},
  };
  memcpy(usb_ops.uid96, (const void *)UID_BASE, 12U);
  usb_proto_init(&g_usb_proto, &usb_ops);
  sync_usb_ui_mirror();
  usb_cdc_device_init(&g_usb_proto);

  uint32_t t10 = HAL_GetTick();
  uint32_t t_anim = t10;
  uint32_t t100 = t10;
  uint32_t t500 = t10;
  bool     wave_mid_rendered = false;

  while (1) {
    uint32_t now = HAL_GetTick();

    if ((now - t10) >= 10U) {
      uint32_t dt = now - t10;
      t10 = now;
      if (dt > 100U) dt = 100U;

      KeyEvent_t evt = key_input_step(&g_keys, read_keys_raw(), dt);
      if (evt != KEY_EVT_NONE) {
        handle_key_event(evt);
        ui_frme_render_state(g_ui.hold_active ? &g_disp_snap : &g_snap,
                             &g_cfg, &g_ui, usb_cdc_is_configured());
        t_anim = now;
      }

      int16_t shunt_raw = 0;
      uint16_t bus_raw = 0;
      bool ina_ok = (ina226_read_raw(&hi2c1, &shunt_raw, &bus_raw) == 0);
      meter_step_10ms(&g_meter, shunt_raw, bus_raw, ina_ok, last_temp, lm75_ok, dt);
    }

    if ((now - t_anim) >= 33U) {
      t_anim = now;
      if (ui_frme_anim_active()) {
        ui_frme_anim_tick(g_ui.hold_active ? &g_disp_snap : &g_snap,
                          &g_cfg, &g_ui, usb_cdc_is_configured());
      }
    }

    if ((now - t500) >= 500U) {
      t500 = now;
      int16_t t_tmp = 0;
      lm75_ok = (lm75bd_read_temp_01c(&hi2c1, &t_tmp) == 0);
      if (lm75_ok) last_temp = t_tmp;
    }

    if (!wave_mid_rendered && (now - t100) >= 50U &&
        g_ui.page == UI_PAGE_WAVE && !g_ui.wave_slow && !g_ui.hold_active) {
      wave_mid_rendered = true;
      ui_frme_wave_set_half_step(1U);
      ui_frme_render_state(&g_disp_snap, &g_cfg, &g_ui, usb_cdc_is_configured());
    }

    if ((now - t100) >= 100U) {
      t100 = now;
      wave_mid_rendered = false;
      g_uptime_100ms++;

      if (g_ui.toast_ticks > 0U) {
        g_ui.toast_ticks--;
      }

      meter_get_snapshot_100ms(&g_meter, &g_snap);
      if (!g_flash_ok) {
        g_snap.status_flags |= METER_FLAG_ERR_FLASH;
      } else if (g_ui.log_paused) {
        g_snap.status_flags |= METER_FLAG_LOG_PAUSED;
      } else {
        g_snap.status_flags |= METER_FLAG_LOG_ACTIVE;
      }
      if (g_usb_proto.stream_enabled) g_snap.status_flags |= METER_FLAG_USB_STREAM;
      if (g_ui.hold_active) g_snap.status_flags |= METER_FLAG_DISPLAY_HOLD;

      if (!g_ui.hold_active) {
        g_disp_snap = g_snap;
        ui_frme_wave_push(&g_snap);
      }

      if (g_flash_ok && !g_ui.log_paused) {
        hist_push_sample(&g_hist, g_uptime_100ms, g_snap.current_ma,
                         g_snap.voltage_mv, g_snap.temp_01c);
      }

      uint32_t o = 0U, n = 0U, c = 0U;
      hist_get_info(&g_hist, &o, &n, &c);
      g_ui.log_count = c;
      g_ui.flash_ok = g_flash_ok;

      sync_usb_ui_mirror();
      ui_frme_render_state(g_ui.hold_active ? &g_disp_snap : &g_snap,
                           &g_cfg, &g_ui, usb_cdc_is_configured());
      usb_proto_send_live(&g_usb_proto, &g_snap, g_uptime_100ms, n, read_keys_raw());
    }

    usb_proto_poll(&g_usb_proto);
    if (g_flash_ok) {
      hist_poll(&g_hist);
    }
  }
}

static void MX_GPIO_Init(void) {
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /* LCD SPI pins: PA3=CS, PA4=DC, PA5=RES, PA6=SDA, PA7=SCL */
  HAL_GPIO_WritePin(GPIOA, LCD_CS_PIN | LCD_RES_PIN, GPIO_PIN_SET);
  HAL_GPIO_WritePin(GPIOA, LCD_DC_PIN | LCD_SDA_PIN | LCD_SCL_PIN, GPIO_PIN_RESET);
  GPIO_InitTypeDef gi = {0};
  gi.Pin = LCD_CS_PIN | LCD_DC_PIN | LCD_RES_PIN | LCD_SDA_PIN | LCD_SCL_PIN;
  gi.Mode = GPIO_MODE_OUTPUT_PP;
  gi.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(GPIOA, &gi);

  /* W25Q80 CS (PB12) */
  HAL_GPIO_WritePin(FLASH_CS_PORT, FLASH_CS_PIN, GPIO_PIN_SET);
  gi.Pin = FLASH_CS_PIN;
  gi.Mode = GPIO_MODE_OUTPUT_PP;
  gi.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(FLASH_CS_PORT, &gi);

  /* KEY1 (PB0), KEY2 (PB1): active-LOW; enable internal pull-up in addition to external 10k R1/R2 */
  gi.Pin = KEY1_PIN | KEY2_PIN;
  gi.Mode = GPIO_MODE_INPUT;
  gi.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOB, &gi);
}

static void MX_I2C1_Init(void) {
  hi2c1.Instance = I2C1;
  hi2c1.Init.ClockSpeed = 400000U;
  hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
  hi2c1.Init.OwnAddress1 = 0U;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0U;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK) {
    Error_Handler();
  }
}

static void MX_SPI2_Init(void) {
  hspi2.Instance = SPI2;
  hspi2.Init.Mode = SPI_MODE_MASTER;
  hspi2.Init.Direction = SPI_DIRECTION_2LINES;
  hspi2.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi2.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi2.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi2.Init.NSS = SPI_NSS_SOFT;
  hspi2.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_2; /* 36MHz / 2 = 18MHz */
  hspi2.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi2.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi2.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  if (HAL_SPI_Init(&hspi2) != HAL_OK) {
    Error_Handler();
  }
}

static void MX_TIM2_Init(void) {
  htim2.Instance = TIM2;
  htim2.Init.Prescaler = 71U; /* 72MHz / 72 = 1MHz */
  htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim2.Init.Period = 999U;   /* 1kHz PWM */
  htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_PWM_Init(&htim2) != HAL_OK) {
    Error_Handler();
  }
  TIM_OC_InitTypeDef oc = {0};
  oc.OCMode = TIM_OCMODE_PWM1;
  oc.Pulse = 999U; /* Backlight OFF initially */
  oc.OCPolarity = TIM_OCPOLARITY_HIGH;
  oc.OCFastMode = TIM_OCFAST_DISABLE;
  if (HAL_TIM_PWM_ConfigChannel(&htim2, &oc, TIM_CHANNEL_3) != HAL_OK) {
    Error_Handler();
  }
  (void)HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_3);
}

void SystemClock_Config(void) {
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};

  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) {
    Error_Handler();
  }

  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                                RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK) {
    Error_Handler();
  }

  PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_USB;
  PeriphClkInit.UsbClockSelection = RCC_USBCLKSOURCE_PLL_DIV1_5;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK) {
    Error_Handler();
  }
}

void Error_Handler(void) {
  __disable_irq();
  while (1) {
  }
}
