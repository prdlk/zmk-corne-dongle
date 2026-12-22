/* SPDX-License-Identifier: MIT */
/*
 * The FIDO2 USB HID interface (CTAPHID): usage page 0xF1D0, 64-byte input and
 * output reports. It is the last legacy-stack HID instance, after ZMK's keyboard
 * (HID_0) and the clock/weather interface (HID_1) when that is enabled.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/usb/class/usb_hid.h>
#include <zephyr/usb/usb_device.h>

#include "fido_internal.h"
#include <canokey_compat.h>
#include <usb_device.h> /* fido/shim: canokey's USB handle */

LOG_MODULE_REGISTER(corne_fido_usb, CONFIG_ZMK_LOG_LEVEL);

BUILD_ASSERT(CONFIG_HID_INTERRUPT_EP_MPS == FIDO_HID_REPORT_SIZE,
             "CTAPHID needs 64-byte HID interrupt packets");
BUILD_ASSERT(CONFIG_USB_HID_DEVICE_COUNT == 2 + IS_ENABLED(CONFIG_ZMK_DONGLE_DISPLAY_HOST_SYNC),
             "USB_HID_DEVICE_COUNT must leave the last HID instance for FIDO2");
BUILD_ASSERT(!IS_ENABLED(CONFIG_ZMK_HID_INDICATORS),
             "the keyboard HID interface has no OUT handler; LED reports would stall on its OUT "
             "endpoint");
BUILD_ASSERT(sizeof(CTAPHID_FRAME) == FIDO_HID_REPORT_SIZE);

#define FIDO_HID_NAME (IS_ENABLED(CONFIG_ZMK_DONGLE_DISPLAY_HOST_SYNC) ? "HID_2" : "HID_1")
/* High byte of a SET_REPORT wValue. */
#define REPORT_TYPE_OUTPUT 0x02
/* Longest wait for the host to take the previous input report. */
#define SEND_TIMEOUT K_MSEC(250)

static const uint8_t report_desc[] = {
    0x06, 0xD0, 0xF1, /* Usage Page (FIDO Alliance, 0xF1D0) */
    0x09, 0x01,       /* Usage (CTAPHID) */
    0xA1, 0x01,       /* Collection (Application) */
    0x09, 0x20,       /*   Usage (Input Report Data) */
    0x15, 0x00,       /*   Logical Minimum (0) */
    0x26, 0xFF, 0x00, /*   Logical Maximum (255) */
    0x75, 0x08,       /*   Report Size (8) */
    0x95, 0x40,       /*   Report Count (64) */
    0x81, 0x02,       /*   Input (Data, Var, Abs) */
    0x09, 0x21,       /*   Usage (Output Report Data) */
    0x15, 0x00,       /*   Logical Minimum (0) */
    0x26, 0xFF, 0x00, /*   Logical Maximum (255) */
    0x75, 0x08,       /*   Report Size (8) */
    0x95, 0x40,       /*   Report Count (64) */
    0x91, 0x02,       /*   Output (Data, Var, Abs) */
    0xC0,             /* End Collection */
};

/* A 1300-byte CTAP message is 23 frames. A full queue drops frames; the host's
 * CTAPHID timeout recovers. */
K_MSGQ_DEFINE(fido_rx_q, FIDO_HID_REPORT_SIZE, 32, 4);
/* Free when the IN endpoint can take another report. */
static K_SEM_DEFINE(tx_sem, 1, 1);

static const struct device *hid_dev;

/*
 * The nRF USB driver transmits straight from the caller's buffer, and canokey
 * rebuilds its frame for the next report before this one has gone out, so each
 * report is copied here once the endpoint is free.
 */
static uint8_t tx_buf[FIDO_HID_REPORT_SIZE] __aligned(4);

/* canokey's ctaphid.c passes this through to fido_usb_send_report(). */
struct _USBD_HandleTypeDef usb_device;

static void enqueue(const uint8_t *data, size_t len) {
    uint8_t frame[FIDO_HID_REPORT_SIZE] = {0};

    memcpy(frame, data, MIN(len, sizeof(frame)));
    if (k_msgq_put(&fido_rx_q, frame, K_NO_WAIT) != 0) {
        LOG_WRN("CTAPHID frame dropped");
    }
}

static void int_out_ready_cb(const struct device *dev) {
    uint8_t buf[FIDO_HID_REPORT_SIZE];
    uint32_t len = 0;

    if (hid_int_ep_read(dev, buf, sizeof(buf), &len) == 0 && len >= 1) {
        enqueue(buf, len);
    }
}

static void int_in_ready_cb(const struct device *dev) { k_sem_give(&tx_sem); }

static int set_report_cb(const struct device *dev, struct usb_setup_packet *setup, int32_t *len,
                         uint8_t **data) {
    if ((setup->wValue >> 8) != REPORT_TYPE_OUTPUT || *len < 1 ||
        *len > FIDO_HID_REPORT_SIZE) {
        return -ENOTSUP;
    }
    enqueue(*data, *len);
    return 0;
}

static const struct hid_ops ops = {
    .set_report = set_report_cb,
    .int_in_ready = int_in_ready_cb,
    .int_out_ready = int_out_ready_cb,
};

bool fido_usb_receive(uint8_t frame[FIDO_HID_REPORT_SIZE], k_timeout_t timeout) {
    return k_msgq_get(&fido_rx_q, frame, timeout) == 0;
}

uint8_t fido_usb_send_report(struct _USBD_HandleTypeDef *pdev, uint8_t *report, uint16_t len) {
    ARG_UNUSED(pdev);

    /*
     * On a timeout the write is still tried: a bus reset can lose the completion
     * that frees the endpoint, and waiting for it would block every later report.
     * A still-busy endpoint fails the write and the frame is dropped.
     */
    (void)k_sem_take(&tx_sem, SEND_TIMEOUT);
    memcpy(tx_buf, report, MIN(len, sizeof(tx_buf)));
    if (hid_int_ep_write(hid_dev, tx_buf, MIN(len, sizeof(tx_buf)), NULL) != 0) {
        k_sem_give(&tx_sem);
        return 1;
    }
    return 0;
}

/* Must register before zmk_usb_init enables the USB stack. */
static int fido_usb_init(void) {
    hid_dev = device_get_binding(FIDO_HID_NAME);
    if (hid_dev == NULL) {
        LOG_ERR("Unable to locate the FIDO2 HID device");
        return -ENODEV;
    }

    usb_hid_register_device(hid_dev, report_desc, sizeof(report_desc), &ops);
    return usb_hid_init(hid_dev);
}

SYS_INIT(fido_usb_init, APPLICATION, CONFIG_ZMK_USB_HID_INIT_PRIORITY);
