/*
 * Copyright (c) 2024 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <lvgl.h>
#include <zephyr/kernel.h>

struct zmk_widget_stage_hopper {
    sys_snode_t node;
    lv_obj_t *obj;
};

int zmk_widget_stage_hopper_init(struct zmk_widget_stage_hopper *widget, lv_obj_t *parent);
lv_obj_t *zmk_widget_stage_hopper_obj(struct zmk_widget_stage_hopper *widget);
