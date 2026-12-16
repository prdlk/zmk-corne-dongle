/*
 * Copyright (c) 2024 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

/*
 * Each of these subscribes to its ZMK events and pushes the current state into
 * screen_view. Call them after screen_view_create(), on the display thread.
 */
void dongle_battery_status_init(void);
void dongle_link_status_init(void);
void dongle_layer_status_init(void);
void dongle_host_sync_init(void);
