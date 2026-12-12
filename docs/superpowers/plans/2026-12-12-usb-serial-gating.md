# USB Serial Gating Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make every USB-serial output site in the firmware switchable off per board via a compile-time macro, with no behavior change for the two existing XIAO boards.

**Architecture:** Add one macro `USB_SERIAL_ENABLED` (1/0) to the platform-header contract. Wrap each serial-output block in `src/main.cpp` with `#if USB_SERIAL_ENABLED … #endif`. The detection pipeline (sniff → parse → `printQueue` → `printerTask` → `send_json_fast`) stays intact; only the printing stage is gated, so `send_json_fast`'s JSON formatting remains the seam a future SD writer reuses.

**Tech Stack:** Arduino / ESP-IDF (C/C++), PlatformIO (platform pinned to `55.03.313` / core 3.3.13), preprocessor gating.

**Spec:** `docs/superpowers/specs/2026-12-12-usb-serial-gating-design.md`

## Global Constraints

- Platform is pinned to `55.03.313` (Arduino core 3.3.13). Do not change `platform` or add `lib_deps`.
- Preserve task priorities, stack sizes, and core assignments exactly. No behavior change for `USB_SERIAL_ENABLED=1`.
- Both existing boards (`xiao_esp32s3.h`, `xiao_esp32c5.h`) keep `USB_SERIAL_ENABLED 1`.
- Work on branch `2026-12-12-platform-abstraction` (stacked on the unmerged platform-abstraction refactor). Do not merge/push without the user's call.
- Platform-header contract grows by exactly one macro; naming matches the existing `*_ENABLED` style.
- Network-share repo quirks: explicit UTF-8 file I/O (`encoding="utf-8"`), assert-once edit scripts, LF/CRLF awareness. `pio` output containing `•` needs `PYTHONIOENCODING=utf-8`.
- Long builds must run via the established detached runner (`.superpowers/sdd/2026-12-12-platform-abstraction/run_builds.py` pattern) if they exceed the tool timeout.

## Review Focus

The five failure modes most likely to bite, each pinned to a test in Task 1:

1. **A `Serial.*` site left ungated** → serial output leaks when gated off. Pinned by: negative-build binary-string check (banner + runtime strings absent from `firmware.bin` when off) and the grep review in Step 6.
2. **A guard wrapping non-print code** (`tone`, `digitalWrite`, queue sends, critical sections) → behavior changes when off, or compile break. Pinned by: build green + the "guards contain only `Serial.*`" review in Step 3.
3. **On-path (`=1`) drift** — a guarded print altered or moved, changing serial output. Pinned by: additive-only diff (guards are added `#if`/`#endif` lines; the print statements themselves are unchanged) + both envs building green in Step 5.
4. **`send_json_fast` formatting removed instead of just the print** → the SD seam is lost. Pinned by: the review note in Step 3 that only the `Serial.println(json_msg)` line is guarded and the `snprintf` block is intact.
5. **Nested-preprocessor mismatch** (USB gate around prints that sit inside `#if DUAL_BAND_ENABLED` branches in `initializeWiFi` / `loop` status) → unbalanced `#endif` or wrong gating. Pinned by: build green (the compiler catches unbalanced directives) + the negative-build string check.

## File Structure

- Modify `src/platform/xiao_esp32s3.h` — add `USB_SERIAL_ENABLED 1` to the board contract.
- Modify `src/platform/xiao_esp32c5.h` — add `USB_SERIAL_ENABLED 1` to the board contract.
- Modify `src/board.h` — enforce that every platform header defines `USB_SERIAL_ENABLED` (`#error` otherwise).
- Modify `src/main.cpp` — block guards around all serial-output sites (12 sites, 18 `Serial.*` lines).
- Modify `README.md` — "New boards" recipe: six → seven board macros.
- No new files. No unit-test files: verification is compile-based (build green on-state + binary-string check off-state), because there is no hardware-free harness for serial output.

**Interfaces:**
- Consumes: the platform-header mechanism from the refactor — `src/board.h` includes each `src/platform/<board>.h`, and `-DPLATFORM_<BOARD>` in `platformio.ini` selects one.
- Produces: the `USB_SERIAL_ENABLED` macro (defined `1`/`0` in every platform header, enforced by `board.h`), and the intact `printQueue` / `printerTask` / `send_json_fast` seam that the future SD-logging step will consume.

---

### Task 1: Gate USB serial output behind `USB_SERIAL_ENABLED`

**Files:**
- Modify: `src/platform/xiao_esp32s3.h`
- Modify: `src/platform/xiao_esp32c5.h`
- Modify: `src/board.h`
- Modify: `src/main.cpp`
- Modify: `README.md`

**Interfaces:**
- Consumes: `board.h` umbrella + `src/platform/*.h` headers + `-DPLATFORM_*` selection (from the refactor).
- Produces: `USB_SERIAL_ENABLED` macro contract; gated serial output in `main.cpp`.

- [ ] **Step 1: Add the macro to both platform headers**

In `src/platform/xiao_esp32s3.h` and `src/platform/xiao_esp32c5.h`, inside the existing `#ifdef PLATFORM_…` guard, add after the `TASK_PINNING_ENABLED` line (match the file's existing two-space indent):

```c
  #define USB_SERIAL_ENABLED  1    // 1 = stream JSON over USB serial; 0 = gate all serial output off (SD-logger boards)
```

Both boards get `1` (no behavior change). Do not add it to `board.h`.

- [ ] **Step 2: Enforce the macro in `board.h`**

In `src/board.h`, immediately after the existing "no platform selected" `#error` block, add a contract check so a future platform header that forgets the macro fails loudly instead of silently evaluating to `0` (which would turn serial off):

```c
#ifndef USB_SERIAL_ENABLED
  #error "Platform header must define USB_SERIAL_ENABLED (1 = serial output on, 0 = off)."
#endif
```

- [ ] **Step 3: Guard every serial-output site in `src/main.cpp`**

Wrap each site below in `#if USB_SERIAL_ENABLED` / `#endif`, matching surrounding indentation. **Guard only `Serial.*` statements** — never `tone`, `digitalWrite`, `xQueue*`, `portENTER_CRITICAL`/`portEXIT_CRITICAL`, or channel/WiFi/BLE setup calls.

| # | Function / block | Guard these `Serial.*` statements | Leave ungated |
|---|---|---|---|
| 1 | `send_json_fast` | the final `Serial.println(json_msg);` **only** | the `mac_str`/`json_msg` declarations and both `snprintf` calls (this formatting is the SD seam) |
| 2 | `loop` 60s status | the `#if DUAL_BAND_ENABLED`/`#else`/`#endif` pair of `Serial.println("{\"status\":…}")` | `last_status = current_millis;` |
| 3 | `initializeSerial` | the **entire function body** (`Serial.begin`, `delay(100)`, all banner `println`/`printf`) | the function itself (called from `setup`; empty when off) |
| 4 | `initializeBuzzer` | `Serial.printf("Buzzer initialized on GPIO%d\n", …)` | `pinMode`, `digitalWrite` |
| 5 | `initializeLED` | `Serial.printf("LED initialized on GPIO%d …")` | `pinMode`, `digitalWrite` |
| 6 | `initializeWiFi` | each `Serial.printf("WiFi promiscuous mode enabled …")` — one inside the `#if DUAL_BAND_ENABLED` branch, one inside the `#else` branch | `nvs_flash_init`, `WiFi.mode/disconnect`, `esp_wifi_set_promiscuous*`, `esp_wifi_set_channel` |
| 7 | `initializeBLE` | `Serial.println("BLE scanning initialized")` | `BLEDevice::init`, `getScan`, `setAdvertisedDeviceCallbacks`, `setActiveScan` |
| 8 | `setup` | `Serial.println("\n[+] Sky-Spy initialized and scanning...\n")` | everything else in `setup` |
| 9 | `buzzerTask` → `if (do_detection)` | `Serial.println("DRONE DETECTED! …")` and `Serial.println("Detection complete - drone identified!")` | the beep/LED loop (`tone`, `digitalWrite`, `vTaskDelay`) |
| 10 | `buzzerTask` → `if (do_heartbeat)` | `Serial.println("Heartbeat: Drone still in range")` | `tone`, LED `digitalWrite`, `vTaskDelay` |
| 11 | `channelHopTask` | the three startup prints: `"[DUAL-BAND] Channel hopping task started"`, `"[DUAL-BAND] Scanning: …"`, and the channel-list `printf` loop | the `for(;;)` hopping loop |
| 12 | `loop` out-of-range | `Serial.println("Drone out of range - stopping heartbeat")` | the `buzzerMux` critical section that clears `device_in_range` |

Guard style (indent `#if`/`#endif` to match the statements):

```cpp
#if USB_SERIAL_ENABLED
      Serial.println("Heartbeat: Drone still in range");
#endif
```

For site 2 and site 6, the guarded prints already sit inside `#if DUAL_BAND_ENABLED` blocks — place the `#if USB_SERIAL_ENABLED` **around** the print(s) so the directives nest cleanly (USB gate outermost). Verify the `#endif` count balances (the compiler in Step 5 will catch it otherwise).

- [ ] **Step 4: Update the README "New boards" recipe**

In `README.md` (the "**New boards:**" paragraph, ~line 342), change "the six board macros" to "the seven board macros" and add `USB_SERIAL_ENABLED` to the macro list, keeping the existing list order and the `- see \`xiao_esp32s3.h\` for the contract` clause. Result should read:

```
**New boards:** add `src/platform/<board>.h` defining the seven board macros (`BOARD_NAME`, `BUZZER_PIN`, `LED_PIN`, `LED_INVERTED`, `DUAL_BAND_ENABLED`, `TASK_PINNING_ENABLED`, `USB_SERIAL_ENABLED` - see `xiao_esp32s3.h` for the contract), include it from `src/board.h`, and add a `platformio.ini` env with `-DPLATFORM_<BOARD>`.
```

- [ ] **Step 5: Build both envs (on-state) and confirm the banner is present**

Run (use the detached runner if the build exceeds the tool timeout):

```
pio run -e seeed_xiao_esp32s3
pio run -e seeed_xiao_esp32c5
```

Expected: both `SUCCESS`. Then confirm serial output is still compiled in:

```
strings .pio/build/seeed_xiao_esp32s3/firmware.bin | grep -c "Sky-Spy RemoteID Scanner"
strings .pio/build/seeed_xiao_esp32c5/firmware.bin | grep -c "Sky-Spy RemoteID Scanner"
```

Expected: each prints `1` or more (banner string present → on-state unchanged).

- [ ] **Step 6: Negative build (off-state) + revert**

1. In `src/platform/xiao_esp32c5.h`, change `#define USB_SERIAL_ENABLED  1` to `#define USB_SERIAL_ENABLED  0`.
2. Rebuild only C5: `pio run -e seeed_xiao_esp32c5`. Expected: `SUCCESS` (off-state compiles clean).
3. Confirm serial output is gone:

```
strings .pio/build/seeed_xiao_esp32c5/firmware.bin | grep -c "Sky-Spy RemoteID Scanner"
strings .pio/build/seeed_xiao_esp32c5/firmware.bin | grep -c "DRONE DETECTED"
strings .pio/build/seeed_xiao_esp32c5/firmware.bin | grep -c "Buzzer initialized"
```

Expected: each prints `0` (gated strings dropped from the image — this is the proof the gate actually removes output, not just that it compiles).

4. Review `grep -n "Serial\." src/main.cpp` and confirm every hit is inside a `#if USB_SERIAL_ENABLED` block (no ungated site remains).
5. Restore `src/platform/xiao_esp32c5.h` to `USB_SERIAL_ENABLED  1` (the value being committed). Do **not** commit the `0` state.

- [ ] **Step 7: Commit**

```bash
git add -- src/platform/xiao_esp32s3.h src/platform/xiao_esp32c5.h src/board.h src/main.cpp README.md
git commit -m "Gate USB serial output behind USB_SERIAL_ENABLED" -- src/platform/xiao_esp32s3.h src/platform/xiao_esp32c5.h src/board.h src/main.cpp README.md
```

Expected: working tree clean afterward (`git status --short` empty). The off-state edit from Step 6 must not appear in the commit.
