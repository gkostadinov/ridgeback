// SPDX-License-Identifier: Apache-2.0
// The board's Wi-Fi: joins Vibe Mode's network (its shared settings) and keeps
// rejoining it. ESP-Iris's TCP transport starts once the station has an
// address, so the Mac can install and inspect over the network. See README.md.
#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Starts the station in the background; ESP_ERR_NOT_FOUND when Vibe Mode has no
// network set (ESP-Iris then answers over USB only). Call once.
esp_err_t rb_net_start(void);
bool rb_net_up(void);

#ifdef __cplusplus
}
#endif
