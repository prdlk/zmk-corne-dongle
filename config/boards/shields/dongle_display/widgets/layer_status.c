/*
 * Copyright (c) 2020 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <zephyr/kernel.h>

#include <zmk/display.h>
#include <zmk/event_manager.h>
#include <zmk/events/layer_state_changed.h>
#include <zmk/keymap.h>

#include "screen_view.h"
#include "status.h"

struct layer_status_state {
    zmk_keymap_layer_index_t index;
    const char *name;
};

static void layer_status_update_cb(struct layer_status_state state) {
    if (state.name != NULL && state.name[0] != '\0') {
        screen_view_set_layer(state.name);
        return;
    }

    char text[4];
    snprintf(text, sizeof(text), "%u", state.index);
    screen_view_set_layer(text);
}

static struct layer_status_state layer_status_get_state(const zmk_event_t *eh) {
    zmk_keymap_layer_index_t index = zmk_keymap_highest_layer_active();
    return (struct layer_status_state){
        .index = index,
        .name = zmk_keymap_layer_name(zmk_keymap_layer_index_to_id(index)),
    };
}

ZMK_DISPLAY_WIDGET_LISTENER(widget_dongle_layer_status, struct layer_status_state,
                            layer_status_update_cb, layer_status_get_state)

ZMK_SUBSCRIPTION(widget_dongle_layer_status, zmk_layer_state_changed);

void dongle_layer_status_init(void) { widget_dongle_layer_status_init(); }
