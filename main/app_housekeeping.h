#pragma once

#include "esp_err.h"

/* Start the unified housekeeping task.
 * Handles LED and KEY tick on one stack.
 * Periodically calls into driver _tick() functions — all state
 * lives in the respective driver modules. */
esp_err_t app_housekeeping_start(void);
