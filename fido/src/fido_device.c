/* SPDX-License-Identifier: MIT */
/*
 * canokey's device.h port: ticks, user presence and the relying party shown on
 * the OLED. Everything except corne_fido_approve() runs on the FIDO thread.
 *
 * User presence is the &fido_approve key. CTAP2 waits for it in
 * wait_for_user_presence(); U2F has no blocking wait, so the host re-sends its
 * request until get_touch_result() reports a touch.
 */

#include <zephyr/kernel.h>
#include <zephyr/spinlock.h>

#include <cbor.h>

#include <corne_fido/fido.h>

#include "fido_internal.h"
#include <canokey_compat.h>

#define UP_TIMEOUT_MS 30000
/* An armed U2F prompt is dropped once the host has not polled for this long. */
#define U2F_POLL_GAP_MS 2000
#define KEEPALIVE_INTERVAL_MS 100

#define CTAP_CMD_MAKE_CREDENTIAL 0x01
#define CTAP_CMD_GET_ASSERTION 0x02
#define MAKE_CREDENTIAL_RP 2
#define GET_ASSERTION_RP_ID 1

static struct k_spinlock up_lock;
static enum { UP_IDLE, UP_CTAP2_WAITING, UP_U2F_ARMED } up_mode;
static bool u2f_approved;
static bool u2f_prompting;
static uint32_t u2f_first_poll;
static uint32_t u2f_last_poll;
static K_SEM_DEFINE(up_sem, 0, 1);

/* Relying party of the CTAP2 request in progress, or empty. FIDO thread only. */
static char rp_id[255];

uint32_t device_get_tick(void) { return k_uptime_get_32(); }

uint8_t is_nfc(void) { return 0; }

void start_blinking_interval(uint8_t sec, uint32_t interval) {}

void stop_blinking(void) {}

int send_keepalive_during_processing(uint8_t entry) {
    if (entry == WAIT_ENTRY_CTAPHID) {
        CTAPHID_SendKeepAlive(KEEPALIVE_STATUS_PROCESSING);
    }
    return 0;
}

void corne_fido_approve(void) {
    k_spinlock_key_t key = k_spin_lock(&up_lock);
    if (up_mode == UP_CTAP2_WAITING) {
        k_sem_give(&up_sem);
    } else if (up_mode == UP_U2F_ARMED && u2f_prompting) {
        u2f_approved = true;
    }
    k_spin_unlock(&up_lock, key);
}

static void set_mode(int mode) {
    k_spinlock_key_t key = k_spin_lock(&up_lock);
    up_mode = mode;
    u2f_approved = false;
    u2f_prompting = false;
    k_spin_unlock(&up_lock, key);
}

static uint8_t wait_for_approval(void) {
    uint32_t start = device_get_tick();
    uint32_t last_keepalive = start;
    uint8_t frame[FIDO_HID_REPORT_SIZE];

    for (;;) {
        if (k_sem_take(&up_sem, K_MSEC(10)) == 0) {
            return USER_PRESENCE_OK;
        }
        /* Serve the host meanwhile: CANCEL ends the wait, anything else is BUSY. */
        while (fido_usb_receive(frame, K_NO_WAIT)) {
            CTAPHID_OutEvent(frame);
            if (CTAPHID_Loop(1) == LOOP_CANCEL) {
                return USER_PRESENCE_CANCEL;
            }
        }
        uint32_t now = device_get_tick();
        if (now - start >= UP_TIMEOUT_MS) {
            return USER_PRESENCE_TIMEOUT;
        }
        if (now - last_keepalive >= KEEPALIVE_INTERVAL_MS) {
            last_keepalive = now;
            CTAPHID_SendKeepAlive(KEEPALIVE_STATUS_UPNEEDED);
        }
    }
}

uint8_t wait_for_user_presence(uint8_t entry) {
    ARG_UNUSED(entry);

    set_mode(UP_CTAP2_WAITING);
    /* A press made before this request cannot approve it. */
    k_sem_reset(&up_sem);
    corne_fido_ui_show(rp_id[0] ? rp_id : NULL);

    uint8_t result = wait_for_approval();

    set_mode(UP_IDLE);
    corne_fido_ui_hide();
    return result;
}

uint8_t get_touch_result(void) {
    uint32_t now = device_get_tick();
    bool show = false;
    bool hide = false;

    k_spinlock_key_t key = k_spin_lock(&up_lock);
    if (up_mode != UP_U2F_ARMED) {
        up_mode = UP_U2F_ARMED;
        u2f_first_poll = now;
        u2f_approved = false;
        u2f_prompting = true;
        show = true;
    }
    u2f_last_poll = now;
    if (u2f_prompting && now - u2f_first_poll >= UP_TIMEOUT_MS) {
        u2f_prompting = false;
        u2f_approved = false;
        hide = true;
    }
    uint8_t result = u2f_approved ? TOUCH_SHORT : TOUCH_NO;
    k_spin_unlock(&up_lock, key);

    if (show) {
        corne_fido_ui_show(NULL);
    }
    if (hide) {
        corne_fido_ui_hide();
    }
    return result;
}

void set_touch_result(uint8_t result) {
    ARG_UNUSED(result);

    /* The approval is consumed. */
    set_mode(UP_IDLE);
    corne_fido_ui_hide();
}

void fido_up_tick(void) {
    bool expired = false;

    k_spinlock_key_t key = k_spin_lock(&up_lock);
    if (up_mode == UP_U2F_ARMED && device_get_tick() - u2f_last_poll >= U2F_POLL_GAP_MS) {
        expired = true;
    }
    k_spin_unlock(&up_lock, key);

    if (expired) {
        set_mode(UP_IDLE);
        corne_fido_ui_hide();
    }
}

/* ---- Relying party of MakeCredential / GetAssertion, for the prompt ---- */

static void copy_rp_id(CborValue *text) {
    size_t len = sizeof(rp_id);

    if (!cbor_value_is_text_string(text) ||
        cbor_value_copy_text_string(text, rp_id, &len, NULL) != CborNoError) {
        rp_id[0] = '\0';
    }
}

static void capture_rp_id(const uint8_t *req, size_t req_len) {
    CborParser parser;
    CborValue it, map, value;
    int want;

    rp_id[0] = '\0';
    if (req_len < 2) {
        return;
    }
    switch (req[0]) {
    case CTAP_CMD_MAKE_CREDENTIAL:
        want = MAKE_CREDENTIAL_RP;
        break;
    case CTAP_CMD_GET_ASSERTION:
        want = GET_ASSERTION_RP_ID;
        break;
    default:
        return;
    }

    if (cbor_parser_init(req + 1, req_len - 1, 0, &parser, &it) != CborNoError ||
        !cbor_value_is_map(&it) || cbor_value_enter_container(&it, &map) != CborNoError) {
        return;
    }
    while (!cbor_value_at_end(&map)) {
        int key;
        if (!cbor_value_is_integer(&map) || cbor_value_get_int(&map, &key) != CborNoError ||
            cbor_value_advance(&map) != CborNoError) {
            return;
        }
        if (key == want) {
            if (want == GET_ASSERTION_RP_ID) {
                copy_rp_id(&map);
            } else if (cbor_value_is_map(&map) &&
                       cbor_value_map_find_value(&map, "id", &value) == CborNoError) {
                copy_rp_id(&value);
            }
            return;
        }
        if (cbor_value_advance(&map) != CborNoError) {
            return;
        }
    }
}

int __real_ctap_process_cbor_with_src(uint8_t *req, size_t req_len, uint8_t *resp,
                                      size_t *resp_len, ctap_src_t src);
int __wrap_ctap_process_cbor_with_src(uint8_t *req, size_t req_len, uint8_t *resp,
                                      size_t *resp_len, ctap_src_t src);

/* Linked in place of canokey's entry point (-Wl,--wrap): notes the relying party first. */
int __wrap_ctap_process_cbor_with_src(uint8_t *req, size_t req_len, uint8_t *resp,
                                      size_t *resp_len, ctap_src_t src) {
    capture_rp_id(req, req_len);
    int ret = __real_ctap_process_cbor_with_src(req, req_len, resp, resp_len, src);
    rp_id[0] = '\0';
    return ret;
}
