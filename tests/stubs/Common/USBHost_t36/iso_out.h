// SPDX-License-Identifier: MIT
#pragma once

#include "USBHost_t36.h"

typedef void (*iso_out_fill_t)(void *context, uint8_t *packet, uint32_t length);

bool iso_out_start(Device_t *device, uint32_t endpoint, uint32_t length, iso_out_fill_t fill, void *context);
void iso_out_stop(void);
