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
# Contact

For the 3D-printing model files, or if the keyboard has any problem or fault, contact 380465425@qq.com

# Corne Keymap

<img src="keymap-drawer/eyeslash_corne.svg" >
