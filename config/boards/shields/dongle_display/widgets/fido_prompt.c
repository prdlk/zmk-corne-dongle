/*
 * SPDX-License-Identifier: MIT
 */

/*
 * The OLED side of the FIDO2 approval prompt: corne_fido_ui_show/hide are called
 * from the FIDO thread and applied on the display thread.
 */

#include <string.h>

#include <zephyr/input/input.h>
#include <zephyr/kernel.h>

#include <corne_fido/fido.h>
#include <zmk/display.h>

#include "screen_view.h"

/* Characters of the relying party that fit on one line of the small font. */
#define RP_MAX_LEN 16
/* A longer domain keeps its end, where the registrable domain is, after "..". */
#define RP_TAIL_LEN (RP_MAX_LEN - 2)

static struct k_spinlock lock;
static bool visible;
static char rp[RP_MAX_LEN + 1];

static void apply_work_cb(struct k_work *work) {
    char shown_rp[RP_MAX_LEN + 1];

    k_spinlock_key_t key = k_spin_lock(&lock);
    bool shown = visible;
    memcpy(shown_rp, rp, sizeof(shown_rp));
    k_spin_unlock(&lock, key);

    screen_view_set_fido_prompt(shown, shown_rp[0] ? shown_rp : NULL);
}

static K_WORK_DEFINE(apply_work, apply_work_cb);

static void submit(void) {
    if (zmk_display_is_initialized()) {
        k_work_submit_to_queue(zmk_display_work_q(), &apply_work);
    }
}

void corne_fido_ui_show(const char *rp_id) {
    size_t len = rp_id == NULL ? 0 : strlen(rp_id);

    k_spinlock_key_t key = k_spin_lock(&lock);
    visible = true;
    if (len <= RP_MAX_LEN) {
        memcpy(rp, rp_id == NULL ? "" : rp_id, len);
        rp[len] = '\0';
    } else {
        rp[0] = '.';
        rp[1] = '.';
        memcpy(&rp[2], rp_id + len - RP_TAIL_LEN, RP_TAIL_LEN);
        rp[RP_MAX_LEN] = '\0';
    }
    for (char *c = rp; *c != '\0'; c++) {
        if (*c < 0x20 || *c > 0x7e) {
            *c = '?';
        }
    }
    k_spin_unlock(&lock, key);

    /* Counts as activity, so a blanked OLED lights up for the prompt. */
    input_report(NULL, INPUT_EV_VENDOR_START, 0, 0, true, K_NO_WAIT);
    submit();
}

void corne_fido_ui_hide(void) {
    k_spinlock_key_t key = k_spin_lock(&lock);
    visible = false;
    k_spin_unlock(&lock, key);

    submit();
}
