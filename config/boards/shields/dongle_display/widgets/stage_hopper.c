/*
 * Copyright (c) 2024 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <zephyr/kernel.h>

#include <zmk/display.h>
#include <zmk/event_manager.h>
#include <zmk/events/wpm_state_changed.h>
#include <zmk/wpm.h>

#include "stage_hopper.h"
#include "stage_hopper_images.h"

struct stage_hopper_anim {
    const lv_image_dsc_t *const *frames;
    size_t count;
    uint32_t duration_ms;
};

enum anim_state { ANIM_IDLE, ANIM_SLOW, ANIM_MID, ANIM_FAST };

static const struct stage_hopper_anim anims[] = {
    [ANIM_IDLE] = {stage_hopper_idle, STAGE_HOPPER_IDLE_LEN, STAGE_HOPPER_IDLE_MS},
    [ANIM_SLOW] = {stage_hopper_slow, STAGE_HOPPER_SLOW_LEN, STAGE_HOPPER_SLOW_MS},
    [ANIM_MID] = {stage_hopper_mid, STAGE_HOPPER_MID_LEN, STAGE_HOPPER_MID_MS},
    [ANIM_FAST] = {stage_hopper_fast, STAGE_HOPPER_FAST_LEN, STAGE_HOPPER_FAST_MS},
};

struct stage_hopper_state {
    uint8_t wpm;
};

static sys_slist_t widgets = SYS_SLIST_STATIC_INIT(&widgets);
static enum anim_state current_anim = ANIM_IDLE;

static enum anim_state anim_for_wpm(uint8_t wpm) {
    if (wpm < 5) {
        return ANIM_IDLE;
    }
    if (wpm < 30) {
        return ANIM_SLOW;
    }
    if (wpm < 70) {
        return ANIM_MID;
    }
    return ANIM_FAST;
}

static void start_anim(lv_obj_t *animimg, enum anim_state state) {
    const struct stage_hopper_anim *anim = &anims[state];
    // lv_animimg keeps the pointer; the frame tables have static storage.
    lv_animimg_set_src(animimg, (const void **)anim->frames, anim->count);
    lv_animimg_set_duration(animimg, anim->duration_ms);
    lv_animimg_set_repeat_count(animimg, LV_ANIM_REPEAT_INFINITE);
    lv_animimg_start(animimg);
}

static void stage_hopper_update_cb(struct stage_hopper_state state) {
    enum anim_state next = anim_for_wpm(state.wpm);
    if (next == current_anim) {
        return;
    }
    current_anim = next;

    struct zmk_widget_stage_hopper *widget;
    SYS_SLIST_FOR_EACH_CONTAINER(&widgets, widget, node) { start_anim(widget->obj, next); }
}

static struct stage_hopper_state stage_hopper_get_state(const zmk_event_t *eh) {
    return (struct stage_hopper_state){.wpm = zmk_wpm_get_state()};
}

ZMK_DISPLAY_WIDGET_LISTENER(widget_stage_hopper, struct stage_hopper_state, stage_hopper_update_cb,
                            stage_hopper_get_state)

ZMK_SUBSCRIPTION(widget_stage_hopper, zmk_wpm_state_changed);

int zmk_widget_stage_hopper_init(struct zmk_widget_stage_hopper *widget, lv_obj_t *parent) {
    widget->obj = lv_animimg_create(parent);
    start_anim(widget->obj, current_anim);

    sys_slist_append(&widgets, &widget->node);

    widget_stage_hopper_init();

    return 0;
}

lv_obj_t *zmk_widget_stage_hopper_obj(struct zmk_widget_stage_hopper *widget) {
    return widget->obj;
}
