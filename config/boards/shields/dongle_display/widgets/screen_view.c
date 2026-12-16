/*
 * Copyright (c) 2024 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <string.h>

#include "screen_view.h"

/*
 * The panel is configured with inversion-on, so LVGL black is a lit pixel and
 * white is dark: everything drawn uses black on a white background.
 */
#define LIT lv_color_black()
#define DARK lv_color_white()

#define SMALL_FONT (&lv_font_unscii_8)
/* Montserrat 28 with only the clock's glyphs, see clock_font_28.c. */
LV_FONT_DECLARE(clock_font_28);
#define CLOCK_FONT (&clock_font_28)

#define CLOCK_Y 8
#define WEATHER_Y 40
#define MERIDIEM_GAP 3
/* unscii has no degree sign, so it is drawn as a small ring. */
#define DEGREE_SIZE 3
#define WEATHER_ICON_GAP 4
/*
 * Weather text is drawn at 95% of the small font (LV_SCALE_NONE is 100%). Only
 * the labels are scaled: the icon and degree ring are too small to survive it.
 */
#define WEATHER_TEXT_SCALE (LV_SCALE_NONE * 95 / 100)

/* FIDO2 prompt lines, top to bottom. */
#define FIDO_TITLE_Y 10
#define FIDO_GESTURE_Y 26
#define FIDO_RP_Y 46

/*
 * Battery outline; positions inside it are relative to its content area, just
 * within the 1px border. The fill keeps a 1px gap to the border.
 */
#define BATTERY_W 13
#define BATTERY_H 9
#define BATTERY_INNER_W (BATTERY_W - 2)
#define BATTERY_FILL_W (BATTERY_INNER_W - 2)
#define BATTERY_FILL_H (BATTERY_H - 4)
/* Below this level the fill is replaced by a "!" to ask for a charge. */
#define BATTERY_LOW_LEVEL 10

#define COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/*
 * Pixel-art icons, '#' is a lit pixel. They are packed into LVGL 1-bit
 * indexed images when the screen is created.
 */
#define ICON_MAX_W 11
#define ICON_MAX_H 11
#define ICON_ROW_BYTES ((ICON_MAX_W + 7) / 8)
/* Indexed images start with a 2-entry palette of 4 bytes each. */
#define ICON_PALETTE_SIZE 8

struct icon {
    const char *art[ICON_MAX_H + 1];
    uint8_t data[ICON_PALETTE_SIZE + ICON_ROW_BYTES * ICON_MAX_H];
    lv_image_dsc_t image;
};

/* Layer icons, matched to the layer's display name; other layers show their name. */
static struct {
    const char *name;
    struct icon icon;
} layer_icons[] = {
    {"Base",
     {{".....#.....",
       "....#.#....",
       "...#...#...",
       "..#.....#..",
       ".#.......#.",
       "###.....###",
       "..#.....#..",
       "..#.###.#..",
       "..#.#.#.#..",
       "..#.#.#.#..",
       "..#######..", NULL}}},
    {"Nav",
     {{".....#.....",
       "....###....",
       "...#.#.#...",
       ".....#.....",
       ".#...#...#.",
       "###########",
       ".#...#...#.",
       ".....#.....",
       "...#.#.#...",
       "....###....",
       ".....#.....", NULL}}},
    {"Symbol",
     {{"..#...#..",
       "..#...#..",
       "#########",
       "..#...#..",
       "..#...#..",
       "..#...#..",
       "#########",
       "..#...#..",
       "..#...#..", NULL}}},
    {"Fn",
     {{".....#.....",
       ".#.......#.",
       "....###....",
       "...#...#...",
       "...#...#...",
       "#..#...#..#",
       "...#...#...",
       "...#...#...",
       "....###....",
       ".#.......#.",
       ".....#.....", NULL}}},
    {"Mouse",
     {{"...#####...",
       "..#..#..#..",
       ".#...#...#.",
       ".#...#...#.",
       ".#########.",
       ".#.......#.",
       ".#.......#.",
       ".#.......#.",
       "..#.....#..",
       "...#####...", NULL}}},
    {"App",
     {{"####.####",
       "#..#.#..#",
       "#..#.#..#",
       "####.####",
       ".........",
       "####.####",
       "#..#.#..#",
       "#..#.#..#",
       "####.####", NULL}}},
    {"Lock",
     {{"...#####...",
       "..#.....#..",
       "..#.....#..",
       "..#.....#..",
       ".#########.",
       ".#########.",
       ".####.####.",
       ".####.####.",
       ".#########.",
       ".#########.", NULL}}},
    {"Click",
     {{"#.......",
       "##......",
       "#.#.....",
       "#..#....",
       "#...#...",
       "#....#..",
       "#.....#.",
       "#..####.",
       "#.##....",
       "##..#...",
       ".....#..", NULL}}},
};

enum weather_icon_id {
    WEATHER_CLEAR,
    WEATHER_PARTLY_CLOUDY,
    WEATHER_CLOUDY,
    WEATHER_FOG,
    WEATHER_RAIN,
    WEATHER_SNOW,
    WEATHER_STORM,
};

static struct icon weather_icons[] = {
    [WEATHER_CLEAR] = {{"....#....",
                        ".#.....#.",
                        "...###...",
                        "..#####..",
                        "#.#####.#",
                        "..#####..",
                        "...###...",
                        ".#.....#.",
                        "....#....", NULL}},
    [WEATHER_PARTLY_CLOUDY] = {{"..#........",
                                "#...#......",
                                ".###.......",
                                ".##..###...",
                                "#..##...#..",
                                "..#......#.",
                                ".#........#",
                                ".#........#",
                                "..########.", NULL}},
    [WEATHER_CLOUDY] = {{"....###....",
                         "..##...#...",
                         ".#......##.",
                         "#.........#",
                         "#.........#",
                         ".#########.", NULL}},
    [WEATHER_FOG] = {{"#########",
                      ".........",
                      ".#######.",
                      ".........",
                      "#########",
                      ".........",
                      "..#####..", NULL}},
    [WEATHER_RAIN] = {{"...###...",
                       ".##...#..",
                       "#......##",
                       "#.......#",
                       ".#######.",
                       ".........",
                       ".#..#..#.",
                       "#..#..#..", NULL}},
    [WEATHER_SNOW] = {{"...###...",
                       ".##...#..",
                       "#......##",
                       "#.......#",
                       ".#######.",
                       ".........",
                       ".#..#..#.",
                       ".........",
                       "...#..#..", NULL}},
    [WEATHER_STORM] = {{"...###...",
                        ".##...#..",
                        "#......##",
                        "#...#...#",
                        ".##.#.##.",
                        "...##....",
                        "....##...",
                        "....#....",
                        "...#.....", NULL}},
};

static lv_style_t screen_style;
static lv_style_t outline_style;
static lv_style_t solid_style;

static struct {
    lv_obj_t *battery_icon;
    lv_obj_t *battery_fill;
    lv_obj_t *battery_nub;
    lv_obj_t *battery_alert_stem;
    lv_obj_t *battery_alert_dot;
    lv_obj_t *link;
    lv_obj_t *clock;
    lv_obj_t *meridiem;
    lv_obj_t *weather;
    lv_obj_t *weather_icon;
    lv_obj_t *temperature;
    lv_obj_t *degree;
    lv_obj_t *unit;
    lv_obj_t *layer_icon;
    lv_obj_t *layer_name;
    lv_obj_t *fido;
    lv_obj_t *fido_rp;
} view;

/* Packs the ASCII art into an LVGL 1-bit indexed image: index 1 is lit. */
static void pack_icon(struct icon *icon) {
    static const uint8_t palette[ICON_PALETTE_SIZE] = {
        0xff, 0xff, 0xff, 0xff, /* index 0: white, dark on this panel */
        0x00, 0x00, 0x00, 0xff, /* index 1: black, lit */
    };
    uint32_t w = strlen(icon->art[0]);
    uint32_t h = 0;

    memcpy(icon->data, palette, sizeof(palette));
    for (; icon->art[h] != NULL; h++) {
        uint8_t *row = &icon->data[ICON_PALETTE_SIZE + h * ICON_ROW_BYTES];
        for (uint32_t x = 0; x < w; x++) {
            if (icon->art[h][x] == '#') {
                row[x / 8] |= 0x80 >> (x % 8);
            }
        }
    }

    icon->image = (lv_image_dsc_t){
        .header.magic = LV_IMAGE_HEADER_MAGIC,
        .header.cf = LV_COLOR_FORMAT_I1,
        .header.w = w,
        .header.h = h,
        .header.stride = ICON_ROW_BYTES,
        .data_size = ICON_PALETTE_SIZE + ICON_ROW_BYTES * h,
        .data = icon->data,
    };
}

static void set_visible(lv_obj_t *obj, bool visible) {
    if (visible) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

static lv_obj_t *create_box(lv_obj_t *parent, lv_style_t *style, int32_t w, int32_t h) {
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    if (style != NULL) {
        lv_obj_add_style(obj, style, LV_PART_MAIN);
    }
    lv_obj_set_size(obj, w, h);
    return obj;
}

static lv_obj_t *create_label(lv_obj_t *parent) {
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text_static(label, "");
    return label;
}

static lv_obj_t *create_weather_label(lv_obj_t *parent) {
    lv_obj_t *label = create_label(parent);
    lv_obj_set_style_transform_scale(label, WEATHER_TEXT_SCALE, LV_PART_MAIN);
    lv_obj_set_style_transform_pivot_x(label, 0, LV_PART_MAIN);
    lv_obj_set_style_transform_pivot_y(label, lv_pct(50), LV_PART_MAIN);
    return label;
}

/* Width a weather label covers once scaled around its left edge. */
static int32_t weather_label_width(lv_obj_t *label) {
    lv_obj_update_layout(label);
    return (lv_obj_get_width(label) * WEATHER_TEXT_SCALE + LV_SCALE_NONE - 1) / LV_SCALE_NONE;
}

void screen_view_create(lv_obj_t *screen) {
    lv_style_init(&screen_style);
    lv_style_set_bg_color(&screen_style, DARK);
    lv_style_set_bg_opa(&screen_style, LV_OPA_COVER);
    lv_style_set_text_color(&screen_style, LIT);
    lv_style_set_text_font(&screen_style, SMALL_FONT);
    lv_obj_add_style(screen, &screen_style, LV_PART_MAIN);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

    lv_style_init(&outline_style);
    lv_style_set_border_color(&outline_style, LIT);
    lv_style_set_border_width(&outline_style, 1);

    lv_style_init(&solid_style);
    lv_style_set_bg_color(&solid_style, LIT);
    lv_style_set_bg_opa(&solid_style, LV_OPA_COVER);

    for (size_t i = 0; i < COUNT_OF(layer_icons); i++) {
        pack_icon(&layer_icons[i].icon);
    }
    for (size_t i = 0; i < COUNT_OF(weather_icons); i++) {
        pack_icon(&weather_icons[i]);
    }

    /* Battery in the bottom right corner, its 1px nub against the screen edge. */
    view.battery_icon = create_box(screen, &outline_style, BATTERY_W, BATTERY_H);
    lv_obj_align(view.battery_icon, LV_ALIGN_BOTTOM_RIGHT, -1, 0);
    view.battery_nub = create_box(screen, &solid_style, 1, 3);
    lv_obj_align(view.battery_nub, LV_ALIGN_BOTTOM_RIGHT, 0, -(BATTERY_H - 3) / 2);
    view.battery_fill = create_box(view.battery_icon, &solid_style, 0, BATTERY_FILL_H);
    lv_obj_set_pos(view.battery_fill, 1, 1);
    /* "!" centered in the outline: a 3px stem, a gap, then the dot. */
    view.battery_alert_stem = create_box(view.battery_icon, &solid_style, 1, 3);
    lv_obj_set_pos(view.battery_alert_stem, BATTERY_INNER_W / 2, 1);
    view.battery_alert_dot = create_box(view.battery_icon, &solid_style, 1, 1);
    lv_obj_set_pos(view.battery_alert_dot, BATTERY_INNER_W / 2, 5);

    view.link = create_label(screen);

    view.clock = create_label(screen);
    lv_obj_set_style_text_font(view.clock, CLOCK_FONT, LV_PART_MAIN);
    view.meridiem = create_label(screen);

    view.weather = create_box(screen, NULL, 0, 0);
    view.weather_icon = lv_image_create(view.weather);
    view.temperature = create_weather_label(view.weather);
    view.degree = create_box(view.weather, &outline_style, DEGREE_SIZE, DEGREE_SIZE);
    view.unit = create_weather_label(view.weather);

    view.layer_icon = lv_image_create(screen);
    view.layer_name = create_label(screen);

    /*
     * FIDO2 prompt, created last so it covers everything. Every pixel is lit, so
     * its text reads dark-on-lit, the inverse of the normal screen.
     */
    view.fido = create_box(screen, &solid_style, lv_pct(100), lv_pct(100));
    lv_obj_set_pos(view.fido, 0, 0);
    lv_obj_set_style_border_width(view.fido, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(view.fido, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(view.fido, 0, LV_PART_MAIN);
    lv_obj_set_style_text_color(view.fido, DARK, LV_PART_MAIN);
    lv_obj_t *fido_title = create_label(view.fido);
    lv_label_set_text_static(fido_title, "FIDO2 APPROVE");
    lv_obj_align(fido_title, LV_ALIGN_TOP_MID, 0, FIDO_TITLE_Y);
    lv_obj_t *fido_gesture = create_label(view.fido);
    lv_label_set_text_static(fido_gesture, "L2 + JOYSTICK");
    lv_obj_align(fido_gesture, LV_ALIGN_TOP_MID, 0, FIDO_GESTURE_Y);
    view.fido_rp = create_label(view.fido);
    lv_obj_align(view.fido_rp, LV_ALIGN_TOP_MID, 0, FIDO_RP_Y);
    set_visible(view.fido, false);

    screen_view_set_battery(-1);
    screen_view_set_link(NULL);
    screen_view_set_clock(-1, 0);
    screen_view_clear_weather();
    screen_view_set_layer("");
}

void screen_view_set_battery(int level) {
    bool visible = level >= 0;
    set_visible(view.battery_icon, visible);
    set_visible(view.battery_nub, visible);
    if (!visible) {
        return;
    }

    bool low = level < BATTERY_LOW_LEVEL;
    set_visible(view.battery_fill, !low);
    set_visible(view.battery_alert_stem, low);
    set_visible(view.battery_alert_dot, low);

    if (level > 100) {
        level = 100;
    }
    lv_obj_set_width(view.battery_fill, (level * BATTERY_FILL_W + 50) / 100);
}

void screen_view_set_link(const char *text) {
    set_visible(view.link, text != NULL);
    if (text != NULL) {
        lv_label_set_text(view.link, text);
    }
}

void screen_view_set_clock(int hour, int minute) {
    if (hour < 0) {
        lv_label_set_text_static(view.clock, "--:--");
        lv_label_set_text_static(view.meridiem, "");
    } else {
        int hour12 = hour % 12 == 0 ? 12 : hour % 12;
        lv_label_set_text_fmt(view.clock, "%d:%02d", hour12, minute);
        lv_label_set_text_static(view.meridiem, hour < 12 ? "AM" : "PM");
    }

    /* Center the clock and its AM/PM suffix as one unit. */
    lv_obj_update_layout(view.clock);
    lv_obj_update_layout(view.meridiem);
    int32_t suffix_w = hour < 0 ? 0 : lv_obj_get_width(view.meridiem) + MERIDIEM_GAP;
    lv_obj_align(view.clock, LV_ALIGN_TOP_MID, -suffix_w / 2, CLOCK_Y);
    lv_obj_align_to(view.meridiem, view.clock, LV_ALIGN_OUT_RIGHT_BOTTOM, MERIDIEM_GAP, -5);
}

static enum weather_icon_id weather_icon_for(uint8_t wmo_code) {
    switch (wmo_code) {
    case 0:
    case 1:
        return WEATHER_CLEAR;
    case 2:
        return WEATHER_PARTLY_CLOUDY;
    case 45:
    case 48:
        return WEATHER_FOG;
    case 51 ... 67:
    case 80 ... 82:
        return WEATHER_RAIN;
    case 71 ... 77:
    case 85:
    case 86:
        return WEATHER_SNOW;
    case 95 ... 99:
        return WEATHER_STORM;
    default:
        return WEATHER_CLOUDY;
    }
}

void screen_view_set_weather(int temperature, char unit, uint8_t wmo_code) {
    const lv_image_dsc_t *icon = &weather_icons[weather_icon_for(wmo_code)].image;
    lv_image_set_src(view.weather_icon, icon);
    lv_label_set_text_fmt(view.temperature, "%d", temperature);
    lv_label_set_text_fmt(view.unit, "%c", unit);

    /* Lay out icon, temperature, ring and unit on one line, then center it. */
    int32_t temperature_w = weather_label_width(view.temperature);
    int32_t unit_w = weather_label_width(view.unit);
    int32_t text_h = lv_obj_get_height(view.temperature);
    int32_t line_h = LV_MAX(text_h, (int32_t)icon->header.h);
    int32_t text_y = (line_h - text_h) / 2;
    int32_t x = icon->header.w + WEATHER_ICON_GAP;

    lv_obj_set_pos(view.weather_icon, 0, (line_h - icon->header.h) / 2);
    lv_obj_set_pos(view.temperature, x, text_y);
    x += temperature_w + 1;
    lv_obj_set_pos(view.degree, x, text_y);
    x += DEGREE_SIZE + 1;
    lv_obj_set_pos(view.unit, x, text_y);
    x += unit_w;

    lv_obj_set_size(view.weather, x, line_h);
    lv_obj_align(view.weather, LV_ALIGN_TOP_MID, 0, WEATHER_Y);
    set_visible(view.weather, true);
}

void screen_view_clear_weather(void) { set_visible(view.weather, false); }

void screen_view_set_layer(const char *name) {
    for (size_t i = 0; i < COUNT_OF(layer_icons); i++) {
        if (strcmp(name, layer_icons[i].name) == 0) {
            lv_image_set_src(view.layer_icon, &layer_icons[i].icon.image);
            lv_obj_align(view.layer_icon, LV_ALIGN_BOTTOM_LEFT, 0, 0);
            set_visible(view.layer_icon, true);
            set_visible(view.layer_name, false);
            return;
        }
    }

    lv_label_set_text(view.layer_name, name);
    lv_obj_align(view.layer_name, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    set_visible(view.layer_name, true);
    set_visible(view.layer_icon, false);
}

void screen_view_set_fido_prompt(bool visible, const char *rp_id) {
    if (rp_id != NULL) {
        lv_label_set_text(view.fido_rp, rp_id);
    }
    set_visible(view.fido_rp, rp_id != NULL);
    set_visible(view.fido, visible);
}
