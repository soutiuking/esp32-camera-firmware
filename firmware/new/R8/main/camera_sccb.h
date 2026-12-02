#pragma once
#include "esp_err.h"

// Application-owned SCCB bus, shared across camera probe/mode retries.
esp_err_t camera_sccb_prepare(void);
int camera_sccb_port(void);
