# Eyelash Corne dongle firmware

[ZMK](https://zmk.dev/) firmware for the **Eyelash Corne**, a wireless split keyboard, set up so the two halves connect to a USB **dongle** with an OLED status screen. Keys can be remapped at any time in [DYA Studio](https://studio.dya.cormoran.works/) without rebuilding.

The [clock and weather sync](#clock-and-weather) installs with one line on Linux and macOS:

```sh
curl -fsSL https://raw.githubusercontent.com/prdlk/zmk-corne-dongle/main/install.sh | sh
```

> Options go after `sh -s --`, for example `| sh -s -- --celsius`. On Windows, download `dongle-sync.py` from the [dongle-sync release](https://github.com/prdlk/zmk-corne-dongle/releases/tag/dongle-sync-v2026.12.18) and run `py dongle-sync.py --install`.

## Keymap

![Keymap](keymap-drawer/eyeslash_corne.svg)

Highlighted keys are the ones held to reach that layer. Colored outlines on Nav, Symbol and Fn show each key group's [layer lighting](#layer-lighting) color. The encoder isn't drawn; see [Firmware](#firmware) for what it does on each layer.

## Contents

- [Hardware](#hardware)
- [Firmware](#firmware)
- [Installing the firmware](#installing-the-firmware)
- [Dongle display](#dongle-display)
- [Security key (FIDO2)](#security-key-fido2)
- [Customizing](#customizing)
- [Building locally](#building-locally)
- [Repository layout](#repository-layout)
- [Changelog](#changelog)
- [Support](#support)
- [Credits and license](#credits-and-license)

## Hardware

The keyboard is made of three boards, each a nice!nano (nRF52840). The computer only ever talks to the dongle; the dongle collects key presses from the halves over Bluetooth.

```mermaid
flowchart LR
  L["Left half"] -- Bluetooth --> D["Dongle + OLED"]
  R["Right half"] -- Bluetooth --> D
  D -- "USB keyboard" --> PC["Computer"]
  PC -- "clock and weather (optional)" --> D
```

### Halves

| | Left half | Right half |
| --- | --- | --- |
| Keys | 6 × 3 grid and 3 thumb keys, plus an extra inner key (Space on the base layer) | 6 × 3 grid and 3 thumb keys |
| Extra input | Rotary encoder (EC11) | 5-way navigation switch (arrows and Enter) |
| Display | nice!view | nice!view |
| Lighting | 7 RGB underglow LEDs (WS2812), one under each column, and a single-color white LED per key (backlight, one shared brightness) | Same |
| Power | Battery with power switch; charges over USB | Same |

Both halves share the same 5 × 7 key matrix wiring (`col2row` diodes); the right half's columns are offset in the firmware so one keymap covers both. The underglow LEDs sit behind a switched power rail that the firmware turns off along with them.

### Dongle

| Part | Detail |
| --- | --- |
| Controller | nice!nano (nRF52840), plugged into the computer by USB |
| Display | 128 × 64 SH1106 OLED on I²C (address `0x3C`, SDA `P0.17`, SCL `P0.20`) |
| Connections | Both halves over Bluetooth; the computer over USB. Can also act as a Bluetooth keyboard for other computers (profiles `BT1`, `BT2`, …) |

## Firmware

| | |
| --- | --- |
| ZMK | [`cormoran/zmk`](https://github.com/cormoran/zmk) `main+dya`, the ZMK 4.1 fork behind DYA Studio |
| Zephyr | `cormoran/zephyr` `v4.1.0+zmk-fixes+nrf-half-duplex-uart` |
| Remapping | DYA Studio and ZMK Studio, over the dongle's USB connection. Locked until you unlock it on the keyboard: hold Symbol (left middle thumb) and Fn (right middle thumb), then press the left home row's outer key |
| Security key | The dongle is also a FIDO2/U2F security key; see [Security key (FIDO2)](#security-key-fido2) |
| DYA Studio modules | Runtime combos, macros, tap dances, sensor rotation (encoder), input processors, BLE management and custom settings |

Each board runs its own build, defined in `build.yaml`:

| Firmware file | Board | Shields |
| --- | --- | --- |
| `eyeslash_corne_central_dongle_oled.uf2` | Dongle | `eyeslash_corne_central_dongle dongle_display` |
| `eyeslash_corne_peripheral_left.uf2` | Left half | `eyeslash_corne_peripheral_left nice_view` |
| `eyeslash_corne_peripheral_right.uf2` | Right half | `eyeslash_corne_peripheral_right nice_view` |
| `settings_reset.uf2` | Any | `settings_reset`: erases pairing and saved settings |

The dongle holds the keymap, so key changes only ever need the dongle reflashed (or no reflash at all with DYA Studio). The halves only scan keys and drive their own LEDs and screen.

Defaults worth knowing:

- **Layers:** Base, Nav, Symbol, Fn, Mouse, App, Lock, Click.
- **Encoder:** scrolls vertically on Base, horizontally on Nav, and changes volume on the other layers.
- **Lighting:** backlight on at full brightness; underglow off at start, and turned off when idle or while running on battery. Holding Nav, Symbol or Fn colors the underglow by layer; see [Layer lighting](#layer-lighting).
- **Sleep:** a half on battery goes to deep sleep after 1 hour without typing; press a key on it to wake it. Boards on USB power never sleep. The dongle's OLED turns off after 15 minutes.

### Layer lighting

While Nav, Symbol or Fn is the highest active layer, the underglow on both halves switches to that layer's colors, on battery too. Base and the other layers bring back the normal underglow (or darkness, if it's off). Each group of keys has its own color, and no two layers share one:

| Layer | Group | Color |
| --- | --- | --- |
| Nav | Numbers `1`–`0` | Blue `#0040ff` |
| Nav | Symbols `` ` `` `:` `=` `[` `]` | Orange `#ff6000` |
| Symbol | Shifted numbers `~ ! @ # $ % ^ & * ( )` | Magenta `#ff00b4` |
| Symbol | Operators and brackets `: { - = [ ] \ _ + { } \|` | Yellow `#ffc800` |
| Fn | `F1`–`F12` | Green `#00ff30` |
| Fn | RGB controls | Violet `#8c00ff` |

Each half has only 7 RGB LEDs, one under each column (LED 0 at the thumb cluster and inner column, LED 6 at the outer column), and each lights its whole column. So the colors go by column, not by row: a column takes the color of its top-row key's group, and the inner LED shows the inner bottom keys' group (`:` `=` or `[` `]` on Nav, operators on Symbol, RGB controls on the left half on Fn). The outer column on the right half stays dark. The keys under each LED are a smooth glow, not a sharp outline; the [keymap image](#keymap) shows exactly which keys belong to each group. The per-key LEDs on top are single-color white and stay on the backlight.

- **How it works:** the dongle holds the keymap, so on every layer change it sends the active layer to both halves (a split relay event, `lighting/layer_lighting.c`). On each half, a `zmk,layer-lighting` node sits in front of the WS2812 strip, shows the layer's colors, and otherwise passes the normal underglow through. The colors per LED are in `eyeslash_corne_peripheral_left.overlay` and `_right.overlay`, the color values in `eyeslash_corne-layer_lighting.dtsi`; `CONFIG_CORNE_LAYER_LIGHTING_BRIGHTNESS` (default 50%) scales them.
- **While a layer is lit,** the RGB keys on Fn still change the normal underglow, which shows once you let go of Fn.
- **A half that goes idle** (no key pressed on it for 30 seconds) turns its layer colors off until its next key press. A half that loses its connection to the dongle drops back to the normal underglow.

## Installing the firmware

The firmware files' names in this repo use `eyeslash_corne`; they are for the Eyelash Corne.

> [!IMPORTANT]
> All three boards must run firmware from the same build. Older firmware can't talk to the ZMK 4.1 split protocol, so if you only flash some of the boards, the halves won't connect to the dongle.

### 1. Download the firmware

**From Releases (easiest).** Open the [latest release](https://github.com/prdlk/zmk-corne-dongle/releases/latest) and download the four `.uf2` files, or `eyeslash_corne_firmware.zip`, which holds all of them. You don't need a GitHub account. `SHA256SUMS.txt` lists each file's checksum.

**From a GitHub Actions build.** GitHub Actions builds the firmware (`.github/workflows/build.yml`) on every push to this repo, or when you start the workflow by hand. Use this to get a build newer than the latest release.

1. Open the [Actions tab](https://github.com/prdlk/zmk-corne-dongle/actions/workflows/build.yml) → **Build ZMK firmware**.
2. Open the latest run with a green check. To build a new one, click **Run workflow** and wait for it to finish.
3. Under **Artifacts**, download **`firmware`** (you must be signed in to GitHub) and unzip it.

**From the terminal** (needs the [GitHub CLI](https://cli.github.com/)):

```sh
gh run download -R prdlk/zmk-corne-dongle -n firmware -D firmware
```

### 2. Put a board into bootloader mode

1. Connect the board to the computer with a USB cable that carries data (some cables only charge). Turn the half's power switch on.
2. **Double-press the reset button** quickly. If the board has no reset button, short the `RST` and `GND` pads twice with tweezers.
3. A USB drive named **`NICENANO`** appears. Wait for it before you copy anything.

### 3. Flash all three boards

Do these steps for each board, one at a time:

1. Enter bootloader mode and copy **`settings_reset.uf2`** onto the `NICENANO` drive. The drive disconnects when the copy finishes. This clears the old pairing data.
2. Enter bootloader mode again and copy the board's own firmware:
   - Dongle → `eyeslash_corne_central_dongle_oled.uf2`
   - Left half → `eyeslash_corne_peripheral_left.uf2`
   - Right half → `eyeslash_corne_peripheral_right.uf2`

When the copy finishes, the board reboots and the drive disappears. macOS may warn that the disk wasn't ejected properly; that's normal. Don't swap the left and right files: each half only works with its own firmware.

On Linux the drive mounts like any USB drive, so you can also copy from a terminal (change the mount path to match your system). On macOS it's at `/Volumes/NICENANO/`; on Windows it gets its own drive letter.

```sh
cp firmware/eyeslash_corne_peripheral_left.uf2 /run/media/$USER/NICENANO/
```

### 4. Reconnect

1. Plug the dongle into the computer. The computer sees it as a USB keyboard, so you don't need to pair it over Bluetooth.
2. Turn both halves on near the dongle. They pair with it on their own within a few seconds, and the battery bar appears in the bottom-right corner of the dongle's OLED.
3. If a half doesn't connect, flash `settings_reset.uf2` and then its firmware again on **all three** boards. Pairing data is stored on both ends, so resetting only one board isn't enough.

## Dongle display

| Where | Shows |
| --- | --- |
| Top left | Only when the keyboard isn't typing over USB: `BT1`, `BT2`, … for the Bluetooth profile, with `?` while that profile isn't connected, or `USB?` while the computer isn't ready |
| Center | Clock in Eastern time (12-hour, AM/PM), with an icon for the current conditions and the temperature in Ashburn, VA below it |
| Bottom left | Icon for the active layer: Base, Nav, Symbol, Fn, Mouse, App, Lock, Click. A layer renamed in DYA Studio shows its name instead |
| Bottom right | Battery bar for the average of the two halves (a half that isn't connected is left out). Below 10% the bar turns into `!`: time to charge |

The screen turns off after 15 minutes without typing and comes back on the next key press.

### Clock and weather

The dongle can't get the time or the weather by itself: the nice!nano has Bluetooth but no internet connection, and USB doesn't give a device the time. So the computer it's plugged into sends both over a second USB HID interface. Once set, the clock keeps running on the dongle. The clock shows `--:--` until the first sync, and the weather disappears if it hasn't been updated for 2 hours.

`host/dongle-sync.py` does the sending on Linux, macOS and Windows. It needs Python 3.9 or newer, finds the dongle on its own, sends the time every minute and fetches the weather from [Open-Meteo](https://open-meteo.com/) every 15 minutes. It needs no API key. The quickest way to set it up on Linux and macOS is the one-line installer above, which downloads the script, adds the Linux udev rule and runs `--install`. To do it by hand from a clone of this repo, run it once with `--install` and it starts in the background at every login:

```sh
# Linux only: let your user write to the dongle without root, then unplug and replug it
sudo install -Dm644 host/70-corne-dongle.rules /etc/udev/rules.d/70-corne-dongle.rules

# Linux and macOS
python3 host/dongle-sync.py --install
# Windows (PowerShell or Command Prompt)
py host\dongle-sync.py --install
```

| | Runs as | Logs |
| --- | --- | --- |
| Linux | systemd user service `dongle-sync` | `journalctl --user -u dongle-sync` |
| macOS | launchd agent `com.prdlk.dongle-sync` | `~/Library/Logs/dongle-sync.log` |
| Windows | `dongle-sync` in the current user's Run key: starts at sign-in, with no window | none |

- **Where it goes:** `--install` copies the script to `~/.local/share/dongle-sync` (Linux), `~/Library/Application Support/dongle-sync` (macOS) or `%LOCALAPPDATA%\dongle-sync` (Windows), so the repo can be deleted afterwards. macOS and Windows talk to the dongle through the [hidapi](https://pypi.org/project/hidapi/) package, which `--install` downloads into a virtualenv in that folder (with `tzdata` on Windows); Linux needs nothing beyond Python.
- **Getting Python:** on macOS, `python3` comes with the Xcode Command Line Tools (`xcode-select --install`) or Homebrew; on Windows, the [python.org](https://www.python.org/downloads/windows/) installer provides `py`.
- **Another place, time zone or °C:** pass the options along with `--install`, for example `--install --latitude 51.5 --longitude -0.13 --timezone Europe/London --celsius`. Running `--install` again replaces the previous setup.
- **Removing it:** `--uninstall` stops it and deletes what `--install` set up.
- **Testing:** `--once` sends the time and weather once in the foreground and exits; it exits with status 1 if no dongle was found. On macOS and Windows that needs `pip install hidapi` first (and `tzdata` on Windows).
- **Older Linux setup:** if you installed `~/.local/bin/dongle-sync` by hand from an earlier version of this README, `--install` replaces its service; delete `~/.local/bin/dongle-sync` afterwards.

## Security key (FIDO2)

The dongle is also a FIDO2/U2F security key (passkeys, WebAuthn, `ssh-keygen -t ed25519-sk` / `ecdsa-sk`), served by [canokey-core](https://github.com/canokeys/canokey-core)'s CTAP applet over a third USB HID interface. On Linux, browsers and libfido2 need the udev rule from [Clock and weather](#clock-and-weather) to reach it.

- **Approve a request:** when a site or `ssh` asks for the key, the OLED shows `FIDO2 APPROVE`, `L2 + JOYSTICK` and the site's domain. Hold Symbol (left middle thumb) and press the right half's joystick in. Without a pending request the gesture does nothing. A request not approved within 30 seconds fails.
- **Storage:** keys and credentials live in their own 96 KB flash area (0xD4000-0xEBFFF). No firmware image reaches it (the bootloader refuses anything past 0xAD000), and `settings_reset.uf2` and saved Studio changes don't touch it, so passkeys survive reflashing the dongle. The firmware sets the area up only when it is blank or holds something other than a credential store. If a store ever fails to load, the security key stays off and the credentials stay on flash; it is never wiped and recreated.
- **Limits:** this is not a secure element; someone holding the dongle with a debug probe can read its secrets. The attestation certificate is self-signed per dongle, so sites that only accept certified authenticators will refuse it. As on a CanoKey, any computer can reset the key (erasing all its credentials) within 10 seconds of the dongle powering up.

## Customizing

- **Remap without flashing:** connect the dongle by USB and open [DYA Studio](https://studio.dya.cormoran.works/). Chinese users can ask the seller for the Chinese installer. Changes are saved on the dongle.
- **Change the default keymap:** fork this repo, edit `config/eyeslash_corne.keymap`, push, and download the `firmware` artifact from **your fork's** Actions tab. Only the dongle needs reflashing.
- **Keymap image:** the `Draw Keymap` workflow redraws `keymap-drawer/eyeslash_corne.svg` with [keymap-drawer](https://github.com/caksoylar/keymap-drawer) whenever `config/` or `keymap_drawer.config.yaml` changes. Key labels are set in `keymap_drawer.config.yaml`. To redraw it yourself:

  ```sh
  keymap -c keymap_drawer.config.yaml parse -z config/eyeslash_corne.keymap > keymap-drawer/eyeslash_corne.yaml
  keymap -c keymap_drawer.config.yaml draw keymap-drawer/eyeslash_corne.yaml \
    -d config/boards/shields/eyeslash_corne/eyeslash_corne-layouts.dtsi > keymap-drawer/eyeslash_corne.svg
  ```

## Building locally

GitHub Actions is the supported build. To build on your own machine, use ZMK's Docker image and a west workspace kept outside this repo (the repo's `zephyr/` folder would clash with west's Zephyr checkout):

```sh
REPO=$PWD WS=~/zmk-corne-ws
mkdir -p "$WS/config" && cp config/west.yml "$WS/config/"
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$WS":/work -v "$REPO":/repo:ro -w /work zmkfirmware/zmk-build-arm:stable bash -c '
  [ -d .west ] || west init -l config
  west update && west zephyr-export
  west build -p -s zmk/app -d build/dongle -b nice_nano//zmk -S studio-rpc-usb-uart -- \
    -DZMK_CONFIG=/repo/config -DZMK_EXTRA_MODULES=/repo \
    -DSHIELD="eyeslash_corne_central_dongle dongle_display" \
    -DCONFIG_ZMK_STUDIO=y -DCONFIG_ZMK_STUDIO_LOCKING=y'
```

The first run downloads ZMK, Zephyr and the modules (a few minutes). The firmware lands in `$WS/build/dongle/zephyr/zmk.uf2`. For a half, use `-DSHIELD="eyeslash_corne_peripheral_left nice_view"` (or `_right`), a different `-d` folder, and drop the `-S` and `CONFIG_ZMK_STUDIO` options.

## Repository layout

- `build.yaml`: the four firmware builds
- `config/`
  - `west.yml`: ZMK, Zephyr and DYA Studio module versions
  - `eyeslash_corne.keymap`: default keymap
  - `eyeslash_corne.conf`: settings shared by all boards
  - `boards/shields/`
    - `eyeslash_corne/`: keyboard pin-out, physical layout and per-board settings
    - `dongle_display/`: the dongle's OLED status screen
- `fido/`: the dongle's FIDO2 security key, porting canokey-core to Zephyr (third-party sources come from `config/west.yml`)
- `lighting/`: [layer lighting](#layer-lighting)
- `dts/`: the `&fido_approve` behavior and the `zmk,layer-lighting` binding
- `host/`: clock and weather sync for the computer the dongle is plugged into (Linux, macOS, Windows), and the Linux udev rule
- `install.sh`: one-line installer for the clock and weather sync
- `keymap-drawer/`: generated keymap image
- `zephyr/module.yml`, `Kconfig`, `CMakeLists.txt`: make the repo a Zephyr module (`config/` boards, `dts/`, and the `fido/` and `lighting/` code)

## Changelog

- **2026/12/23**
  1. [Layer lighting](#layer-lighting): holding Nav, Symbol or Fn colors the underglow by key group, and the keymap image outlines each group in its color.
  2. **Flash all three boards**: the dongle sends the layer, and the halves light it.
- **2026/12/22**
  1. The FIDO2 security key is back on `main`, so flashing the dongle no longer turns it off. Passkeys made on the `feat/fido2` firmware come back once this firmware is on the dongle.
  2. The firmware never formats a credential store that won't load; see [Security key (FIDO2)](#security-key-fido2).
  3. Only the dongle needs reflashing: `eyeslash_corne_central_dongle_oled.uf2`.
- **2026/12/18**
  1. Clock and weather sync now runs on macOS and Windows too, and `dongle-sync.py --install` starts it at login on all three systems; see [Clock and weather](#clock-and-weather).
  2. Studio is locked; unlock it with Symbol + Fn + the left home row's outer key.
  3. The FIDO2 security key moved to the `feat/fido2` branch.
  4. The keymap image is redrawn to match the current keymap.
  5. Thumb modifiers: the left outer thumb (Space) holds Alt instead of Control, and the right End thumb holds Control instead of Alt, on every layer. The left inner thumb (Home) holds Command instead of Alt (balanced hold-tap, 180 ms).
  6. One-line installer for the clock and weather sync: `install.sh`, with its files in the [`dongle-sync-v2026.12.18`](https://github.com/prdlk/zmk-corne-dongle/releases/tag/dongle-sync-v2026.12.18) release.
  7. Only the dongle needs reflashing: `eyeslash_corne_central_dongle_oled.uf2`.
- **2026/12/16**
  1. New dongle screen: Eastern time clock with Ashburn, VA weather in the center, layer icon bottom left, average battery of the halves bottom right (`!` below 10%), Bluetooth status top left only when not on USB. The clock and weather come from the computer; see [Clock and weather](#clock-and-weather).
  2. The dongle's OLED now turns off after 15 minutes without typing.
  3. Only the dongle needs reflashing: `eyeslash_corne_central_dongle_oled.uf2`.
- **2026/11/29**
  1. Firmware upgraded to **ZMK 4.1** (`cormoran/zmk#main+dya` + Zephyr 4.1); the DYA Studio protocol is updated accordingly.
  2. **Flash all three boards together**, `settings_reset.uf2` first on each. The 4.1 split protocol is not compatible with the old 0.3 firmware, so a half-flashed keyboard will not connect.
  3. The nice!view on both halves now uses the built-in ZMK status screen instead of the third-party animated screen (that animation only supported the old ZMK). Layer, battery and connection status are unchanged.
  4. Keys, encoder, RGB effects, backlight and DYA Studio remapping are unchanged.
- **2026/6/22:** key remapping through [DYA Studio](https://studio.dya.cormoran.works/), which offers more than ZMK Studio.
- **2024/12/21:** ZMK Studio support (only the left half needed reflashing).
- **2024/10/24:** lower power use from a new power supply mode; fixed the RGB power supply switching off on its own.

## Support

For the 3D-printing model files, or if the keyboard has a problem or fault, contact 380465425@qq.com.

## Credits and license

- Keyboard shield definitions: Darryl deHaan (MIT), adapted by the [original Eyelash Corne firmware](https://github.com/a741725193/zmk-corne-dongle).
- Dongle display: based on [englmaxi/zmk-dongle-display](https://github.com/englmaxi/zmk-dongle-display) (MIT, see `config/boards/shields/dongle_display/LICENSE`).
- ZMK fork, Zephyr fork and DYA Studio modules: [cormoran](https://github.com/cormoran).
- Weather data: [Open-Meteo](https://open-meteo.com/).

There's no repository-wide license file; each source file carries its own license header.
