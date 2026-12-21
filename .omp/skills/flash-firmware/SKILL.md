---
name: flash-firmware
description: Build this repo's Eyelash Corne ZMK firmware locally in Docker and flash it to the nice!nano mounted as NICENANO, in one step. Use when asked to build, flash, apply, or test a keymap or firmware change on the dongle, left half, right half, or with settings_reset.
---

# Build and flash the Corne firmware

`flash.sh` (in this skill's directory) does the whole job: syncs the west workspace, builds the target in `zmkfirmware/zmk-build-arm:stable`, checks the image fits the bootloader, waits for the `NICENANO` drive, copies the `.uf2`, and confirms the board rebooted.

## Run it

1. Pick the target from the user's request; default `dongle`. The keymap lives on the dongle, so keymap changes only ever need `dongle`. `left`/`right` only for half-side changes (shield, nice!view, lighting); `reset` erases pairing.
2. If `/dev/disk/by-label/NICENANO` doesn't exist yet, tell the user in the same message as the run to double-press reset on that board; the script waits up to 5 minutes for it. All boards are nice!nanos, so the drive can't tell which board is attached: name the board you expect.
3. Run from the repo root with a long timeout (first run's `west update` takes minutes; a normal build is ~10 s):

   ```sh
   bash .omp/skills/flash-firmware/flash.sh [dongle|left|right|reset] [--build-only|--no-build]
   ```

4. Report the `FLASH:`/`RAM:` lines and the last status line (`flashed…`, `dongle is back on USB…`).

## Failures

- **Build failed:** the script prints the error lines and the log path (`/tmp/zmk-<target>-build.log`). Fix the source and rerun; don't flash a stale build.
- **Image past `0xad000`:** the Adafruit bootloader rejects it and the board would stay in the bootloader. Shrink the image (e.g. fonts in `config/boards/shields/dongle_display/`); never flash it.
- **NICENANO still there after the copy:** the bootloader ignored the image, usually stale state from an earlier partial copy. Have the user double-press reset again, then rerun with `--no-build`.
- **Halves won't connect after flashing a half:** all three boards must run the same build. Flash `reset` then the board's own firmware on every board.
- **Keys behave differently from the keymap on Linux:** keyd remaps the dongle; see `examples/keyd_linux_macos.conf`. It rewrites Left Alt and both Super keys, so prefer `RALT` for an Alt that must reach applications unchanged.
