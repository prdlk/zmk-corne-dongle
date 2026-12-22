/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

/* Approves the request waiting for user presence, if there is one. Any thread. */
void corne_fido_approve(void);

/* Implemented by the display. rp_id is the relying party's domain or NULL. Any thread. */
void corne_fido_ui_show(const char *rp_id);
void corne_fido_ui_hide(void);
