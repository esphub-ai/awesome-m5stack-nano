idf_component_register(
    SRCS "nanoc6_led_app.c"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "web_ui.html"
    REQUIRES eh_agent driver esp_http_server esp_netif esp_timer esp_event esp_wifi esp_hw_support json
)
