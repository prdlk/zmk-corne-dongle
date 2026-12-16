/*
 * Copyright (c) 2024 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <zephyr/kernel.h>

#include <zmk/display.h>
#include <zmk/endpoints.h>
#include <zmk/event_manager.h>
#include <zmk/events/endpoint_changed.h>
#include <zmk/events/usb_conn_state_changed.h>
#include <zmk/usb.h>

#if IS_ENABLED(CONFIG_ZMK_BLE)
#include <zmk/ble.h>
#include <zmk/events/ble_active_profile_changed.h>
#endif

#include "screen_view.h"
#include "status.h"

/*
 * The link is only shown when the keyboard is not typing over USB:
 * "BT1" on Bluetooth profile 1, with "?" while that profile is not connected.
 */
struct link_status_state {
    enum zmk_transport transport;
    bool usb_ready;
    uint8_t profile;
    bool profile_connected;
};

static void link_status_update_cb(struct link_status_state state) {
    char text[8];

    switch (state.transport) {
    case ZMK_TRANSPORT_USB:
        if (state.usb_ready) {
            screen_view_set_link(NULL);
            return;
        }
        snprintf(text, sizeof(text), "USB?");
        break;
    case ZMK_TRANSPORT_BLE:
        snprintf(text, sizeof(text), "BT%u%s", state.profile + 1,
                 state.profile_connected ? "" : "?");
        break;
    default:
        snprintf(text, sizeof(text), "--");
        break;
    }
    screen_view_set_link(text);
}

static struct link_status_state link_status_get_state(const zmk_event_t *eh) {
    struct zmk_endpoint_instance selected = zmk_endpoint_get_selected();
    enum zmk_transport transport = selected.transport;

    /* With nothing connected, report against the transport the user picked. */
    if (transport == ZMK_TRANSPORT_NONE) {
        transport = zmk_endpoint_get_preferred_transport();
    }

    return (struct link_status_state){
        .transport = transport,
        .usb_ready = zmk_usb_is_hid_ready(),
#if IS_ENABLED(CONFIG_ZMK_BLE)
        .profile = zmk_ble_active_profile_index(),
        .profile_connected = zmk_ble_active_profile_is_connected(),
#endif
    };
}

ZMK_DISPLAY_WIDGET_LISTENER(widget_dongle_link_status, struct link_status_state,
                            link_status_update_cb, link_status_get_state)

ZMK_SUBSCRIPTION(widget_dongle_link_status, zmk_endpoint_changed);
ZMK_SUBSCRIPTION(widget_dongle_link_status, zmk_usb_conn_state_changed);
#if IS_ENABLED(CONFIG_ZMK_BLE)
ZMK_SUBSCRIPTION(widget_dongle_link_status, zmk_ble_active_profile_changed);
#endif

void dongle_link_status_init(void) { widget_dongle_link_status_init(); }
