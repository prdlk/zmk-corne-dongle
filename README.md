# Update List

- 2026/11/29
  1. Firmware upgraded to **ZMK 4.1** (`cormoran/zmk#main+dya` + Zephyr 4.1); the DYA Studio protocol is updated accordingly.
  2. **Flash all three boards together**: dongle, left half and right half. The 4.1 split protocol is not compatible with the old 0.3 firmware, so a half-flashed keyboard will not connect.
  3. Flash order: flash `settings_reset.uf2` once on every board (clears the old pairing), then flash the matching firmware:
     - Dongle: `eyeslash_corne_central_dongle_oled.uf2`
     - Left: `eyeslash_corne_peripheral_left.uf2`
     - Right: `eyeslash_corne_peripheral_right.uf2`
  4. The nice!view on both halves now uses the built-in ZMK status screen instead of the third-party animated screen (that animation only supported the old ZMK). Layer, battery and connection status are unchanged.
  5. Keys, encoder, RGB effects, backlight and DYA Studio remapping are unchanged.

- 2026/6/22
  1. The keyboard now supports key remapping via DYA STUDIO, which offers better remapping than ZMK Studio. Chinese users can ask the seller for the Chinese installer.
     Site: https://studio.dya.cormoran.works/

- 2024/12/21
  1. Added ZMK Studio support (only the left half needs reflashing).
- 2024/10/24
  1. Changed the power supply mode to reduce power consumption.
  2. Fixed automatic shut-off of the RGB power supply.

> Existing users should update to the latest firmware.

---
# Flashing the firmware

The keyboard has three nice!nano boards: the **dongle**, which plugs into the computer by USB, and the **left** and **right** halves, which connect to the dongle over Bluetooth. All three must run firmware from the same build. Older firmware can't talk to the 4.1 split protocol, so if you only flash some of the boards, the halves won't connect to the dongle.

## 1. Download the firmware

**From Releases (easiest)**

Open the [latest release](https://github.com/prdlk/zmk-corne-dongle/releases/latest) and download the four `.uf2` files, or `eyeslash_corne_firmware.zip`, which holds all of them. You don't need a GitHub account. `SHA256SUMS.txt` lists each file's checksum.

**From a GitHub Actions build**

GitHub Actions builds the firmware (`.github/workflows/build.yml`) on every push to this repo, or when you start the workflow by hand. Use this to get a build newer than the latest release.

1. Open the [Actions tab](https://github.com/prdlk/zmk-corne-dongle/actions/workflows/build.yml) → **Build ZMK firmware**.
2. Open the latest run with a green check. To build a new one, click **Run workflow** and wait for it to finish.
3. Under **Artifacts**, download **`firmware`** (you must be signed in to GitHub) and unzip it.

**From the terminal** (needs the [GitHub CLI](https://cli.github.com/))

```sh
gh run download -R prdlk/zmk-corne-dongle -n firmware -D firmware
```

The `firmware` folder holds four files, one per entry in `build.yaml`:

| File | Flash to |
| --- | --- |
| `settings_reset.uf2` | All three boards, first |
| `eyeslash_corne_central_dongle_oled.uf2` | Dongle |
| `eyeslash_corne_peripheral_left.uf2` | Left half |
| `eyeslash_corne_peripheral_right.uf2` | Right half |

> To change the keymap, fork this repo, edit `config/eyeslash_corne.keymap` (or remap later in DYA Studio), push the change, and download the `firmware` artifact from **your fork's** Actions tab.

## 2. Put a board into bootloader mode

1. Connect the board to the computer with a USB cable that carries data (some cables only charge). Turn the half's power switch on.
2. **Double-press the reset button** quickly. If the board has no reset button, short the `RST` and `GND` pads twice with tweezers.
3. A USB drive named **`NICENANO`** appears. Wait for it before you copy anything.

## 3. Flash all three boards

Do these steps for each board, one at a time:

1. Enter bootloader mode (step 2) and copy **`settings_reset.uf2`** onto the `NICENANO` drive. The drive disconnects when the copy finishes. This clears the old pairing data.
2. Enter bootloader mode again and copy the board's own firmware:
   - Dongle → `eyeslash_corne_central_dongle_oled.uf2`
   - Left half → `eyeslash_corne_peripheral_left.uf2`
   - Right half → `eyeslash_corne_peripheral_right.uf2`

When the copy finishes, the board reboots and the drive disappears. macOS may warn that the disk wasn't ejected properly. That's normal, so ignore it.

Don't swap the left and right files: each half only works with its own firmware.

## 4. Reconnect

1. Plug the dongle into the computer. The computer sees it as a USB keyboard, so you don't need to pair it over Bluetooth.
2. Turn both halves on near the dongle. They pair with it on their own within a few seconds, and their battery level appears in the top-left corner of the dongle's OLED.
3. If a half doesn't connect, flash `settings_reset.uf2` and then its firmware again on **all three** boards. Pairing data is stored on both ends, so resetting only one board isn't enough.

## Flashing from the command line (optional)

On Linux, the `NICENANO` drive mounts like any USB drive, so you can copy the file from a terminal. Change the mount path to match your system:

```sh
cp firmware/eyeslash_corne_peripheral_left.uf2 /run/media/$USER/NICENANO/
```

On macOS the drive is at `/Volumes/NICENANO/`, and on Windows it gets its own drive letter.

---
# Dongle display

| Where | Shows |
| --- | --- |
| Top left | Only when the keyboard isn't typing over USB: `BT1`, `BT2`, … for the Bluetooth profile, with `?` while that profile isn't connected, or `USB?` while the computer isn't ready |
| Center | Clock in Eastern time (12-hour, AM/PM), with an icon for the current conditions and the temperature in Ashburn, VA below it |
| Bottom left | Icon for the active layer: Base, Nav, Symbol, Fn, Mouse, App, Lock, Click. A layer renamed in DYA Studio shows its name instead |
| Bottom right | Battery bar for the average of the two halves (a half that isn't connected is left out). Below 10% the bar turns into `!`: time to charge |

The screen turns off after 15 minutes without typing and comes back on the next key press.

The dongle has no clock or internet of its own, so the computer it's plugged into sends it the time and weather over a second USB HID interface. Once set, the clock keeps running on the dongle. The clock shows `--:--` until the first sync, and the weather disappears if it hasn't been updated for 2 hours.

To send them on Linux, run `host/dongle-sync.py` (Python 3, standard library only). It finds the dongle, sends the time every minute and fetches the weather from [Open-Meteo](https://open-meteo.com/) every 15 minutes. It needs no API key.

```sh
# Let your user write to the dongle without root
sudo install -Dm644 host/70-corne-dongle.rules /etc/udev/rules.d/70-corne-dongle.rules
# Run it in the background at login
install -Dm755 host/dongle-sync.py ~/.local/bin/dongle-sync
install -Dm644 host/dongle-sync.service ~/.config/systemd/user/dongle-sync.service
systemctl --user enable --now dongle-sync
```

Unplug and replug the dongle after installing the udev rule. For another place or °C, edit `ExecStart` in the service, for example `dongle-sync --latitude 51.5 --longitude -0.13 --timezone Europe/London --celsius`.

---
# Contact

For the 3D-printing model files, or if the keyboard has any problem or fault, contact 380465425@qq.com

# Corne Keymap

<img src="keymap-drawer/eyeslash_corne.svg" >
