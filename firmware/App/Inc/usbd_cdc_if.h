/**
 * @file usbd_cdc_if.h
 * @brief STM32 USB Full-Speed CDC interface glue for usb_proto.
 */
#ifndef __USBD_CDC_IF_H
#define __USBD_CDC_IF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "usbd_cdc.h"
#include "usb_proto.h"

void usb_cdc_device_init(UsbProto_t *proto);
int  usb_cdc_tx_send(const uint8_t *buf, size_t len);
bool usb_cdc_tx_is_busy(void);
bool usb_cdc_is_configured(void);

#endif /* __USBD_CDC_IF_H */
