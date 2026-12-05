# awesome-m5stack-nano

EspHub projects and firmware examples for M5Stack Nano series.

## On EspHub

[EspHub](https://esphub.ai) gives coding agents such as Claude Code, Codex, and Cursor MCP tools to build, wirelessly OTA-flash, roll back, and remotely access ESP32 boards. The projects in this repository are published to the EspHub catalog and can be installed over the air.

- **Board pages:** [M5Stack NanoC6](https://esphub.ai/boards/m5stack/nanoc6)
- **Project pages:** [NanoC6 LED Web](https://esphub.ai/projects/nanoc6-led-web)
- **Compare:** [Wi-Fi 6 / Thread / Zigbee boards](https://esphub.ai/boards/best/esp32-wifi6-thread)
- **Browse:** [All M5Stack boards](https://esphub.ai/boards/m5stack) · [All ESP32 boards](https://esphub.ai/boards) · [All projects](https://esphub.ai/projects)

## Supported Boards

- `m5stack/nanoc6`

## Projects

| Slug | Name | Boards |
| --- | --- | --- |
| `nanoc6-led-web` | NanoC6 LED Web | `m5stack/nanoc6` |

## Return to EspHub Bootloader

For an in-app **Return to EspHub Bootloader** action, include `eh_agent.h` and call `eh_enter_bootloader()` after `eh_agent_start()` succeeds. The device restarts on success. If the call returns an error, report it in the application.
