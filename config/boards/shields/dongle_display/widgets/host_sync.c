/*
 * Copyright (c) 2024 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

/*
 * Clock and weather pushed from the computer over a second, vendor-defined USB
 * HID interface (usage page 0xFFCD, usage 0x01). The host writes 32-byte output
 * reports with no report ID; see host/dongle-sync.py:
 *
 *   0x01 time     u32 LE unix seconds, i16 LE UTC offset in minutes
 *   0x02 weather  i16 LE temperature, u8 unit ('F' or 'C'), u8 WMO weather code
 *
 * The dongle then keeps time on its own, so the clock keeps running between
 * syncs and while the host is away; the weather hides once it goes stale.
 *
 * The usage page must not be QMK's raw HID page (0xFF60/0x61): VIA clients such
 * as OpenMouse Desktop find keyboards by it and poll with VIA command 0x01, which
 * this protocol would read as "time = 0" and pin the clock at 12:00 AM.
 */

#include <zephyr/device.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/usb/class/usb_hid.h>
#include <zephyr/usb/usb_device.h>

#include <zephyr/logging/log.h>
LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#include <zmk/display.h>

#include "screen_view.h"
#include "status.h"

#define REPORT_SIZE 32
/* High byte of a SET_REPORT wValue. */
#define REPORT_TYPE_OUTPUT 0x02

#define MSG_TIME 0x01
#define MSG_WEATHER 0x02

#define SECONDS_PER_DAY (24 * 60 * 60)
#define WEATHER_STALE_MS (2 * 60 * 60 * 1000)

static const uint8_t report_desc[] = {
    HID_ITEM(HID_ITEM_TAG_USAGE_PAGE, HID_ITEM_TYPE_GLOBAL, 2), 0xCD, 0xFF,
    HID_USAGE(0x01),
    HID_COLLECTION(HID_COLLECTION_APPLICATION),
        HID_USAGE(0x02),
        HID_LOGICAL_MIN8(0x00),
        HID_LOGICAL_MAX16(0xFF, 0x00),
        HID_REPORT_SIZE(8),
        HID_REPORT_COUNT(REPORT_SIZE),
        HID_OUTPUT(0x02),
    HID_END_COLLECTION,
};

struct time_sync {
    /* Local (UTC + offset) seconds at `uptime_ms`. */
    int64_t local_s;
    int64_t uptime_ms;
};

struct weather_sync {
    int16_t temperature;
    char unit;
    uint8_t code;
    int64_t uptime_ms;
};

/* Written by the USB stack, read on the display thread. */
static struct k_spinlock pending_lock;
static struct time_sync pending_time;
static struct weather_sync pending_weather;
static bool time_pending;
static bool weather_pending;

/* Display thread only. */
static struct time_sync time_base;
static struct weather_sync weather;
static bool time_valid;
static bool weather_valid;

static void apply_work_cb(struct k_work *work);
static void tick_work_cb(struct k_work *work);
static K_WORK_DEFINE(apply_work, apply_work_cb);
static K_WORK_DELAYABLE_DEFINE(tick_work, tick_work_cb);

/* Refreshes the clock and weather, then runs again at the next minute boundary. */
static void tick_work_cb(struct k_work *work) {
    int64_t now_ms = k_uptime_get();
    int32_t ms_into_minute = 0;

    if (weather_valid && now_ms - weather.uptime_ms > WEATHER_STALE_MS) {
        weather_valid = false;
        screen_view_clear_weather();
    }

    if (time_valid) {
        int64_t elapsed_ms = now_ms - time_base.uptime_ms;
        int64_t local_s = time_base.local_s + elapsed_ms / 1000;
        int32_t day_s =
            (int32_t)(((local_s % SECONDS_PER_DAY) + SECONDS_PER_DAY) % SECONDS_PER_DAY);
        screen_view_set_clock(day_s / 3600, (day_s / 60) % 60);
        ms_into_minute = (day_s % 60) * 1000 + (int32_t)(elapsed_ms % 1000);
    } else {
        screen_view_set_clock(-1, 0);
    }

    k_work_reschedule_for_queue(zmk_display_work_q(), &tick_work,
                                K_MSEC(60 * 1000 - ms_into_minute));
}

static void apply_work_cb(struct k_work *work) {
    k_spinlock_key_t key = k_spin_lock(&pending_lock);
    bool got_time = time_pending;
    bool got_weather = weather_pending;
    struct time_sync new_time = pending_time;
    struct weather_sync new_weather = pending_weather;
    time_pending = false;
    weather_pending = false;
    k_spin_unlock(&pending_lock, key);

    if (got_weather) {
        weather = new_weather;
        weather_valid = true;
        screen_view_set_weather(weather.temperature, weather.unit, weather.code);
    }
    if (got_time) {
        time_base = new_time;
        time_valid = true;
    }
    tick_work_cb(NULL);
}

/* One output report from the host, `len` >= 1 bytes. */
static int handle_report(const uint8_t *msg, size_t len) {
    k_spinlock_key_t key = k_spin_lock(&pending_lock);

    switch (msg[0]) {
    case MSG_TIME:
        if (len < 7) {
            k_spin_unlock(&pending_lock, key);
            return -EINVAL;
        }
        pending_time = (struct time_sync){
            .local_s = (int64_t)sys_get_le32(&msg[1]) + (int16_t)sys_get_le16(&msg[5]) * 60,
            .uptime_ms = k_uptime_get(),
        };
        time_pending = true;
        break;
    case MSG_WEATHER:
        if (len < 5) {
            k_spin_unlock(&pending_lock, key);
            return -EINVAL;
        }
        pending_weather = (struct weather_sync){
            .temperature = (int16_t)sys_get_le16(&msg[1]),
            .unit = msg[3] == 'C' ? 'C' : 'F',
            .code = msg[4],
            .uptime_ms = k_uptime_get(),
        };
        weather_pending = true;
        break;
    default:
        k_spin_unlock(&pending_lock, key);
        LOG_WRN("Unknown host sync message 0x%02x", msg[0]);
        return -EINVAL;
    }

    k_spin_unlock(&pending_lock, key);

    if (zmk_display_is_initialized()) {
        k_work_submit_to_queue(zmk_display_work_q(), &apply_work);
    }
    return 0;
}

static int set_report_cb(const struct device *dev, struct usb_setup_packet *setup, int32_t *len,
                         uint8_t **data) {
    if ((setup->wValue >> 8) != REPORT_TYPE_OUTPUT || *len < 1) {
        return -ENOTSUP;
    }
    return handle_report(*data, *len);
}

#if IS_ENABLED(CONFIG_ENABLE_HID_INT_OUT_EP)
/*
 * With an interrupt OUT endpoint (enabled for the FIDO2 interface, and global to
 * every HID instance), hosts send output reports there instead of SET_REPORT.
 */
static void int_out_ready_cb(const struct device *dev) {
    uint8_t buf[CONFIG_HID_INTERRUPT_EP_MPS];
    uint32_t len = 0;

    if (hid_int_ep_read(dev, buf, sizeof(buf), &len) == 0 && len >= 1) {
        handle_report(buf, len);
    }
}
#endif

static const struct hid_ops ops = {
    .set_report = set_report_cb,
    IF_ENABLED(CONFIG_ENABLE_HID_INT_OUT_EP, (.int_out_ready = int_out_ready_cb,))
};

/* Must register before zmk_usb_init enables the USB stack. */
static int host_sync_usb_init(void) {
    const struct device *hid_dev = device_get_binding("HID_1");
    if (hid_dev == NULL) {
        LOG_ERR("Unable to locate the host sync HID device");
        return -ENODEV;
    }

    usb_hid_register_device(hid_dev, report_desc, sizeof(report_desc), &ops);
    return usb_hid_init(hid_dev);
}

SYS_INIT(host_sync_usb_init, APPLICATION, CONFIG_ZMK_USB_HID_INIT_PRIORITY);

/* Picks up anything the host sent before the screen existed and starts the clock. */
void dongle_host_sync_init(void) { apply_work_cb(NULL); }
