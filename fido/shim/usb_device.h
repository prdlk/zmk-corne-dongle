/* SPDX-License-Identifier: MIT */
/* Stands in for canokey's USB device layer, which is not compiled: ctaphid.c only
 * passes &usb_device through to the send callback (fido_usb.c). */
#pragma once

#include <stdint.h>

struct _USBD_HandleTypeDef {
    uint8_t unused;
};

extern struct _USBD_HandleTypeDef usb_device;
