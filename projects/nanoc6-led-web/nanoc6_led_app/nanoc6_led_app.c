#include "nanoc6_led_app.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "driver/gpio.h"
#include "eh_agent.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "led_strip.h"
#include "sdkconfig.h"

static const char *TAG = "nanoc6_led";

#define NANOC6_BLUE_LED_GPIO    GPIO_NUM_7
#define NANOC6_BUTTON_GPIO      GPIO_NUM_9
#define NANOC6_RGB_PWR_GPIO     GPIO_NUM_19
#define NANOC6_RGB_DATA_GPIO    GPIO_NUM_20
#define NANOC6_BOARD_LABEL      "M5Stack NanoC6"
#define NANOC6_SOC_NAME         "esp32c6"

#define NANOC6_DEFAULT_PERIOD_MS  500
#define NANOC6_MIN_PERIOD_MS      100
#define NANOC6_MAX_PERIOD_MS      2000
#define NANOC6_DEFAULT_BRIGHTNESS 35
#define NANOC6_TICK_MS            20
#define NANOC6_DEBOUNCE_MS        30

extern const char web_ui_html_start[] asm("_binary_web_ui_html_start");

typedef enum {
    BLUE_MODE_BLINK = 0,
    BLUE_MODE_SOLID = 1,
    BLUE_MODE_OFF = 2,
} blue_mode_t;

typedef enum {
    RGB_MODE_RAINBOW = 0,
    RGB_MODE_SOLID = 1,
    RGB_MODE_BREATHE = 2,
    RGB_MODE_OFF = 3,
} rgb_mode_t;

typedef struct {
    blue_mode_t blue_mode;
    bool blue_on;
    uint32_t period_ms;
    rgb_mode_t rgb_mode;
    uint8_t rgb_r;
    uint8_t rgb_g;
    uint8_t rgb_b;
    uint8_t brightness;
    uint32_t press_count;
    uint8_t preset_idx;
    int64_t last_blue_toggle_ms;
} app_state_t;

static SemaphoreHandle_t s_lock = NULL;
static led_strip_handle_t s_strip = NULL;
static httpd_handle_t s_httpd = NULL;
static bool s_rebooting = false;
static uint8_t s_last_out_r = 255;
static uint8_t s_last_out_g = 255;
static uint8_t s_last_out_b = 255;
static bool s_rgb_synced = false;

static app_state_t s_state = {
    .blue_mode = BLUE_MODE_BLINK,
    .blue_on = true,
    .period_ms = NANOC6_DEFAULT_PERIOD_MS,
    .rgb_mode = RGB_MODE_RAINBOW,
    .rgb_r = 0x00,
    .rgb_g = 0xD1,
    .rgb_b = 0xFF,
    .brightness = NANOC6_DEFAULT_BRIGHTNESS,
    .press_count = 0,
    .preset_idx = 0,
    .last_blue_toggle_ms = 0,
};

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static const char *blue_mode_str(blue_mode_t mode)
{
    switch (mode) {
    case BLUE_MODE_BLINK:
        return "blink";
    case BLUE_MODE_SOLID:
        return "solid";
    case BLUE_MODE_OFF:
        return "off";
    default:
        return "blink";
    }
}

static const char *rgb_mode_str(rgb_mode_t mode)
{
    switch (mode) {
    case RGB_MODE_RAINBOW:
        return "rainbow";
    case RGB_MODE_SOLID:
        return "solid";
    case RGB_MODE_BREATHE:
        return "breathe";
    case RGB_MODE_OFF:
        return "off";
    default:
        return "rainbow";
    }
}

static bool parse_blue_mode(const char *str, blue_mode_t *out)
{
    if (!str || !out) return false;
    if (strcmp(str, "blink") == 0) {
        *out = BLUE_MODE_BLINK;
        return true;
    }
    if (strcmp(str, "solid") == 0 || strcmp(str, "on") == 0) {
        *out = BLUE_MODE_SOLID;
        return true;
    }
    if (strcmp(str, "off") == 0) {
        *out = BLUE_MODE_OFF;
        return true;
    }
    return false;
}

static bool parse_rgb_mode(const char *str, rgb_mode_t *out)
{
    if (!str || !out) return false;
    if (strcmp(str, "rainbow") == 0) {
        *out = RGB_MODE_RAINBOW;
        return true;
    }
    if (strcmp(str, "solid") == 0 || strcmp(str, "on") == 0) {
        *out = RGB_MODE_SOLID;
        return true;
    }
    if (strcmp(str, "breathe") == 0) {
        *out = RGB_MODE_BREATHE;
        return true;
    }
    if (strcmp(str, "off") == 0) {
        *out = RGB_MODE_OFF;
        return true;
    }
    return false;
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static bool parse_hex_color(const char *str, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (!str || !r || !g || !b) return false;
    if (str[0] == '#') str++;
    if (strlen(str) != 6) return false;
    int d[6];
    for (int i = 0; i < 6; ++i) {
        d[i] = hex_nibble(str[i]);
        if (d[i] < 0) return false;
    }
    *r = (uint8_t)((d[0] << 4) | d[1]);
    *g = (uint8_t)((d[2] << 4) | d[3]);
    *b = (uint8_t)((d[4] << 4) | d[5]);
    return true;
}

static void hsv_to_rgb(uint16_t hue_deg, uint8_t *r, uint8_t *g, uint8_t *b)
{
    uint16_t h = hue_deg % 360;
    uint8_t region = (uint8_t)(h / 60);
    uint8_t rem = (uint8_t)(((h % 60) * 255) / 60);
    switch (region) {
    case 0:
        *r = 255; *g = rem; *b = 0;
        break;
    case 1:
        *r = (uint8_t)(255 - rem); *g = 255; *b = 0;
        break;
    case 2:
        *r = 0; *g = 255; *b = rem;
        break;
    case 3:
        *r = 0; *g = (uint8_t)(255 - rem); *b = 255;
        break;
    case 4:
        *r = rem; *g = 0; *b = 255;
        break;
    default:
        *r = 255; *g = 0; *b = (uint8_t)(255 - rem);
        break;
    }
}

static void blue_hw_write(bool on)
{
    gpio_set_level(NANOC6_BLUE_LED_GPIO, on ? 1 : 0);
}

static void rgb_hw_write(uint8_t r, uint8_t g, uint8_t b)
{
    if (!s_strip) return;
    if (s_rgb_synced && r == s_last_out_r && g == s_last_out_g && b == s_last_out_b) {
        return;
    }
    s_last_out_r = r;
    s_last_out_g = g;
    s_last_out_b = b;
    s_rgb_synced = true;
    if (r == 0 && g == 0 && b == 0) {
        led_strip_clear(s_strip);
    } else {
        led_strip_set_pixel(s_strip, 0, r, g, b);
        led_strip_refresh(s_strip);
    }
}

static void compute_rgb_output(const app_state_t *snap, int64_t t_ms,
                               uint8_t *out_r, uint8_t *out_g, uint8_t *out_b)
{
    uint8_t base_r = 0, base_g = 0, base_b = 0;
    uint32_t scale = snap->brightness;

    switch (snap->rgb_mode) {
    case RGB_MODE_OFF:
        *out_r = 0;
        *out_g = 0;
        *out_b = 0;
        return;
    case RGB_MODE_SOLID:
        base_r = snap->rgb_r;
        base_g = snap->rgb_g;
        base_b = snap->rgb_b;
        break;
    case RGB_MODE_RAINBOW: {
        uint16_t hue = (uint16_t)((t_ms / 10) % 360);
        hsv_to_rgb(hue, &base_r, &base_g, &base_b);
        break;
    }
    case RGB_MODE_BREATHE: {
        /* 2400 ms smooth breathe cycle with quadratic curve (10%..100% floor) */
        uint32_t phase = (uint32_t)(t_ms % 2400);
        uint32_t tri = (phase < 1200) ? phase : (2400 - phase);
        uint32_t norm = (tri * 255) / 1200;
        uint32_t curve = (norm * norm) / 255;
        uint32_t wave = 20 + ((curve * 235) / 255);
        scale = (scale * wave) / 255;
        base_r = snap->rgb_r;
        base_g = snap->rgb_g;
        base_b = snap->rgb_b;
        break;
    }
    }

    *out_r = (uint8_t)(((uint32_t)base_r * scale) / 100U);
    *out_g = (uint8_t)(((uint32_t)base_g * scale) / 100U);
    *out_b = (uint8_t)(((uint32_t)base_b * scale) / 100U);
}

static void get_sta_ip(char *buf, size_t len)
{
    snprintf(buf, len, "0.0.0.0");
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (!sta) return;
    esp_netif_ip_info_t info;
    if (esp_netif_get_ip_info(sta, &info) == ESP_OK && info.ip.addr != 0) {
        snprintf(buf, len, IPSTR, IP2STR(&info.ip));
    }
}

static void state_snapshot(app_state_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_state;
    xSemaphoreGive(s_lock);
}

static int format_status_json(char *buf, size_t len)
{
    app_state_t snap;
    state_snapshot(&snap);

    char ip[20];
    get_sta_ip(ip, sizeof(ip));
    int64_t uptime_s = now_ms() / 1000;

    return snprintf(
        buf, len,
        "{\"blue_mode\":\"%s\",\"blue_on\":%s,\"period_ms\":%" PRIu32
        ",\"rgb_mode\":\"%s\",\"color\":\"#%02x%02x%02x\",\"brightness\":%u"
        ",\"press_count\":%" PRIu32 ",\"preset\":%u"
        ",\"board\":\"%s\",\"soc\":\"%s\""
        ",\"blue_gpio\":%d,\"rgb_gpio\":%d,\"rgb_pwr_gpio\":%d,\"button_gpio\":%d"
        ",\"hub_connected\":%s,\"ip\":\"%s\",\"uptime_s\":%" PRId64 "}",
        blue_mode_str(snap.blue_mode),
        snap.blue_on ? "true" : "false",
        snap.period_ms,
        rgb_mode_str(snap.rgb_mode),
        (unsigned)snap.rgb_r, (unsigned)snap.rgb_g, (unsigned)snap.rgb_b,
        (unsigned)snap.brightness,
        snap.press_count,
        (unsigned)snap.preset_idx,
        NANOC6_BOARD_LABEL,
        NANOC6_SOC_NAME,
        (int)NANOC6_BLUE_LED_GPIO,
        (int)NANOC6_RGB_DATA_GPIO,
        (int)NANOC6_RGB_PWR_GPIO,
        (int)NANOC6_BUTTON_GPIO,
        eh_connected() ? "true" : "false",
        ip,
        uptime_s);
}

static void emit_state_event(const app_state_t *snap, const char *source)
{
    char payload[256];
    snprintf(payload, sizeof(payload),
             "{\"blue_mode\":\"%s\",\"blue_on\":%s,\"period_ms\":%" PRIu32
             ",\"rgb_mode\":\"%s\",\"color\":\"#%02x%02x%02x\",\"brightness\":%u"
             ",\"press_count\":%" PRIu32 ",\"source\":\"%s\"}",
             blue_mode_str(snap->blue_mode),
             snap->blue_on ? "true" : "false",
             snap->period_ms,
             rgb_mode_str(snap->rgb_mode),
             (unsigned)snap->rgb_r, (unsigned)snap->rgb_g, (unsigned)snap->rgb_b,
             (unsigned)snap->brightness,
             snap->press_count,
             source ? source : "unknown");
    eh_event("led_state", payload);
}

static void apply_blue_locked(void)
{
    if (s_state.blue_mode == BLUE_MODE_SOLID) {
        s_state.blue_on = true;
    } else if (s_state.blue_mode == BLUE_MODE_OFF) {
        s_state.blue_on = false;
    } else {
        s_state.blue_on = true;
        s_state.last_blue_toggle_ms = now_ms();
    }
    blue_hw_write(s_state.blue_on);
}

static void cycle_preset(bool from_button, const char *source)
{
    app_state_t snap;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (from_button) {
        s_state.press_count++;
    }
    s_state.preset_idx = (uint8_t)((s_state.preset_idx + 1) % 4);
    switch (s_state.preset_idx) {
    case 0:
        s_state.blue_mode = BLUE_MODE_BLINK;
        s_state.period_ms = 500;
        s_state.rgb_mode = RGB_MODE_RAINBOW;
        break;
    case 1:
        s_state.blue_mode = BLUE_MODE_SOLID;
        s_state.rgb_mode = RGB_MODE_SOLID;
        s_state.rgb_r = 0x00;
        s_state.rgb_g = 0xD1;
        s_state.rgb_b = 0xFF;
        break;
    case 2:
        s_state.blue_mode = BLUE_MODE_BLINK;
        s_state.period_ms = 250;
        s_state.rgb_mode = RGB_MODE_BREATHE;
        s_state.rgb_r = 0xFF;
        s_state.rgb_g = 0x5A;
        s_state.rgb_b = 0x5F;
        break;
    default:
        s_state.blue_mode = BLUE_MODE_OFF;
        s_state.rgb_mode = RGB_MODE_OFF;
        break;
    }
    apply_blue_locked();
    snap = s_state;
    xSemaphoreGive(s_lock);

    uint8_t r, g, b;
    compute_rgb_output(&snap, now_ms(), &r, &g, &b);
    rgb_hw_write(r, g, b);

    ESP_LOGI(TAG, "Preset #%u -> blue=%s (%" PRIu32 "ms) rgb=%s #%02x%02x%02x (presses=%" PRIu32 ", src=%s)",
             (unsigned)snap.preset_idx, blue_mode_str(snap.blue_mode), snap.period_ms,
             rgb_mode_str(snap.rgb_mode), (unsigned)snap.rgb_r, (unsigned)snap.rgb_g, (unsigned)snap.rgb_b,
             snap.press_count, source ? source : "unknown");
    emit_state_event(&snap, source);
}

static bool apply_json_update(const cJSON *obj, const char *source, char *err_buf, size_t err_len)
{
    bool has_blue = false;
    blue_mode_t next_blue = BLUE_MODE_BLINK;
    bool has_period = false;
    uint32_t next_period = NANOC6_DEFAULT_PERIOD_MS;
    bool has_rgb = false;
    rgb_mode_t next_rgb = RGB_MODE_RAINBOW;
    bool has_color = false;
    uint8_t next_r = 0, next_g = 0, next_b = 0;
    bool has_brightness = false;
    uint8_t next_brightness = NANOC6_DEFAULT_BRIGHTNESS;

    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, "blue_mode");
    if (item != NULL) {
        if (!cJSON_IsString(item) || !parse_blue_mode(item->valuestring, &next_blue)) {
            snprintf(err_buf, err_len, "blue_mode must be blink, solid, or off");
            return false;
        }
        has_blue = true;
    }

    item = cJSON_GetObjectItemCaseSensitive(obj, "period_ms");
    if (item != NULL) {
        if (!cJSON_IsNumber(item) ||
            item->valueint < NANOC6_MIN_PERIOD_MS ||
            item->valueint > NANOC6_MAX_PERIOD_MS) {
            snprintf(err_buf, err_len, "period_ms must be between %d and %d",
                     NANOC6_MIN_PERIOD_MS, NANOC6_MAX_PERIOD_MS);
            return false;
        }
        next_period = (uint32_t)item->valueint;
        has_period = true;
    }

    item = cJSON_GetObjectItemCaseSensitive(obj, "rgb_mode");
    if (item != NULL) {
        if (!cJSON_IsString(item) || !parse_rgb_mode(item->valuestring, &next_rgb)) {
            snprintf(err_buf, err_len, "rgb_mode must be rainbow, solid, breathe, or off");
            return false;
        }
        has_rgb = true;
    }

    item = cJSON_GetObjectItemCaseSensitive(obj, "color");
    if (item != NULL) {
        if (!cJSON_IsString(item) || !parse_hex_color(item->valuestring, &next_r, &next_g, &next_b)) {
            snprintf(err_buf, err_len, "color must be #RRGGBB hex");
            return false;
        }
        has_color = true;
    }

    item = cJSON_GetObjectItemCaseSensitive(obj, "brightness");
    if (item != NULL) {
        if (!cJSON_IsNumber(item) || item->valueint < 0 || item->valueint > 100) {
            snprintf(err_buf, err_len, "brightness must be between 0 and 100");
            return false;
        }
        next_brightness = (uint8_t)item->valueint;
        has_brightness = true;
    }

    if (!has_blue && !has_period && !has_rgb && !has_color && !has_brightness) {
        snprintf(err_buf, err_len, "no valid fields provided");
        return false;
    }

    app_state_t snap;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (has_period) s_state.period_ms = next_period;
    if (has_blue) {
        s_state.blue_mode = next_blue;
        apply_blue_locked();
    } else if (has_period && s_state.blue_mode == BLUE_MODE_BLINK) {
        s_state.last_blue_toggle_ms = now_ms();
    }
    if (has_color) {
        s_state.rgb_r = next_r;
        s_state.rgb_g = next_g;
        s_state.rgb_b = next_b;
        if (!has_rgb && (s_state.rgb_mode == RGB_MODE_OFF || s_state.rgb_mode == RGB_MODE_RAINBOW)) {
            s_state.rgb_mode = RGB_MODE_SOLID;
        }
    }
    if (has_rgb) s_state.rgb_mode = next_rgb;
    if (has_brightness) s_state.brightness = next_brightness;
    snap = s_state;
    xSemaphoreGive(s_lock);

    uint8_t r, g, b;
    compute_rgb_output(&snap, now_ms(), &r, &g, &b);
    rgb_hw_write(r, g, b);

    ESP_LOGI(TAG, "LED state updated -> blue=%s (%" PRIu32 "ms) rgb=%s #%02x%02x%02x %u%% (src=%s)",
             blue_mode_str(snap.blue_mode), snap.period_ms, rgb_mode_str(snap.rgb_mode),
             (unsigned)snap.rgb_r, (unsigned)snap.rgb_g, (unsigned)snap.rgb_b,
             (unsigned)snap.brightness, source ? source : "unknown");
    emit_state_event(&snap, source);
    return true;
}

static void reboot_to_bootloader_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(150));
    esp_err_t err = eh_enter_bootloader();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "eh_enter_bootloader failed: %s", esp_err_to_name(err));
        s_rebooting = false;
    }
    vTaskDelete(NULL);
}

static void schedule_bootloader_reboot(void)
{
    if (s_rebooting) return;
    s_rebooting = true;
    xTaskCreate(reboot_to_bootloader_task, "eh_bl_reboot", 3072, NULL, 5, NULL);
}

/* ---- EspHub Remote Messages (devices_send) ------------------------------------------- */

static void handle_hub_messages(void)
{
    char *raw = NULL;
    while ((raw = eh_message_receive()) != NULL) {
        cJSON *env = cJSON_Parse(raw);
        free(raw);
        if (!env) continue;

        const char *msg_id = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(env, "id"));
        const cJSON *payload = cJSON_GetObjectItemCaseSensitive(env, "payload");
        char reply[512];

        if (cJSON_IsString(payload)) {
            const char *s = payload->valuestring;
            if (strcmp(s, "toggle") == 0) {
                cycle_preset(false, "hub_msg");
                format_status_json(reply, sizeof(reply));
            } else if (strcmp(s, "bootloader") == 0) {
                snprintf(reply, sizeof(reply), "{\"ok\":true,\"rebooting\":\"bootloader\"}");
                schedule_bootloader_reboot();
            } else {
                format_status_json(reply, sizeof(reply));
            }
        } else if (cJSON_IsObject(payload)) {
            const char *cmd = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(payload, "cmd"));
            if (cmd && strcmp(cmd, "status") == 0) {
                format_status_json(reply, sizeof(reply));
            } else if (cmd && strcmp(cmd, "toggle") == 0) {
                cycle_preset(false, "hub_msg");
                format_status_json(reply, sizeof(reply));
            } else if (cmd && strcmp(cmd, "bootloader") == 0) {
                snprintf(reply, sizeof(reply), "{\"ok\":true,\"rebooting\":\"bootloader\"}");
                schedule_bootloader_reboot();
            } else {
                char err_msg[96];
                if (apply_json_update(payload, "hub_msg", err_msg, sizeof(err_msg))) {
                    format_status_json(reply, sizeof(reply));
                } else {
                    snprintf(reply, sizeof(reply), "{\"ok\":false,\"error\":\"%s\"}", err_msg);
                }
            }
        } else {
            format_status_json(reply, sizeof(reply));
        }

        if (msg_id && strlen(msg_id) == 36) {
            eh_message_send(reply, msg_id);
        }
        cJSON_Delete(env);
    }
}

/* ---- IO / Animation Task ------------------------------------------------------------- */

static void nanoc6_io_task(void *arg)
{
    (void)arg;
    bool raw_prev = (gpio_get_level(NANOC6_BUTTON_GPIO) == 0);
    bool stable_pressed = raw_prev;
    bool wait_release = raw_prev;
    int64_t changed_ms = now_ms();

    for (;;) {
        int64_t t = now_ms();

        /* Process any incoming EspHub remote JSON messages. */
        handle_hub_messages();

        /* Debounced front button (GPIO9, active-low). Short press cycles presets. */
        bool raw_pressed = (gpio_get_level(NANOC6_BUTTON_GPIO) == 0);
        if (raw_pressed != raw_prev) {
            raw_prev = raw_pressed;
            changed_ms = t;
        } else if ((t - changed_ms) >= NANOC6_DEBOUNCE_MS && raw_pressed != stable_pressed) {
            stable_pressed = raw_pressed;
            if (wait_release) {
                if (!stable_pressed) wait_release = false;
            } else if (stable_pressed) {
                cycle_preset(true, "button");
            }
        }

        /* Blue LED blink state machine + snapshot for RGB frame */
        app_state_t snap;
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (s_state.blue_mode == BLUE_MODE_BLINK &&
            (t - s_state.last_blue_toggle_ms) >= (int64_t)s_state.period_ms) {
            s_state.blue_on = !s_state.blue_on;
            s_state.last_blue_toggle_ms = t;
            blue_hw_write(s_state.blue_on);
        }
        snap = s_state;
        xSemaphoreGive(s_lock);

        /* WS2812 RGB animation */
        uint8_t r, g, b;
        compute_rgb_output(&snap, t, &r, &g, &b);
        rgb_hw_write(r, g, b);

        vTaskDelay(pdMS_TO_TICKS(NANOC6_TICK_MS));
    }
}

/* ---- HTTP Server (LAN Web UI) -------------------------------------------------------- */

static esp_err_t send_status_json(httpd_req_t *req)
{
    char body[512];
    int n = format_status_json(body, sizeof(body));
    if (n < 0 || (size_t)n >= sizeof(body)) {
        return httpd_resp_send_500(req);
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, body, n);
}

static esp_err_t send_bad_request(httpd_req_t *req, const char *msg)
{
    char body[160];
    snprintf(body, sizeof(body), "{\"error\":\"%s\"}", msg);
    httpd_resp_set_status(req, "400 Bad Request");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, body);
}

static esp_err_t handle_index(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, web_ui_html_start, (ssize_t)strlen(web_ui_html_start));
}

static esp_err_t handle_status(httpd_req_t *req)
{
    return send_status_json(req);
}

static esp_err_t handle_toggle(httpd_req_t *req)
{
    cycle_preset(false, "web");
    return send_status_json(req);
}

static esp_err_t handle_state(httpd_req_t *req)
{
    if (req->content_len <= 0 || req->content_len > 384) {
        return send_bad_request(req, "invalid request body size");
    }
    char buf[385];
    size_t received = 0;
    while (received < req->content_len) {
        int r = httpd_req_recv(req, buf + received, req->content_len - received);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (r <= 0) return ESP_FAIL;
        received += (size_t)r;
    }
    buf[received] = '\0';

    cJSON *root = cJSON_Parse(buf);
    if (!root || !cJSON_IsObject(root)) {
        if (root) cJSON_Delete(root);
        return send_bad_request(req, "expected JSON object");
    }

    char err_msg[96];
    bool ok = apply_json_update(root, "web", err_msg, sizeof(err_msg));
    cJSON_Delete(root);
    if (!ok) {
        return send_bad_request(req, err_msg);
    }
    return send_status_json(req);
}

static esp_err_t handle_bootloader(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr(req, "{\"ok\":true,\"rebooting\":\"bootloader\"}");
    schedule_bootloader_reboot();
    return err;
}

static esp_err_t start_http_server(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 80;
    cfg.max_uri_handlers = 8;
    cfg.lru_purge_enable = true;
    cfg.stack_size = 4096;

    esp_err_t err = httpd_start(&s_httpd, &cfg);
    if (err != ESP_OK) return err;

    static const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = handle_index},
        {.uri = "/api/status", .method = HTTP_GET, .handler = handle_status},
        {.uri = "/api/state", .method = HTTP_POST, .handler = handle_state},
        {.uri = "/api/toggle", .method = HTTP_POST, .handler = handle_toggle},
        {.uri = "/api/bootloader", .method = HTTP_POST, .handler = handle_bootloader},
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); ++i) {
        err = httpd_register_uri_handler(s_httpd, &routes[i]);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

/* ---- Wi-Fi IP Announcement ----------------------------------------------------------- */

static void on_got_ip(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    (void)id;
    const ip_event_got_ip_t *ev = (const ip_event_got_ip_t *)data;
    if (!ev) return;
    char ip[20];
    snprintf(ip, sizeof(ip), IPSTR, IP2STR(&ev->ip_info.ip));
    ESP_LOGI(TAG, "LAN Web UI ready: http://%s/", ip);
    char payload[96];
    snprintf(payload, sizeof(payload), "{\"ip\":\"%s\",\"url\":\"http://%s/\"}", ip, ip);
    eh_event("web_ready", payload);
}

/* ---- EspHub CLI Command -------------------------------------------------------------- */

static int cmd_led(int argc, char **argv, eh_out_t *out)
{
    if (argc < 2 || strcmp(argv[1], "status") == 0) {
        app_state_t snap;
        state_snapshot(&snap);
        char ip[20];
        get_sta_ip(ip, sizeof(ip));
        eh_outf(out, "board: %s (%s)\n", NANOC6_BOARD_LABEL, NANOC6_SOC_NAME);
        eh_outf(out, "blue: %s (on=%s, period=%" PRIu32 " ms, GPIO%d)\n",
                blue_mode_str(snap.blue_mode), snap.blue_on ? "true" : "false",
                snap.period_ms, (int)NANOC6_BLUE_LED_GPIO);
        eh_outf(out, "rgb: %s #%02x%02x%02x brightness=%u%% (GPIO%d, pwr=GPIO%d)\n",
                rgb_mode_str(snap.rgb_mode), (unsigned)snap.rgb_r, (unsigned)snap.rgb_g,
                (unsigned)snap.rgb_b, (unsigned)snap.brightness,
                (int)NANOC6_RGB_DATA_GPIO, (int)NANOC6_RGB_PWR_GPIO);
        eh_outf(out, "button: GPIO%d presses=%" PRIu32 " preset=%u\n",
                (int)NANOC6_BUTTON_GPIO, snap.press_count, (unsigned)snap.preset_idx);
        eh_outf(out, "web: http://%s/ (LAN-only, 0 PSRAM)\n", ip);
        return 0;
    }

    if (strcmp(argv[1], "toggle") == 0) {
        cycle_preset(false, "cmd");
        eh_outf(out, "preset=%u\n", (unsigned)s_state.preset_idx);
        return 0;
    }

    if (strcmp(argv[1], "blue") == 0 && argc >= 3) {
        blue_mode_t mode;
        if (!parse_blue_mode(argv[2], &mode)) {
            eh_outf(out, "usage: led blue <blink [100..2000]|solid|off>\n");
            return 1;
        }
        cJSON *obj = cJSON_CreateObject();
        cJSON_AddStringToObject(obj, "blue_mode", blue_mode_str(mode));
        if (mode == BLUE_MODE_BLINK && argc >= 4) {
            cJSON_AddNumberToObject(obj, "period_ms", strtol(argv[3], NULL, 10));
        }
        char err[96];
        bool ok = apply_json_update(obj, "cmd", err, sizeof(err));
        cJSON_Delete(obj);
        if (!ok) {
            eh_outf(out, "%s\n", err);
            return 1;
        }
        eh_outf(out, "blue=%s\n", blue_mode_str(mode));
        return 0;
    }

    if (strcmp(argv[1], "rgb") == 0 && argc >= 3) {
        rgb_mode_t mode;
        if (!parse_rgb_mode(argv[2], &mode)) {
            eh_outf(out, "usage: led rgb <rainbow|solid [#RRGGBB]|breathe [#RRGGBB]|off>\n");
            return 1;
        }
        cJSON *obj = cJSON_CreateObject();
        cJSON_AddStringToObject(obj, "rgb_mode", rgb_mode_str(mode));
        if (argc >= 4) {
            cJSON_AddStringToObject(obj, "color", argv[3]);
        }
        char err[96];
        bool ok = apply_json_update(obj, "cmd", err, sizeof(err));
        cJSON_Delete(obj);
        if (!ok) {
            eh_outf(out, "%s\n", err);
            return 1;
        }
        eh_outf(out, "rgb=%s\n", rgb_mode_str(mode));
        return 0;
    }

    if (strcmp(argv[1], "brightness") == 0 && argc >= 3) {
        cJSON *obj = cJSON_CreateObject();
        cJSON_AddNumberToObject(obj, "brightness", strtol(argv[2], NULL, 10));
        char err[96];
        bool ok = apply_json_update(obj, "cmd", err, sizeof(err));
        cJSON_Delete(obj);
        if (!ok) {
            eh_outf(out, "%s\n", err);
            return 1;
        }
        eh_outf(out, "brightness=%u%%\n", (unsigned)s_state.brightness);
        return 0;
    }

    eh_outf(out, "usage: led [status|toggle|blue <blink [ms]|solid|off>|rgb <rainbow|solid [#RRGGBB]|breathe [#RRGGBB]|off>|brightness <0..100>]\n");
    return 1;
}

/* ---- Public Entrypoints -------------------------------------------------------------- */

void nanoc6_led_hardware_init(void)
{
    /* Blue LED (GPIO7, active-high) + WS2812 RGB Power Enable (GPIO19, active-high) */
    gpio_config_t out_cfg = {
        .pin_bit_mask = (1ULL << NANOC6_BLUE_LED_GPIO) | (1ULL << NANOC6_RGB_PWR_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&out_cfg);
    gpio_set_level(NANOC6_RGB_PWR_GPIO, 1);
    blue_hw_write(true);

    /* Front user button (GPIO9, active-low) */
    gpio_config_t btn_cfg = {
        .pin_bit_mask = (1ULL << NANOC6_BUTTON_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&btn_cfg);

    /* WS2812 RGB LED on GPIO20 via RMT */
    led_strip_config_t strip_cfg = {
        .strip_gpio_num = NANOC6_RGB_DATA_GPIO,
        .max_leds = 1,
        .led_model = LED_MODEL_WS2812,
    };
    led_strip_rmt_config_t rmt_cfg = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10000000,
    };
    esp_err_t err = led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &s_strip);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "led_strip_new_rmt_device failed: %s", esp_err_to_name(err));
        s_strip = NULL;
    } else {
        led_strip_clear(s_strip);
    }
}

esp_err_t nanoc6_led_start(void)
{
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) return ESP_ERR_NO_MEM;

    s_state.last_blue_toggle_ms = now_ms();
    blue_hw_write(true);

    esp_err_t err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_got_ip, NULL);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to register IP event handler: %s", esp_err_to_name(err));
    }

    err = eh_cmd_register("led",
                          "Control NanoC6 Blue & RGB LEDs: led [status|toggle|blue|rgb|brightness]",
                          cmd_led);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "eh_cmd_register(led) failed: %s", esp_err_to_name(err));
    }

    err = start_http_server();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTP server start failed: %s", esp_err_to_name(err));
        return err;
    }

    if (xTaskCreate(nanoc6_io_task, "nanoc6_io", 4096, NULL, 5, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "%s ready: Blue=GPIO%d RGB=GPIO%d (pwr=GPIO%d) Btn=GPIO%d HTTP=:80 (LAN-only)",
             NANOC6_BOARD_LABEL, (int)NANOC6_BLUE_LED_GPIO, (int)NANOC6_RGB_DATA_GPIO,
             (int)NANOC6_RGB_PWR_GPIO, (int)NANOC6_BUTTON_GPIO);
    return ESP_OK;
}
