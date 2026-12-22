/**
 * @file ui_boot_logos.h
 * @brief RLE-compressed boot logo assets and splash animation entry point.
 */
#ifndef UI_BOOT_LOGOS_H
#define UI_BOOT_LOGOS_H

#include <stdint.h>
#include "fw_layout.h"

#define BOOT_FF_MARK_W 144U
#define BOOT_FF_MARK_H 70U
#define BOOT_FF_WORD_W 144U
#define BOOT_FF_WORD_H 16U
#define BOOT_TF_LOGO_W 172U
#define BOOT_TF_LOGO_H 90U

#define BOOT_FF_MARK_RLE_LEN 917U
#define BOOT_FF_WORD_RLE_LEN 816U
#define BOOT_TF_LOGO_RLE_LEN 1637U

extern const uint8_t g_boot_ff_mark_lz[];
extern const uint32_t g_boot_ff_mark_lz_len;
extern const uint8_t g_boot_ff_word_lz[];
extern const uint32_t g_boot_ff_word_lz_len;
extern const uint8_t g_boot_tf_logo_lz[];
extern const uint32_t g_boot_tf_logo_lz_len;

void ui_boot_play(uint8_t target_bl_pct, uint8_t (*read_keys)(void));
void ui_boot_play_cfg(uint8_t target_bl_pct, const DeviceConfig_t *cfg,
                      uint8_t (*read_keys)(void));

#endif /* UI_BOOT_LOGOS_H */
