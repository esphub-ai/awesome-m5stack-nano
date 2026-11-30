// SPDX-License-Identifier: MIT
#pragma once

#include <inttypes.h>
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static inline const char *example_chip_model_name(esp_chip_model_t model)
{
    switch (model) {
    case CHIP_ESP32: return "ESP32";
    case CHIP_ESP32S2: return "ESP32-S2";
    case CHIP_ESP32S3: return "ESP32-S3";
    case CHIP_ESP32C3: return "ESP32-C3";
    case CHIP_ESP32C2: return "ESP32-C2";
    case CHIP_ESP32C6: return "ESP32-C6";
    case CHIP_ESP32H2: return "ESP32-H2";
    case CHIP_ESP32P4: return "ESP32-P4";
    case CHIP_ESP32C5: return "ESP32-C5";
    case CHIP_ESP32C61: return "ESP32-C61";
    default: return "ESP32";
    }
}

static inline void example_chip_info(const char *board)
{
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    uint32_t flash_bytes = 0;
    ESP_ERROR_CHECK(esp_flash_get_physical_size(NULL, &flash_bytes));
    for (;;) {
        ESP_LOGI("board", "%s | %s rev %u.%u | %" PRIu32 " MiB flash | Wi-Fi %s | BLE %s",
                 board, example_chip_model_name(chip.model),
                 chip.revision / 100, chip.revision % 100,
                 flash_bytes / (1024u * 1024u),
                 (chip.features & CHIP_FEATURE_WIFI_BGN) ? "yes" : "no",
                 (chip.features & CHIP_FEATURE_BLE) ? "yes" : "no");
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}
