/*
 * Copyright (c) 2024 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <lvgl.h>
#include <stdbool.h>
#include <stdint.h>

/*
 * The dongle status screen, as plain LVGL with no ZMK dependencies.
 *
 *   BT1                               top left: link (only off USB)
 *                 3:47 PM             center: Eastern time clock
 *                [cloud] 41°F         below: weather icon and temperature
 *   [icon]                    [bat]   bottom: layer, halves battery
 *
 * All setters must run on the display thread.
 */

/* Builds the screen's objects as children of `screen` and styles it. */
void screen_view_create(lv_obj_t *screen);

/* Average battery level of the halves, 0-100, as a bar, or "!" below 10; negative hides it. */
void screen_view_set_battery(int level);

/* Output link text shown top left; NULL hides it. */
void screen_view_set_link(const char *text);

/* Time from a 24-hour hour and minute, shown as 12-hour with AM/PM; a negative hour shows "--:--". */
void screen_view_set_clock(int hour, int minute);

/* Current weather: whole degrees in `unit` ('F' or 'C') and a WMO weather code. */
void screen_view_set_weather(int temperature, char unit, uint8_t wmo_code);
void screen_view_clear_weather(void);

/* Highest active layer, by display name: its icon, or the name if it has none. */
void screen_view_set_layer(const char *name);

/* Full-screen FIDO2 approval prompt drawn over everything else; rp_id may be NULL. */
void screen_view_set_fido_prompt(bool visible, const char *rp_id);
