/* SPDX-License-Identifier: MIT */
/*
 * The FIDO2 thread: every line of canokey code runs here. Only
 * corne_fido_approve() and the USB callbacks run on other threads.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <psa/crypto.h>

#include "fido_internal.h"
#include <canokey_compat.h>

LOG_MODULE_REGISTER(corne_fido, CONFIG_ZMK_LOG_LEVEL);

static void fido_thread(void *p1, void *p2, void *p3) {
    if (psa_crypto_init() != PSA_SUCCESS || fido_storage_init() != 0) {
        LOG_ERR("FIDO2 disabled: storage or crypto init failed");
        return;
    }

    CTAPHID_Init(fido_usb_send_report);
    for (;;) {
        uint8_t frame[FIDO_HID_REPORT_SIZE];

        if (fido_usb_receive(frame, K_MSEC(100))) {
            CTAPHID_OutEvent(frame);
        }
        CTAPHID_Loop(0);
        fido_up_tick();
    }
}

K_THREAD_DEFINE(corne_fido, 16384, fido_thread, NULL, NULL, NULL, K_LOWEST_APPLICATION_THREAD_PRIO,
                0, 0);
