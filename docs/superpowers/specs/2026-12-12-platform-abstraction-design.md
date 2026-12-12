# Platform Abstraction for Sky-Spy Firmware — Design

Date: 2026-12-12
Status: Revised per user direction (simple `platform/` folder, `#ifdef`-guarded headers, `-DPLATFORM_*` compile flag). Awaiting approval.

## Problem

The firmware exists as two nearly identical source trees:

- `src/` — XIAO ESP32-S3 (2.4 GHz only)
- `xiao-c5-5g/` — XIAO ESP32-C5 (dual-band 2.4 + 5 GHz)

`wifi.c`, `opendroneid.c/h`, and `odid_wifi.h` are byte-identical between the
trees. Only `main.cpp` differs (451 vs 735 lines), and the C5 version is a
strict superset: its board-specific behavior sits behind `#if` guards. Adding
boards today means copy-pasting a tree again.

## Goal

One shared codebase where **the platform decides the exact pins and
peripheral settings**, adding a new board = adding one small header + one
build env. Keep it deliberately simple — no runtime abstraction, no
function tables, no board-discovery magic.

## Approach (chosen)

A `platform/` folder with one header per board. Each header's entire body is
wrapped in an `#ifdef` for its platform macro. The PlatformIO env sets the
platform via a compile flag (`-DPLATFORM_<NAME>`); the headers contribute
nothing unless their flag is defined. `main.cpp` includes them through a tiny
umbrella header that also `#error`s when no platform is selected.

Rejected: PlatformIO custom board JSONs (only wrap the same build flags, add
indirection); runtime board table / function pointers (wasted flash/RAM on a
microcontroller; chip-specific WiFi/BLE setup still needs compile-time
branches).

## Design

### File layout (after)

```
platformio.ini               two envs, one per board
src/
  main.cpp                   shared logic (single source of truth)
  board.h                    umbrella: includes all platform headers,
                             #errors if no platform selected
  platform/
    xiao_esp32s3.h           #ifdef PLATFORM_XIAO_ESP32S3 ... #endif
    xiao_esp32c5.h           #ifdef PLATFORM_XIAO_ESP32C5 ... #endif
  opendroneid.c/h, odid_wifi.h, wifi.c   unchanged, shared
xiao-c5-5g/                  deleted after migration
```

`platform/` lives under `src/` so quoted includes resolve
(`#include "platform/xiao_esp32s3.h"`) with zero extra include-path config —
PlatformIO only puts `src/` on the include path by default. A root-level
`platform/` would require `-I` flags for no benefit.

### Platform header contract

Every platform header defines exactly these macros, inside its `#ifdef`:

| Macro | Meaning | S3 value | C5 value |
|---|---|---|---|
| `BOARD_NAME` | string for boot banner | `"XIAO ESP32-S3 (2.4GHz)"` | `"XIAO ESP32-C5 (Dual-Band)"` |
| `BUZZER_PIN` | GPIO for piezo buzzer | `3` | `4` |
| `LED_PIN` | GPIO for onboard LED | `21` | `8` |
| `LED_INVERTED` | `1` = active-low, `0` = active-high | `1` | `0` |
| `DUAL_BAND_ENABLED` | `1` = 5 GHz hopping, `0` = 2.4 GHz only | `0` | `1` |
| `TASK_PINNING_ENABLED` | `1` = pin tasks to cores (dual-core), `0` = plain `xTaskCreate` (single-core) | `1` | `0` |

**`LED_INVERTED` and `TASK_PINNING_ENABLED` must be `1`/`0`, never
`true`/`false`.** They are consumed by `#if` directives, and the C preprocessor
evaluates the identifiers `true`/`false` as `0` (they are not preprocessor
macros). The current C5 source defines `LED_INVERTED false` and uses
`#if LED_INVERTED`, which silently always takes the `#else` branch — it works
on C5 only by accident (active-high *is* the `#else` branch). Carried into the
merged file unchanged, an S3 build would light its active-low LED backwards.
The platform headers fix this by using `1`/`0`.

`TASK_PINNING_ENABLED` replaces the current `#if defined(CONFIG_IDF_TARGET_ESP32C5)`
gate around task creation. That gate really encodes *core count* (C5 is
single-core RISC-V → unpinned tasks; S3 is dual-core → `xTaskCreatePinnedToCore`),
not dual-band. Making it an explicit platform flag keeps chip macros out of
`main.cpp` and preserves both boards' current task placement exactly.

### `platformio.ini` (after)

```ini
[env:seeed_xiao_esp32s3]
platform = https://github.com/pioarduino/platform-espressif32/releases/download/stable/platform-espressif32.zip
framework = arduino
board = seeed_xiao_esp32s3
monitor_speed = 115200
upload_speed = 115200
build_flags =
  -std=gnu++17
  -DPLATFORM_XIAO_ESP32S3
lib_deps =
  bblanchon/ArduinoJson@^6.18.5

[env:seeed_xiao_esp32c5]
platform = https://github.com/pioarduino/platform-espressif32/releases/download/stable/platform-espressif32.zip
framework = arduino
board = esp32c5
monitor_speed = 115200
upload_speed = 115200
build_flags =
  -std=gnu++17
  -DARDUINO_XIAO_ESP32C5
  -DBOARD_HAS_PSRAM
  -DPLATFORM_XIAO_ESP32C5
lib_deps =
  bblanchon/ArduinoJson@^6.18.5
```

The C5 env keeps the core-level flags (`-DARDUINO_XIAO_ESP32C5`,
`-DBOARD_HAS_PSRAM`) that the ESP-IDF/Arduino core needs for the C5 variant;
`-DPLATFORM_XIAO_ESP32C5` is the *project's* selector.

### Merged `main.cpp`

Base is the C5 `main.cpp` (superset). Changes:

1. Replace the inline board-config block (the `#if defined(ARDUINO_XIAO_ESP32C5)`
   pin block) with `#include "board.h"`.
2. Replace `#if defined(CONFIG_IDF_TARGET_ESP32C5)` around task creation with
   `#if TASK_PINNING_ENABLED` (pinned branch under `#if`, unpinned under
   `#else` — bodies swap relative to the old chip-macro condition).
3. Everything else stays: `#if DUAL_BAND_ENABLED` gates channel hopping,
   `#if LED_INVERTED` gates LED polarity, and `send_json_fast` keeps the C5
   unified schema that always emits `band` and `channel`.

### JSON output

One schema on every board. `send_json_fast` always emits:

```json
{"mac":"...","rssi":-50,"band":"2.4GHz","channel":6,"drone_lat":...,"drone_long":...,"drone_altitude":...,"pilot_lat":...,"pilot_long":...,"basic_id":"..."}
```

S3 reports `"2.4GHz"` with its fixed channel (or BLE); C5 reports the band and
hopped channel. `mesh-mapper.py` reads detections exclusively via
`detection.get(...)`, so the extra keys are ignored on the PC side. This gives
phase 2 (SD-card logging) one schema to write.

### Adding a new board later

1. Add `src/platform/<name>.h` (copy an existing one, fill the six macros).
2. Add its `#include` + name to the `#error` guard in `src/board.h`.
3. Add a `platformio.ini` env with `-DPLATFORM_<NAME>` plus any core flags.

(The near-term Chinese ESP32-S3 board with SD slot + screen follows this once
its pinout is known; SD/screen macros get added to the contract then.)

## What's unchanged

- Detection pipeline: WiFi/BLE sniffing → OpenDroneID decode → `uavs[]` →
  `printQueue` → JSON.
- `mesh-mapper.py`, `tools/`, `test/` — untouched and still working.
- Buzzer/heartbeat semantics, dual-band hopping, task priorities/stacks.

## What's left to the implementer

The implementation plan (task breakdown, exact edits, verification steps) is
written separately — see `docs/superpowers/plans/`.