/* SPDX-License-Identifier: MIT */
/* Shadows canokey's usbd_ctaphid.h (which needs its STM32-style USB stack): ctaphid.c
 * only needs the channel states. */
#pragma once

typedef enum { CTAPHID_IDLE = 0, CTAPHID_BUSY } CTAPHID_StateTypeDef;
