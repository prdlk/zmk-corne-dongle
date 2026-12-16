/*
 * Copyright (c) 2024 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <zephyr/sys/util.h>

#include "custom_status_screen.h"
#include "widgets/screen_view.h"
#include "widgets/status.h"

lv_obj_t *zmk_display_status_screen() {
    lv_obj_t *screen = lv_obj_create(NULL);

    screen_view_create(screen);
    dongle_battery_status_init();
    dongle_link_status_init();
    dongle_layer_status_init();
#if IS_ENABLED(CONFIG_ZMK_DONGLE_DISPLAY_HOST_SYNC)
    dongle_host_sync_init();
#endif

    return screen;
}
