/*
 * Copyright (c) 2024 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <zephyr/kernel.h>

#include <zmk/ble.h>
#include <zmk/display.h>
#include <zmk/event_manager.h>
#include <zmk/events/battery_state_changed.h>
#include <zmk/split/central.h>

#include "screen_view.h"
#include "status.h"

/* State of charge per half; 0 while a half is disconnected or not yet reported. */
static uint8_t levels[ZMK_SPLIT_BLE_PERIPHERAL_COUNT];

struct battery_status_state {
    int average;
};

static void battery_status_update_cb(struct battery_status_state state) {
    screen_view_set_battery(state.average);
}

/* Runs under the listener mutex, so `levels` needs no extra locking. */
static struct battery_status_state battery_status_get_state(const zmk_event_t *eh) {
    const struct zmk_peripheral_battery_state_changed *ev =
        eh != NULL ? as_zmk_peripheral_battery_state_changed(eh) : NULL;

    if (ev != NULL) {
        if (ev->source < ARRAY_SIZE(levels)) {
            levels[ev->source] = ev->state_of_charge;
        }
    } else {
        for (uint8_t i = 0; i < ARRAY_SIZE(levels); i++) {
            zmk_split_central_get_peripheral_battery_level(i, &levels[i]);
        }
    }

    /* Average only the halves that report a level, so one asleep half doesn't halve it. */
    int sum = 0;
    int count = 0;
    for (uint8_t i = 0; i < ARRAY_SIZE(levels); i++) {
        if (levels[i] > 0) {
            sum += levels[i];
            count++;
        }
    }

    return (struct battery_status_state){
        .average = count > 0 ? (sum + count / 2) / count : -1,
    };
}

ZMK_DISPLAY_WIDGET_LISTENER(widget_dongle_battery_status, struct battery_status_state,
                            battery_status_update_cb, battery_status_get_state)

ZMK_SUBSCRIPTION(widget_dongle_battery_status, zmk_peripheral_battery_state_changed);

void dongle_battery_status_init(void) { widget_dongle_battery_status_init(); }
