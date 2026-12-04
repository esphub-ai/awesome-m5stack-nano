# awesome-m5stack-nano

EspHub projects and firmware examples for M5Stack Nano series.

## Supported Boards

- `m5stack/nanoc6`

## Projects

| Slug | Name | Boards |
| --- | --- | --- |
| `nanoc6-led-web` | NanoC6 LED Web | `m5stack/nanoc6` |

## Return to EspHub Bootloader

For an in-app **Return to EspHub Bootloader** action, include `eh_agent.h` and call `eh_enter_bootloader()` after `eh_agent_start()` succeeds. The device restarts on success. If the call returns an error, report it in the application.
