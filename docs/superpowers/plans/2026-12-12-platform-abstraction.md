# Platform Abstraction Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Collapse the two copy-pasted firmware trees (`src/` + `xiao-c5-5g/`) into one shared source with per-board platform headers selected by a `-DPLATFORM_*` compile flag.

**Architecture:** A `platform/` folder under `src/` holds one header per board; each header's entire body is wrapped in an `#ifdef` for its platform macro. `src/board.h` is a tiny umbrella that includes all platform headers and `#error`s when none is selected. `main.cpp` becomes the C5 superset file with its inline pin block and chip-target task gate removed, so it contains zero board/chip macros.

**Tech Stack:** PlatformIO (pioarduino platform-espressif32), Arduino/ESP-IDF, C/C++17, FreeRTOS. Python 3 + Flask only for the PC-side regression check (unchanged by this plan).

**Spec:** `docs/superpowers/specs/2026-12-12-platform-abstraction-design.md`

## Global Constraints

- Platform selection happens ONLY via `-DPLATFORM_<NAME>` build flags in `platformio.ini`; `src/board.h` `#error`s when no platform macro is defined.
- Platform headers define exactly these six macros: `BOARD_NAME`, `BUZZER_PIN`, `LED_PIN`, `LED_INVERTED`, `DUAL_BAND_ENABLED`, `TASK_PINNING_ENABLED`.
- `LED_INVERTED`, `DUAL_BAND_ENABLED`, `TASK_PINNING_ENABLED` values are `1`/`0`, never `true`/`false` — they are consumed by `#if`, where the preprocessor evaluates the identifiers `true`/`false` as `0`.
- Task priorities, stack sizes, and core assignments are preserved exactly (see Task 1, Step 9 block).
- Detection JSON keeps one schema on every board: always emits `band` and `channel` (C5 `send_json_fast` body, adopted as-is).
- `mesh-mapper.py`, `tools/`, `test/` are not modified by this plan.
- No new `lib_deps`; platform stays the existing pioarduino zip URL in `platformio.ini`.

## Review Focus

Failure modes the spec implies that no build step alone catches. Each is pinned to a test in the owning task.

1. **S3 LED polarity.** If `LED_INVERTED` were defined `true` instead of `1`, `#if LED_INVERTED` silently takes the wrong branch and the S3's active-low LED inverts vs. old firmware. Pinned by: Task 1 Step 3 (exact header content, `1`/`0` + comment) and Task 3 Step 2 (on-hardware LED check).
2. **Task placement.** If `TASK_PINNING_ENABLED` were inverted for C5 (`1`), tasks would pin to nonexistent core 1 on single-core RISC-V → boot hang. Pinned by: Task 1 Step 4 (exact header content) and Task 3 Step 3 (C5 boots and prints banner).
3. **C5 core flags.** Dropping `-DARDUINO_XIAO_ESP32C5` / `-DBOARD_HAS_PSRAM` from the new env misconfigures the C5 core variant/PSRAM. Pinned by: Task 1 Step 6 (exact ini content) and Step 7 (C5 env builds clean).
4. **S3 JSON schema change.** S3 output gains `band`/`channel` keys; the PC side must ignore them. Pinned by: Task 2 Step 5 (`test/test_stale_flap.py` still ALL PASS) and Task 3 Step 4 (mesh-mapper ingests an S3 feed).
5. **Stale references to deleted `xiao-c5-5g/`.** README already points at a nonexistent `seeed_xiao_esp32c6` env; after deletion users following README build nothing. Pinned by: Task 2 Steps 2–3 (grep + README fix).

## File Structure

```
platformio.ini                     MODIFY — S3 env gains -DPLATFORM_XIAO_ESP32S3; new seeed_xiao_esp32c5 env
src/board.h                        CREATE — umbrella selector + #error guard
src/platform/xiao_esp32s3.h        CREATE — S3 pins/capabilities (#ifdef PLATFORM_XIAO_ESP32S3)
src/platform/xiao_esp32c5.h        CREATE — C5 pins/capabilities (#ifdef PLATFORM_XIAO_ESP32C5)
src/main.cpp                       REPLACE — C5 superset file, board block + chip gate removed
xiao-c5-5g/                        DELETE — whole tree, after root builds both envs
README.md                          MODIFY — project structure, build commands (fixes stale esp32c6 refs)
```

---

### Task 1: Platform headers + shared `main.cpp` + both build envs

**Files:**
- Create: `src/platform/xiao_esp32s3.h`, `src/platform/xiao_esp32c5.h`, `src/board.h`
- Modify: `platformio.ini`
- Replace: `src/main.cpp` (from `xiao-c5-5g/src/main.cpp`, then two edits)

**Interfaces:**
- Consumes: nothing (first task).
- Produces: the six-macro platform contract (`BOARD_NAME`, `BUZZER_PIN`, `LED_PIN`, `LED_INVERTED`, `DUAL_BAND_ENABLED`, `TASK_PINNING_ENABLED`) consumed by `main.cpp` and by future board headers (e.g. the planned CN-S3 board); `src/board.h` as the single include point.

- [ ] **Step 1: Baseline builds (prove the toolchain and current state are green before touching anything)**

Run: `pio run -e seeed_xiao_esp32s3` (repo root)
Expected: `SUCCESS`

Run: `pio run -e seeed_xiao_esp32c5` inside `xiao-c5-5g/`
Expected: `SUCCESS` (first run downloads the C5 platform; this may take several minutes)

- [ ] **Step 2: Baseline Python check**

Run: `python test/test_stale_flap.py mesh-mapper.py`
Expected: `RESULT: ALL PASS` (mesh-mapper is untouched by this plan; this guards against accidental edits later)

- [ ] **Step 3: Create `src/platform/xiao_esp32s3.h`**

Exact content (values are fixed by the spec — do not substitute `true`/`false`):

```c
// Seeed XIAO ESP32-S3 — dual-core, 2.4 GHz only.
// Values must be 1/0, never true/false: they are consumed by #if, and the
// preprocessor evaluates the identifiers true/false as 0.
#ifdef PLATFORM_XIAO_ESP32S3

  #define BOARD_NAME           "XIAO ESP32-S3 (2.4GHz)"
  #define BUZZER_PIN           3    // GPIO3 (physical D2), PWM-capable
  #define LED_PIN              21   // GPIO21, onboard orange LED
  #define LED_INVERTED         1    // 1 = active-low
  #define DUAL_BAND_ENABLED    0    // no 5 GHz radio
  #define TASK_PINNING_ENABLED 1    // dual-core: pin tasks to cores

#endif // PLATFORM_XIAO_ESP32S3
```

- [ ] **Step 4: Create `src/platform/xiao_esp32c5.h`**

Exact content:

```c
// Seeed XIAO ESP32-C5 — single-core RISC-V, dual-band 2.4 + 5 GHz.
// Values must be 1/0, never true/false: they are consumed by #if, and the
// preprocessor evaluates the identifiers true/false as 0.
#ifdef PLATFORM_XIAO_ESP32C5

  #define BOARD_NAME           "XIAO ESP32-C5 (Dual-Band)"
  #define BUZZER_PIN           4    // GPIO4 (physical D2, same pad as S3), PWM-capable
  #define LED_PIN              8    // GPIO8, onboard LED
  #define LED_INVERTED         0    // 0 = active-high
  #define DUAL_BAND_ENABLED    1    // 5 GHz channel hopping
  #define TASK_PINNING_ENABLED 0    // single-core: plain xTaskCreate

#endif // PLATFORM_XIAO_ESP32C5
```

- [ ] **Step 5: Create `src/board.h`**

Exact content:

```c
// Platform selector. Each header under platform/ is fully wrapped in an
// #ifdef for its PLATFORM_* macro, which platformio.ini sets per env, so
// including all of them here is safe — exactly one contributes definitions.
#pragma once

#include "platform/xiao_esp32s3.h"
#include "platform/xiao_esp32c5.h"

#if !defined(PLATFORM_XIAO_ESP32S3) && !defined(PLATFORM_XIAO_ESP32C5)
  #error "No platform selected. Add -DPLATFORM_XIAO_ESP32S3 or -DPLATFORM_XIAO_ESP32C5 to build_flags in platformio.ini."
#endif
```

- [ ] **Step 6: Update `platformio.ini`**

Replace the whole file with (keeps existing S3 settings verbatim, adds the selector flag, adds the C5 env migrated from `xiao-c5-5g/platformio.ini`):

```ini
; Sky-Spy RemoteID Scanner — one source tree, multiple boards.
; Each env selects a platform via -DPLATFORM_<NAME> (see src/board.h).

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

- [ ] **Step 7: Verify both envs build with the old `main.cpp` still in place**

Run: `pio run -e seeed_xiao_esp32s3 && pio run -e seeed_xiao_esp32c5`
Expected: both `SUCCESS`. (The old `src/main.cpp` ignores the new `-DPLATFORM_*` flags and still has its own pin block, so behavior is unchanged at this point. The C5 env now builds from the root tree.)

- [ ] **Step 8: Commit the mechanism**

```bash
git add src/board.h src/platform/ platformio.ini
git commit -m "Add platform/ headers and C5 build env"
```

- [ ] **Step 9: Replace `src/main.cpp` with the C5 superset, then apply the two edits**

Copy `xiao-c5-5g/src/main.cpp` over `src/main.cpp` (the C5 file is a strict superset of the old S3 one; `opendroneid.*`, `odid_wifi.h`, `wifi.c` are byte-identical between trees, so nothing else changes). Then apply exactly two edits:

**Edit A — replace the inline board-config block** (the banner comment `// Board-specific configuration` through the `#endif` that closes the `#if defined(ARDUINO_XIAO_ESP32C5)` / `#else` / `#endif` pin block, ~lines 30–49 of the copied file) with:

```c
// ============================================================================
// Platform configuration (pins + capabilities) — see src/board.h and
// src/platform/. Selected by -DPLATFORM_<NAME> in platformio.ini.
// ============================================================================

#include "board.h"
```

**Edit B — replace the task-creation gate.** The old block reads `#if defined(CONFIG_IDF_TARGET_ESP32C5)` (unpinned branch) / `#else` (pinned branch). Replace the entire block, including the two stale note lines above it (`// Note: ESP32-C5 is single-core...` / `// ESP32-S3 is dual-core...`), with this block — note the branches swap relative to the old condition, and priorities/stacks/cores are unchanged:

```c
  #if TASK_PINNING_ENABLED
  // Dual-core (ESP32-S3): distribute tasks across cores
  xTaskCreatePinnedToCore(bleScanTask, "BLEScanTask", 10000, NULL, 1, NULL, 1);
  xTaskCreatePinnedToCore(wifiProcessTask, "WiFiProcessTask", 10000, NULL, 1, NULL, 0);
  xTaskCreatePinnedToCore(printerTask, "PrinterTask", 10000, NULL, 1, NULL, 1);
  xTaskCreatePinnedToCore(buzzerTask, "BuzzerTask", 4096, NULL, 1, NULL, 1);
  #if DUAL_BAND_ENABLED
  xTaskCreatePinnedToCore(channelHopTask, "ChannelHopTask", 4096, NULL, 2, NULL, 0);
  #endif
  #else
  // Single-core (ESP32-C5, RISC-V): all tasks scheduled on core 0
  xTaskCreate(bleScanTask, "BLEScanTask", 10000, NULL, 1, NULL);
  xTaskCreate(wifiProcessTask, "WiFiProcessTask", 10000, NULL, 1, NULL);
  xTaskCreate(printerTask, "PrinterTask", 10000, NULL, 1, NULL);
  xTaskCreate(buzzerTask, "BuzzerTask", 4096, NULL, 1, NULL);
  #if DUAL_BAND_ENABLED
  xTaskCreate(channelHopTask, "ChannelHopTask", 4096, NULL, 2, NULL);  // Higher priority for timing
  #endif
  #endif
```

Nothing else in the file changes: the `#if LED_INVERTED` / `#if DUAL_BAND_ENABLED` blocks now read the `1`/`0` values from the platform headers, and `send_json_fast` keeps the C5 body that always emits `band`/`channel`.

- [ ] **Step 10: Verify no board/chip knowledge remains in `main.cpp`**

Run: `grep -n "ARDUINO_XIAO_ESP32C5\|CONFIG_IDF_TARGET\|define BUZZER_PIN\|define LED_INVERTED\|define DUAL_BAND_ENABLED" src/main.cpp`
Expected: no matches (all board knowledge now lives in `src/platform/` + `platformio.ini`)

- [ ] **Step 11: Build both envs**

Run: `pio run -e seeed_xiao_esp32s3 && pio run -e seeed_xiao_esp32c5`
Expected: both `SUCCESS`

- [ ] **Step 12: Commit the merge**

```bash
git add src/main.cpp
git commit -m "Merge main.cpp onto shared source selected by platform headers"
```

---

### Task 2: Remove the duplicate tree + fix docs

**Files:**
- Delete: `xiao-c5-5g/` (entire tree)
- Modify: `README.md`

**Interfaces:**
- Consumes: Task 1's root `platformio.ini` envs (`seeed_xiao_esp32s3`, `seeed_xiao_esp32c5`) — both boards now build from the root, so `xiao-c5-5g/` is dead weight.
- Produces: a single firmware tree; README that matches reality.

- [ ] **Step 1: Delete the duplicate tree**

Run: `git rm -r xiao-c5-5g`
Expected: tree removed from index and working directory

- [ ] **Step 2: Find stale references**

Run: `grep -rn "xiao-c5-5g\|esp32c6" --include="*.md" --include="*.py" --include="*.ini" . --exclude-dir=.git --exclude-dir=.pio --exclude-dir=docs`
Expected: only `README.md` hits (the project-structure line and the two `seeed_xiao_esp32c6` build references — the latter were already stale before this refactor). Fix all of them in Step 3.

- [ ] **Step 3: Update `README.md`**

Three targeted changes:

1. In the **Setup Steps → Build firmware** block, replace the `# For ESP32-C6` / `pio run -e seeed_xiao_esp32c6` lines with:
   ```bash
   # For ESP32-C5 (dual-band 2.4 + 5 GHz)
   pio run -e seeed_xiao_esp32c5
   ```
2. In **Project Structure**, replace the `xiao-c5-5g/` entry with the platform layout:
   ```
   ├── src/
   │   ├── main.cpp           # Main application code (shared by all boards)
   │   ├── board.h            # Platform selector (includes src/platform/*)
   │   ├── platform/          # Per-board pin/capability headers
   │   │   ├── xiao_esp32s3.h
   │   │   └── xiao_esp32c5.h
   │   ├── opendroneid.h
   │   ├── opendroneid.c
   │   ├── odid_wifi.h
   │   └── wifi.c
   ```
   (keep the rest of the tree listing as-is)
3. In **Building for Different Boards**, replace the `**ESP32-C6:**` block with:
   ```bash
   **ESP32-C5 (dual-band):**
   pio run -e seeed_xiao_esp32c5 -t upload
   ```
   and add one line after it: `New boards: add a header in src/platform/, register it in src/board.h, add an env with -DPLATFORM_<NAME> in platformio.ini.`

- [ ] **Step 4: Rebuild both envs from the root (nothing depended on the deleted tree)**

Run: `pio run -e seeed_xiao_esp32s3 && pio run -e seeed_xiao_esp32c5`
Expected: both `SUCCESS`

- [ ] **Step 5: Python regression (Review Focus #4)**

Run: `python test/test_stale_flap.py mesh-mapper.py`
Expected: `RESULT: ALL PASS`

- [ ] **Step 6: Commit**

```bash
git add -A
git commit -m "Remove duplicate xiao-c5-5g tree; fix README build docs"
```

---

### Task 3: On-hardware verification (manual — needs the physical boards)

**Files:** none (verification only)

**Interfaces:**
- Consumes: both flashable envs from Task 1.
- Produces: confirmation that preserved behavior (LED polarity, task placement, JSON ingestion) matches the old firmware on real hardware.

- [ ] **Step 1: S3 flash + boot banner**

Run: `pio run -e seeed_xiao_esp32s3 -t upload && pio device monitor -e seeed_xiao_esp32s3`
Expected banner lines: `Board: XIAO ESP32-S3 (2.4GHz)` and `Mode: SINGLE-BAND (2.4GHz WiFi only)`

- [ ] **Step 2: S3 behavior check (Review Focus #1, #4)**

With a RemoteID drone or simulator in range (or `tools/ds110_bridge.py` feed):
- Serial shows detection JSON including `"band":"2.4GHz"` and a `channel` value.
- On detection: buzzer plays the 3-beep sequence and the onboard LED flashes — same behavior as the old firmware (LED polarity is correct only if `LED_INVERTED 1` took effect).
- In `mesh-mapper.py`: run `python mesh-mapper.py`, select the board's port, confirm the drone appears on the map (the new `band`/`channel` keys are ignored via `.get()`).

- [ ] **Step 3: C5 flash + boot check (Review Focus #2)**

Run: `pio run -e seeed_xiao_esp32c5 -t upload && pio device monitor -e seeed_xiao_esp32c5`
Expected: `Board: XIAO ESP32-C5 (Dual-Band)` and `Mode: DUAL-BAND (2.4GHz + 5GHz WiFi)`; device boots normally (no hang → task pinning is correct for single-core); detection JSON shows 5GHz entries as the channel hop task cycles channels 149/153/157/161/165.

- [ ] **Step 4: Selector negative check (optional)**

Temporarily remove `-DPLATFORM_XIAO_ESP32S3` from the S3 env's `build_flags`, run `pio run -e seeed_xiao_esp32s3`, expect the `#error "No platform selected..."` from `src/board.h`, then restore the flag and rebuild `SUCCESS`.