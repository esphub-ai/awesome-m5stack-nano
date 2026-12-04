#include "eh_agent.h"
#include "esp_err.h"
#include "nanoc6_led_app.h"

void app_main(void)
{
    /* Configure NanoC6 Blue LED, WS2812 RGB power/data, and front button early. */
    nanoc6_led_hardware_init();

    ESP_ERROR_CHECK(eh_agent_start());
    ESP_ERROR_CHECK(nanoc6_led_start());
    ESP_ERROR_CHECK(eh_manage_wifi());
}
