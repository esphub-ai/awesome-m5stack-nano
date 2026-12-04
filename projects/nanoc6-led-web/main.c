#include "eh_agent.h"
#include "esp_err.h"
#include "esp_log.h"
#include "nanoc6_led_app.h"

static const char *TAG = "nanoc6_main";

void app_main(void)
{
    /* Configure NanoC6 Blue LED, WS2812 RGB power/data, and front button early. */
    nanoc6_led_hardware_init();

    ESP_ERROR_CHECK(eh_agent_start());

    /* Expose the LAN Web UI at https://<device-slug>.esphub.sh. NanoC6 has no PSRAM, so the
     * tunnel reserves its small buffers and a private TLS pool in internal SRAM right here
     * at boot (~47 KiB). If that ever fails, the LED app and LAN Web UI keep working. */
    eh_tunnel_config_t tunnel = EH_TUNNEL_CONFIG_NO_PSRAM();
    esp_err_t err = eh_tunnel_enable(&tunnel);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esphub.sh tunnel disabled: %s", esp_err_to_name(err));
    }

    ESP_ERROR_CHECK(nanoc6_led_start());
    ESP_ERROR_CHECK(eh_manage_wifi());
}
