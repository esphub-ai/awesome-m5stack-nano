# NanoC6 LED Web

Interactive LED controller with onboard button preset cycling, LAN Web UI, and EspHub remote control for the **M5Stack NanoC6** (`m5stack/nanoc6`, ESP32-C6, 4 MB Flash, 0 PSRAM).

## Hardware Mapping

| Peripheral | GPIO | Notes |
| --- | --- | --- |
| Blue LED | `GPIO7` | Active-high |
| Front Button | `GPIO9` | Active-low, short press cycles presets |
| WS2812 RGB Power | `GPIO19` | Active-high power enable |
| WS2812 RGB Data | `GPIO20` | Single WS2812 pixel via RMT |

## Features

- **Physical button (GPIO9)**: Short press cycles 4 presets (Blue blink + Rainbow → Blue solid + Cyan → Blue fast blink + Coral breathe → All off) and emits an `led_state` EspHub event.
- **LAN Web UI (`http://<lan-ip>/`)**: Control Blue LED (`blink` / `solid` / `off`, blink interval), WS2812 RGB (`rainbow` / `solid` / `breathe` / `off`, color picker, brightness), cycle presets, or return to EspHub Bootloader. Because ESP32-C6 has no PSRAM, the web server runs on LAN HTTP port 80 instead of EspHub reverse HTTP tunnel.
- **EspHub remote control (`devices_send` & `led` command)**:
  - Send JSON messages over EspHub MCP (`devices_send`) from anywhere, e.g. `{"cmd":"status"}`, `{"cmd":"toggle"}`, `{"blue_mode":"solid","rgb_mode":"solid","color":"#00ff88","brightness":50}`, or `{"cmd":"bootloader"}`.
  - Console command: `led [status|toggle|blue <blink [ms]|solid|off>|rgb <rainbow|solid [#RRGGBB]|breathe [#RRGGBB]|off>|brightness <0..100>]`.
