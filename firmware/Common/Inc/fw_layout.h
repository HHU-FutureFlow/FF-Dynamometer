/**
 * @file fw_layout.h
 * @brief Internal/external Flash memory map and packed ABI structs.
 */
#ifndef FW_LAYOUT_H
#define FW_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

/* Internal STM32F103C8T6 Flash layout (64 KB total) */
#define BL_FLASH_ORIGIN        0x08000000UL
#define BL_MAX_SIZE            4096U
#define APP_FLASH_ORIGIN       0x08001000UL
#define APP_MAX_SIZE           61440U
#define INT_FLASH_PAGE_SIZE    1024U
#define INT_FLASH_END          0x08010000UL

/* External W25Q80 SPI NOR Flash layout (1024 KB = 256 * 4 KB sectors) */
#define W25Q_PAGE_SIZE             256U
#define W25Q_SECTOR_SIZE           4096U
#define W25Q_TOTAL_SIZE            (1024UL * 1024UL)

#define W25Q_OTA_IMG_ADDR          0x000000UL
#define W25Q_OTA_IMG_SECTORS       15U
#define W25Q_OTA_HDR_ADDR          0x00F000UL

#define W25Q_CFG_A_ADDR            0x010000UL
#define W25Q_CFG_B_ADDR            0x011000UL
#define W25Q_CFG_SLOTS_PER_SECTOR  (W25Q_SECTOR_SIZE / sizeof(DeviceConfig_t))

#define W25Q_LOG_START_ADDR        0x012000UL
#define W25Q_LOG_SECTOR_COUNT      238U
#define W25Q_LOG_RECORDS_PER_PAGE  (W25Q_PAGE_SIZE / sizeof(HistRecord_t))
#define W25Q_LOG_RECORDS_PER_SECTOR (W25Q_SECTOR_SIZE / sizeof(HistRecord_t))

/* OTA header & state definitions */
#define OTA_MAGIC       0x4F544131UL /* "OTA1" */
#define OTA_STATE_EMPTY 0xFFFFFFFFUL
#define OTA_STATE_STAGED 0x53544147UL /* "STAG" */
#define OTA_STATE_DONE  0x444F4E45UL /* "DONE" */
#define OTA_STATE_FAIL  0x4641494CUL /* "FAIL" */

/* Config magic */
#define CFG_MAGIC       0x43464731UL /* "CFG1" */

/* Legacy boot animation feature flags (offset 47; unused, kept for ABI compat) */
#define BOOT_ANIM_DIS_STARS    (1U << 0) /* Astra twinkling starfield */
#define BOOT_ANIM_DIS_CURTAIN  (1U << 1) /* Horizon curtain line sweep */
#define BOOT_ANIM_DIS_SHIMMER  (1U << 2) /* Brand hexagon shimmer sweep */
#define BOOT_ANIM_DIS_TF_LOGO  (1U << 3) /* Act 2 secondary logo */
#define BOOT_ANIM_FLAGS_MASK   0x0FU

/* UI Astra animation feature disable flags (offset 48; 0 = all enabled) */
#define UI_ANIM_DIS_ALL        (1U << 0) /* Master disable for UI animations */
#define UI_ANIM_DIS_WIPE       (1U << 1) /* Page transition shutter wipe */
#define UI_ANIM_DIS_PIPS       (1U << 2) /* Elastic sliding page indicator */
#define UI_ANIM_DIS_CHROME     (1U << 3) /* Divider unfold */
#define UI_ANIM_DIS_BARS       (1U << 4) /* Smooth VP & backlight bars */
#define UI_ANIM_DIS_SLIDE      (1U << 5) /* Main sub-item text slide-up */
#define UI_ANIM_DIS_LIST       (1U << 6) /* Setup sliding selector & scrollbar */
#define UI_ANIM_DIS_TOAST      (1U << 7) /* Floating toast slide animation */

/* Shared animation speed preset (offset 49) */
#define ANIM_SPEED_NORMAL      0U
#define ANIM_SPEED_FAST        1U
#define ANIM_SPEED_SLOW        2U

/* Boot animation hold duration preset (offset 50) */
#define BOOT_HOLD_NORMAL       0U
#define BOOT_HOLD_SHORT        1U
#define BOOT_HOLD_LONG         2U

/* Buzzer alarm disable flags (offset 57; 0 = all enabled) */
#define BUZ_DIS_ALL            (1U << 0) /* Master buzzer mute */
#define BUZ_DIS_OV             (1U << 1) /* Mute over-voltage alarm */
#define BUZ_DIS_UV             (1U << 2) /* Mute under-voltage alarm */
#define BUZ_DIS_OC             (1U << 3) /* Mute over-current alarm */
#define BUZ_DIS_OP             (1U << 4) /* Mute over-power alarm */
#define BUZ_DIS_OT             (1U << 5) /* Mute over-temperature alarm */
#define BUZ_DIS_ERR            (1U << 6) /* Mute hard/sensor ERR alarm */

/* Firmware version constant */
#define FW_VERSION_U32  0x00010402UL /* v1.4.2 */
#define BL_VERSION_U16  0x0100U      /* v1.0 */

typedef struct __attribute__((packed)) {
  uint32_t magic;
  uint32_t version;
  uint32_t image_size;
  uint32_t image_crc32;
  uint32_t state;
  uint32_t header_crc32;
} OtaHeader_t;

typedef struct __attribute__((packed)) {
  uint32_t magic;
  uint32_t seq;
  uint32_t shunt_uohm;
  uint32_t v_gain_ppm;
  int32_t  v_offset_mv;
  uint32_t i_gain_ppm;
  int32_t  i_offset_ma;
  uint32_t ovp_mv;
  uint32_t ocp_ma;
  int16_t  otp_01c;
  uint16_t vp_min_mv;
  uint16_t vp_max_mv;
  uint8_t  backlight_pct;
  uint8_t  lcd_rotation;
  uint8_t  lcd_invert;
  uint8_t  lcd_bgr;
  uint8_t  boot_anim_disable;
  uint8_t  boot_anim_flags;
  uint8_t  ui_anim_flags;
  uint8_t  anim_speed;
  uint8_t  boot_anim_hold;
  uint16_t uvp_mv;        /* Under-voltage alarm threshold in mV (0 = disabled) */
  uint32_t opp_mw;        /* Over-power alarm threshold in mW (0 = disabled) */
  uint8_t  buzzer_flags;  /* BUZ_DIS_* bitmask (0 = all enabled) */
  uint8_t  buzzer_sound;  /* BUZ_SND_* preset ID (0..6) */
  uint8_t  buzzer_volume; /* BUZ_VOL_* preset ID (0=std, 1=low, 2=high) */
  uint32_t crc32;
} DeviceConfig_t;

typedef struct __attribute__((packed)) {
  uint32_t seq;
  uint32_t uptime_100ms;
  int32_t  current_ma;
  uint16_t voltage_mv;
  int16_t  temp_01c;
} HistRecord_t;

_Static_assert(sizeof(OtaHeader_t) == 24U, "OtaHeader_t must be 24 bytes");
_Static_assert(offsetof(OtaHeader_t, header_crc32) == 20U, "header_crc32 offset");
_Static_assert(sizeof(DeviceConfig_t) == 64U, "DeviceConfig_t must be 64 bytes");
_Static_assert(offsetof(DeviceConfig_t, uvp_mv) == 51U, "uvp_mv offset");
_Static_assert(offsetof(DeviceConfig_t, opp_mw) == 53U, "opp_mw offset");
_Static_assert(offsetof(DeviceConfig_t, buzzer_flags) == 57U, "buzzer_flags offset");
_Static_assert(offsetof(DeviceConfig_t, buzzer_sound) == 58U, "buzzer_sound offset");
_Static_assert(offsetof(DeviceConfig_t, buzzer_volume) == 59U, "buzzer_volume offset");
_Static_assert(offsetof(DeviceConfig_t, crc32) == 60U, "crc32 offset");
_Static_assert(sizeof(HistRecord_t) == 16U, "HistRecord_t must be 16 bytes");

#endif /* FW_LAYOUT_H */
