# USB Serial Gating — Design

Date: 2026-12-12 · Branch: `2026-12-12-platform-abstraction` (stacked on the platform-abstraction refactor) · Size: small change

## Intent and why

Prepare the firmware for a standalone SD-card field logger (the Chinese ESP32-S3 board, phase 2) by making the USB-serial JSON output — today's only output path, feeding the PC map — switchable off per board. This change adds the **gate mechanism only**; no board's behavior changes today. SD writing itself is a follow-up step that will consume the same detection queue.

## Goals

- A per-board compile-time macro `USB_SERIAL_ENABLED` (1/0) in `src/platform/*.h` gating every USB-serial output site in `src/main.cpp`.
- Both existing XIAO boards keep `=1`: byte-identical behavior, both envs build green.
- The detection pipeline (sniff callback → parse → `printQueue` → `printerTask`) stays intact; only the print stage is gated, leaving `send_json_fast`'s JSON formatting as the seam the SD writer reuses.
- README "New boards" recipe documents the seventh macro.

## Non-goals

- SD-card writing (needs the new board's SD/display pinout — not yet supplied).
- Screen support.
- Any change to `mesh-mapper.py`, `tools/`, `test/` (PC side consumes serial JSON; unaffected while boards keep `=1`).
- Runtime/NVS configuration.

## Anti-goals

- New abstraction layers (print wrapper macros, output-destination tables) — standing user constraint: platform definitions stay declarative, nothing complicated.
- Removing USB CDC hardware init entirely (flashing still needs USB; only data/banner output is gated).

## Constraints

- Stacks on the unmerged branch `2026-12-12-platform-abstraction` (builds on the platform-header mechanism).
- Platform header contract grows by exactly one macro; naming matches the existing `*_ENABLED` style.
- Preserve task priorities/stacks/core assignments; no behavior change for `USB_SERIAL_ENABLED=1`.
- Network-share repo quirks: explicit UTF-8 file I/O, assert-once edit scripts, LF/CRLF awareness.

## Approaches

1. **Per-site `#if USB_SERIAL_ENABLED` guards (~11 block guards)** — **chosen.** Matches the codebase's existing preprocessor-gate style (`DUAL_BAND_ENABLED`, `TASK_PINNING_ENABLED`, `LED_INVERTED`); zero new abstraction; greppable/auditable; mechanical diff.
2. Macro wrappers (`SDBG_PRINTLN(x)` compiling to nothing) — rejected: rewrites all ~16 call sites into a new indirection layer the user has ruled out.
3. Runtime flag, or relying on CDC writes being dropped with no host attached — rejected: wasted flash/CPU when off, blocking risk on CDC writes, and it doesn't match the compile-time platform-header architecture.

Gate location also considered: per-board header vs per-env build flag. Picked the header because the SD logger is a dedicated new board, so output mode is a board property; moving to build flags later is trivial if ever needed.

## The how they decided

- Gate name `USB_SERIAL_ENABLED`, per-board header macro, `=1` on both XIAO boards — approved ("Sounds good").
- Scope: gating only; SD writing parked pending the board pinout — approved.

## What's left to the builder

- Exact guard placement per site (block-level where prints cluster).
- `send_json_fast` keeps its formatting when gated (only the print line is guarded — formatting is the SD seam).
- Negative-build verification mechanics (scratch flip of the C5 header to `0`, build, revert).
- README wording for the seventh macro.
