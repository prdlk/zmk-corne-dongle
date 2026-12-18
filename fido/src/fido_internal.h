/* SPDX-License-Identifier: MIT */
/* Shared by the FIDO2 port files only. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <zephyr/kernel.h>

#define FIDO_HID_REPORT_SIZE 64

struct _USBD_HandleTypeDef;

/* fido_usb.c: next 64-byte output report from the host; false on timeout. */
bool fido_usb_receive(uint8_t frame[FIDO_HID_REPORT_SIZE], k_timeout_t timeout);
/* fido_usb.c: CTAPHID's send callback; 0 when the report was queued. */
uint8_t fido_usb_send_report(struct _USBD_HandleTypeDef *pdev, uint8_t *report, uint16_t len);

/* fido_storage.c: mounts (formats if needed) the credential store and provisions
 * the attestation key; 0 on success. */
int fido_storage_init(void);

/* fido_device.c: expires an unused U2F approval once the host stops polling. */
void fido_up_tick(void);
