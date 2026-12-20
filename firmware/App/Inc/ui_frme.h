#ifndef UI_FRME_H
#define UI_FRME_H

#include <stdbool.h>
#include <stdint.h>
#include "meter_engine.h"

typedef struct {
  char     u_str[8];
  char     i_str[8];
  char     p_str[8];
  char     vp_str[10];
  char     energy_str[16];
  char     temp_str[8];
  char     state_str[4];
  uint16_t state_color;
  uint16_t temp_color;
  const char *tile1;
  uint16_t    tile1_color;
  const char *tile2;
  uint16_t    tile2_color;
  const char *tile3;
  uint16_t    tile3_color;
} UiRenderModel_t;

void ui_format_model(const MeterSnapshot_t *snap, int16_t otp_01c,
                     bool usb_connected, bool log_active, UiRenderModel_t *out);

#ifndef UI_HOST_TEST
void ui_frme_init(void);
void ui_frme_render(const MeterSnapshot_t *snap, int16_t otp_01c,
                    bool usb_connected, bool log_active);
#endif

#endif /* UI_FRME_H */
