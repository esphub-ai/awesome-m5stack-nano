#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Configure NanoC6 Blue LED (GPIO7), WS2812 RGB LED (GPIO19 power, GPIO20 data), and front button (GPIO9). */
void nanoc6_led_hardware_init(void);

/** Start the LED/button/message task, EspHub commands, and LAN HTTP Web UI on port 80. */
esp_err_t nanoc6_led_start(void);

#ifdef __cplusplus
}
#endif
