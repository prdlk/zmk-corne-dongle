/*
 * Layer-colored underglow.
 *
 * The keymap lives on the dongle, so the halves don't know the active layer. The
 * dongle sends the highest active layer's ID to both halves as a split relay
 * event. Each half puts a proxy LED strip (zmk,layer-lighting) in front of its
 * WS2812 strip and makes it the zmk,underglow chosen node. While a layer listed
 * in the proxy's devicetree node is active, the proxy shows that layer's colors.
 * Otherwise it passes rgb_underglow's frames through unchanged.
 *
 * SPDX-License-Identifier: MIT
 */

#define DT_DRV_COMPAT zmk_layer_lighting

#include <string.h>

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <zmk/event_manager.h>

LOG_MODULE_REGISTER(layer_lighting, CONFIG_ZMK_LOG_LEVEL);

struct corne_layer_lighting_changed {
    uint8_t layer; // keymap layer ID (devicetree order), not the Studio display index
};

ZMK_EVENT_DECLARE(corne_layer_lighting_changed);
ZMK_EVENT_IMPL(corne_layer_lighting_changed);

#if IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)

#include <zmk/events/layer_state_changed.h>
#include <zmk/keymap.h>
#include <zmk/split/central.h>

static zmk_keymap_layer_id_t sent_layer;

static int layer_state_listener(const zmk_event_t *eh) {
    zmk_keymap_layer_id_t layer = zmk_keymap_layer_index_to_id(zmk_keymap_highest_layer_active());

    if (layer != sent_layer) {
        sent_layer = layer;
        raise_corne_layer_lighting_changed((struct corne_layer_lighting_changed){.layer = layer});
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(corne_layer_lighting_central, layer_state_listener);
ZMK_SUBSCRIPTION(corne_layer_lighting_central, zmk_layer_state_changed);

ZMK_RELAY_EVENT_CENTRAL_TO_PERIPHERAL(corne_layer_lighting_changed, ll, );

#else // peripheral

#include <zephyr/drivers/led_strip.h>

#include <drivers/ext_power.h>
#include <zmk/activity.h>
#include <zmk/events/activity_state_changed.h>
#include <zmk/events/split_peripheral_status_changed.h>
#include <zmk/rgb_underglow.h>
#include <zmk/workqueue.h>

ZMK_RELAY_EVENT_HANDLE(corne_layer_lighting_changed, ll, );

#define NUM_PIXELS DT_INST_PROP(0, chain_length)
#define STRIP_NODE DT_INST_PHANDLE(0, led_strip)
#define NO_LAYER UINT8_MAX
// WS2812s drop the first frame sent right after their power rail comes up.
#define POWER_UP_DELAY K_MSEC(5)

BUILD_ASSERT(NUM_PIXELS <= DT_PROP(STRIP_NODE, chain_length),
             "zmk,layer-lighting chain-length exceeds the LED strip's");

struct layer_colors {
    uint8_t layer;
    uint32_t rgb[NUM_PIXELS]; // 0xRRGGBB per LED, in chain order
};

#define LAYER_COLORS_LEN_CHECK(node)                                                               \
    BUILD_ASSERT(DT_PROP_LEN(node, colors) == NUM_PIXELS,                                          \
                 "zmk,layer-lighting: " DT_NODE_PATH(node) " needs one color per LED");
DT_INST_FOREACH_CHILD(0, LAYER_COLORS_LEN_CHECK)

#define LAYER_COLORS(node) {.layer = DT_PROP(node, layer), .rgb = DT_PROP(node, colors)},
static const struct layer_colors layers[] = {DT_INST_FOREACH_CHILD(0, LAYER_COLORS)};

static const struct device *const strip = DEVICE_DT_GET(STRIP_NODE);
static const struct device *const ext_power = DEVICE_DT_GET(DT_INST(0, zmk_ext_power_generic));

// Written by event listeners, read by render().
static uint8_t active_layer = NO_LAYER;
static bool awake = true;
static const struct layer_colors *volatile target;

// Only touched on the low-priority work queue, where rgb_underglow also writes the strip.
static const struct layer_colors *shown;
static struct led_rgb underglow_frame[NUM_PIXELS];
static struct led_rgb frame[NUM_PIXELS];
static bool powered_by_us;

static void render(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(render_work, render);

static void schedule_render(k_timeout_t delay) {
    k_work_reschedule_for_queue(zmk_workqueue_lowprio_work_q(), &render_work, delay);
}

static struct led_rgb scale(uint32_t rgb) {
    const uint32_t b = CONFIG_CORNE_LAYER_LIGHTING_BRIGHTNESS;
    return (struct led_rgb){
        .r = ((rgb >> 16) & 0xff) * b / 100,
        .g = ((rgb >> 8) & 0xff) * b / 100,
        .b = (rgb & 0xff) * b / 100,
    };
}

static void render(struct k_work *work) {
    const struct layer_colors *colors = target;

    if (colors) {
        // rgb_underglow cuts the LED power rail while it is off; hold it on while lit.
        if (ext_power_get(ext_power) <= 0) {
            ext_power_enable(ext_power);
            powered_by_us = true;
            schedule_render(POWER_UP_DELAY);
            return;
        }
        for (int i = 0; i < NUM_PIXELS; i++) {
            frame[i] = scale(colors->rgb[i]);
        }
    } else {
        if (powered_by_us) {
            bool underglow_on = false;

            powered_by_us = false;
            zmk_rgb_underglow_get_state(&underglow_on);
            if (!underglow_on) {
                ext_power_disable(ext_power);
            }
        }
        memcpy(frame, underglow_frame, sizeof(frame));
    }

    shown = colors;
    // The driver may overwrite its input, so it gets a copy, never underglow_frame.
    int err = led_strip_update_rgb(strip, frame, NUM_PIXELS);
    if (err < 0) {
        LOG_ERR("Failed to update the LED strip (%d)", err);
    }
}

static void retarget(void) {
    const struct layer_colors *colors = NULL;

    if (awake) {
        for (size_t i = 0; i < ARRAY_SIZE(layers); i++) {
            if (layers[i].layer == active_layer) {
                colors = &layers[i];
                break;
            }
        }
    }
    if (colors != target) {
        target = colors;
        schedule_render(K_NO_WAIT);
    }
}

static int layer_lighting_listener(const zmk_event_t *eh) {
    const struct corne_layer_lighting_changed *layer_ev = as_corne_layer_lighting_changed(eh);
    const struct zmk_split_peripheral_status_changed *split_ev =
        as_zmk_split_peripheral_status_changed(eh);

    if (layer_ev) {
        active_layer = layer_ev->layer;
    } else if (split_ev) {
        if (!split_ev->connected) {
            active_layer = NO_LAYER; // the dongle can't tell us when the layer is released
        }
    } else if (as_zmk_activity_state_changed(eh)) {
        awake = zmk_activity_get_state() == ZMK_ACTIVITY_ACTIVE;
    }
    retarget();
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(corne_layer_lighting, layer_lighting_listener);
ZMK_SUBSCRIPTION(corne_layer_lighting, corne_layer_lighting_changed);
ZMK_SUBSCRIPTION(corne_layer_lighting, zmk_split_peripheral_status_changed);
ZMK_SUBSCRIPTION(corne_layer_lighting, zmk_activity_state_changed);

// rgb_underglow's frames land here (it runs on the low-priority work queue too).
static int proxy_update_rgb(const struct device *dev, struct led_rgb *pixels, size_t num_pixels) {
    memcpy(underglow_frame, pixels, MIN(num_pixels, NUM_PIXELS) * sizeof(*pixels));

    if (!shown) {
        return led_strip_update_rgb(strip, pixels, num_pixels);
    }
    // Underglow turned off (and cut the power) while a layer is lit: power back up.
    if (ext_power_get(ext_power) <= 0) {
        schedule_render(K_NO_WAIT);
    }
    return 0;
}

static size_t proxy_length(const struct device *dev) { return NUM_PIXELS; }

static int proxy_init(const struct device *dev) {
    return device_is_ready(strip) && device_is_ready(ext_power) ? 0 : -ENODEV;
}

static DEVICE_API(led_strip, proxy_api) = {
    .update_rgb = proxy_update_rgb,
    .length = proxy_length,
};

DEVICE_DT_INST_DEFINE(0, proxy_init, NULL, NULL, NULL, POST_KERNEL,
                      CONFIG_CORNE_LAYER_LIGHTING_INIT_PRIORITY, &proxy_api);

#endif
