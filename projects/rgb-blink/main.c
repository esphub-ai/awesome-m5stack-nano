// SPDX-License-Identifier: MIT
#include "eh_agent.h"
#include "example_gpio.h"
#include "example_pixel.h"

void app_main(void)
{
    ESP_ERROR_CHECK(eh_agent_start());
    ESP_ERROR_CHECK(eh_manage_wifi());
    example_output(GPIO_NUM_19, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    example_pixel_blink(20, 1);
}
