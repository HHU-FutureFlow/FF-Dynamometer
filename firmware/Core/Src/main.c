#include "main.h"
#include "board_pins.h"
#include "buzzer.h"
#include "config_store.h"
#include "fw_layout.h"
#include "hist_logger.h"
#include "ina226.h"
#include "key_input.h"
#include "lm75bd.h"
#include "meter_engine.h"
#include "st7789.h"
#include "ui_boot_logos.h"
#include "ui_fonts.h"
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
  uint32_t idr = GPIOB->IDR;
  if ((idr & KEY1_PIN) == 0U) k |= KEY_MASK_1;
  if ((idr & KEY2_PIN) == 0U) k |= KEY_MASK_2;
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

static void sync_usb_ui_mirror(void);

static void proto_on_cfg_saved(void) {
  g_ui.cfg_dirty = false;
  sync_usb_ui_mirror();
}

static void proto_energy_reset(void) {
  meter_reset_stats(&g_meter);
  ui_frme_wave_clear();
}

static void proto_buzzer_test(uint8_t sound_id, uint8_t volume) {
  buzzer_preview(sound_id, volume);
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

static void toggle_hold(void) {
  g_ui.hold_active = !g_ui.hold_active;
  if (!g_ui.hold_active) g_disp_snap = g_snap;
}

static void reset_with_toast(const char *txt) {
  proto_energy_reset();
  trigger_toast(txt, COLOR_GREEN);
}

static void handle_key_event(KeyEvent_t evt) {
  if (evt == KEY_EVT_NONE) return;

  if (evt == KEY_EVT_COMBO_LONG) {
    g_cfg.lcd_rotation = !g_cfg.lcd_rotation;
    proto_apply_cfg(&g_cfg);
    if (g_flash_ok) (void)config_save(g_flash, &g_cfg);
    g_ui.cfg_dirty = false;
    trigger_toast("ROT", COLOR_CYAN);
    return;
  }

  if (g_ui.page == UI_PAGE_SET) {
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
            if (g_cfg.backlight_pct < bl_steps[i]) { next = bl_steps[i]; break; }
          }
          g_cfg.backlight_pct = next;
          st7789_set_backlight(next);
          g_ui.cfg_dirty = true;
          break;
        }
        case UI_SET_ROT: g_cfg.lcd_rotation = !g_cfg.lcd_rotation; proto_apply_cfg(&g_cfg); g_ui.cfg_dirty = true; break;
        case UI_SET_INV: g_cfg.lcd_invert = !g_cfg.lcd_invert; proto_apply_cfg(&g_cfg); g_ui.cfg_dirty = true; break;
        case UI_SET_BOOT: g_cfg.boot_anim_disable = !g_cfg.boot_anim_disable; g_ui.cfg_dirty = true; break;
        case UI_SET_BUZ:
          g_cfg.buzzer_flags ^= BUZ_DIS_ALL;
          g_ui.cfg_dirty = true;
          if ((g_cfg.buzzer_flags & BUZ_DIS_ALL) == 0U) {
            buzzer_preview(g_cfg.buzzer_sound, g_cfg.buzzer_volume);
          }
          break;
        case UI_SET_LOG: if (g_flash_ok) g_ui.log_paused = !g_ui.log_paused; break;
        case UI_SET_CLR: reset_with_toast("CLR"); break;
        case UI_SET_EXIT: save_cfg_if_dirty(); g_ui.page = UI_PAGE_MAIN; break;
        default: break;
      }
    } else if (evt == KEY_EVT_KEY2_LONG) {
      save_cfg_if_dirty();
      trigger_toast("SAVED", COLOR_GREEN);
    }
  } else if (evt == KEY_EVT_KEY1_SHORT) {
    g_ui.page = (UiPage_t)((g_ui.page + 1U) % UI_PAGE_COUNT);
  } else if (evt == KEY_EVT_KEY1_LONG) {
    toggle_hold();
  } else if (g_ui.page == UI_PAGE_MAIN) {
    if (evt == KEY_EVT_KEY2_SHORT) g_ui.main_sub = (UiMainSub_t)((g_ui.main_sub + 1U) % UI_MAIN_SUB_COUNT);
    else if (evt == KEY_EVT_KEY2_LONG) reset_with_toast("RST");
  } else if (g_ui.page == UI_PAGE_STATS) {
    if (evt == KEY_EVT_KEY2_SHORT) toggle_hold();
    else if (evt == KEY_EVT_KEY2_LONG) reset_with_toast("RST");
  } else if (g_ui.page == UI_PAGE_WAVE) {
    if (evt == KEY_EVT_KEY2_SHORT) g_ui.wave_ch = (UiWaveCh_t)((g_ui.wave_ch + 1U) % UI_WAVE_CH_COUNT);
    else if (evt == KEY_EVT_KEY2_LONG) g_ui.wave_slow = !g_ui.wave_slow;
  } else {
    g_ui.page = UI_PAGE_MAIN;
  }

  sync_usb_ui_mirror();
}

int main(void) {
  HAL_Init();
  SystemClock_Config();
  MX_GPIO_Init();
  buzzer_init();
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
  ui_fonts_init();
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
      .on_cfg_saved = proto_on_cfg_saved,
      .energy_reset = proto_energy_reset,
      .buzzer_test = proto_buzzer_test,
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
      buzzer_step(meter_should_buzz(g_snap.status_flags, g_snap.ui_state, g_cfg.buzzer_flags),
                  g_cfg.buzzer_sound, g_cfg.buzzer_volume, dt);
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
      if (lm75_ok) {
        last_temp = t_tmp;
      } else {
        /* Retry in 100ms on transient failure instead of holding fault for 500ms */
        t500 = now - 400U;
      }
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
  RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN | RCC_APB2ENR_AFIOEN;
  RCC->APB1ENR |= RCC_APB1ENR_PWREN;
  AFIO->MAPR = (AFIO->MAPR & ~AFIO_MAPR_SWJ_CFG) | AFIO_MAPR_SWJ_CFG_JTAGDISABLE;

  /* PA2: TIM2_CH3 AF_PP 2MHz (0xA); PA3..PA7: LCD OUT_PP 50MHz (0x3) */
  GPIOA->BSRR = LCD_CS_PIN | LCD_RES_PIN | ((uint32_t)(LCD_DC_PIN | LCD_SDA_PIN | LCD_SCL_PIN) << 16U);
  GPIOA->CRL = (GPIOA->CRL & 0x000000FFU) | 0x33333A00U;

  /* PB0, PB1: KEY1/KEY2 input pull-up (0x8, ODR=1);
   * PB6, PB7: I2C1 AF_OD 50MHz (0xF) */
  GPIOB->BSRR = KEY1_PIN | KEY2_PIN | FLASH_CS_PIN | FLASH_MISO_PIN;
  GPIOB->CRL = (GPIOB->CRL & 0x00FFFF00U) | 0xFF000088U;

  /* PB12: FLASH_CS OUT_PP 50MHz (0x3); PB13,PB15: SPI2 AF_PP 50MHz (0xB); PB14: MISO IPU (0x8) */
  GPIOB->CRH = (GPIOB->CRH & 0x0000FFFFU) | 0xB8B30000U;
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
  RCC->APB1ENR |= RCC_APB1ENR_SPI2EN;
  SPI2->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI | SPI_CR1_SPE; /* 36/2 = 18 MHz */
}

static void MX_TIM2_Init(void) {
  RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;
  TIM2->PSC = 71U;    /* 72MHz / 72 = 1MHz */
  TIM2->ARR = 999U;   /* 1kHz PWM */
  TIM2->CCR3 = 999U;  /* Backlight OFF initially */
  TIM2->CCMR2 = (6U << TIM_CCMR2_OC3M_Pos); /* PWM1 on CH3 */
  TIM2->CCER = TIM_CCER_CC3E;
  TIM2->EGR = TIM_EGR_UG;
  TIM2->CR1 = TIM_CR1_CEN;
}

void SystemClock_Config(void) {
  /* Enable HSE and wait until ready */
  RCC->CR |= RCC_CR_HSEON;
  uint32_t g = 100000U;
  while ((RCC->CR & RCC_CR_HSERDY) == 0U && --g > 0U) {}

  /* Flash prefetch + 2 wait states for 72 MHz */
  FLASH->ACR = (FLASH->ACR & ~FLASH_ACR_LATENCY) | FLASH_ACR_LATENCY_2 | FLASH_ACR_PRFTBE;

  /* AHB=/1, APB1=/2 (36MHz), APB2=/1 (72MHz), PLL=HSE*9 (72MHz), USB=PLL/1.5 (48MHz) */
  RCC->CFGR = RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV2 | RCC_CFGR_PPRE2_DIV1 |
              RCC_CFGR_PLLSRC | RCC_CFGR_PLLMULL9;
  RCC->CR |= RCC_CR_PLLON;
  g = 100000U;
  while ((RCC->CR & RCC_CR_PLLRDY) == 0U && --g > 0U) {}

  RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_PLL;
  g = 100000U;
  while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL && --g > 0U) {}

  SystemCoreClock = 72000000U;
  SysTick_Config(72000U); /* 1 kHz SysTick */
}

void Error_Handler(void) {
  __disable_irq();
  while (1) {
  }
}
