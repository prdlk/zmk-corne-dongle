/* SPDX-License-Identifier: MIT */
/*
 * canokey-core's headers for the port files. Include after every Zephyr header:
 * canokey's common.h redefines __packed, __weak, MIN and MAX (same meanings),
 * which would otherwise be macro-redefinition warnings. Its device.h also declares
 * a device_init() that clashes with Zephyr's; canokey's is not used here.
 */
#pragma once

#undef __packed
#undef __weak
#undef MIN
#undef MAX

#pragma GCC diagnostic push
/* ctap.h defines an unused static ctap_process_apdu(). */
#pragma GCC diagnostic ignored "-Wunused-function"
#include <ctap.h>
#include <ctaphid.h>
#define device_init canokey_device_init
#include <device.h>
#undef device_init
#include <fs.h>
#include <memzero.h>
#include <ctap-internal.h>
#include <secret.h>
#pragma GCC diagnostic pop
