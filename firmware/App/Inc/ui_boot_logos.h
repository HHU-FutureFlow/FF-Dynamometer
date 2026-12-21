#ifndef UI_BOOT_LOGOS_H
#define UI_BOOT_LOGOS_H

#include <stdbool.h>
#include <stdint.h>

#define BOOT_FF_MARK_W 184U
#define BOOT_FF_MARK_H 90U
#define BOOT_FF_WORD_W 184U
#define BOOT_FF_WORD_H 21U
#define BOOT_TF_LOGO_W 224U
#define BOOT_TF_LOGO_H 117U

extern const uint8_t g_boot_ff_mark_rle[];
extern const uint32_t g_boot_ff_mark_rle_len;
extern const uint8_t g_boot_ff_word_rle[];
extern const uint32_t g_boot_ff_word_rle_len;
extern const uint8_t g_boot_tf_logo_rle[];
extern const uint32_t g_boot_tf_logo_rle_len;

void ui_boot_play(uint8_t target_bl_pct, uint8_t (*read_keys)(void));

#endif /* UI_BOOT_LOGOS_H */
