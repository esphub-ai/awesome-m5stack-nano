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
- **Web UI on the LAN and from anywhere**: Control Blue LED (`blink` / `solid` / `off`, blink interval), WS2812 RGB (`rainbow` / `solid` / `breathe` / `off`, color picker, brightness), cycle presets, or return to EspHub Bootloader.
  - LAN: `http://<lan-ip>/` (HTTP port 80).
  - Remote: `https://<device-slug>.esphub.sh` through the EspHub reverse tunnel, signed in with the EspHub account that owns the device.
- **esphub.sh tunnel without PSRAM**: the tunnel uses `EH_TUNNEL_CONFIG_NO_PSRAM()` (2 streams, 2 KiB windows) and reserves ~47 KiB of internal SRAM once at boot, including a private 32 KiB mbedTLS pool. Opening the remote page does not take TLS memory from the LED app. If the reservation fails, the app logs it and keeps running LAN-only.
- **EspHub remote control (`devices_send` & `led` command)**:
  - Send JSON messages over EspHub MCP (`devices_send`) from anywhere, e.g. `{"cmd":"status"}`, `{"cmd":"toggle"}`, `{"blue_mode":"solid","rgb_mode":"solid","color":"#00ff88","brightness":50}`, or `{"cmd":"bootloader"}`.
  - Console command: `led [status|toggle|blue <blink [ms]|solid|off>|rgb <rainbow|solid [#RRGGBB]|breathe [#RRGGBB]|off>|brightness <0..100>]`.
