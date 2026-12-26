# MK170

Native Linux (C++ / Qt Quick) configurator for the **Evision MK170 RGB Keyboard** (`320f:505b`), built from the vendor HID protocol reverse-engineered out of `MK170_driver.exe`.

Follows the Omarchy theme (light and dark), Hyprland corner rounding, and Omarchy desktop language live (`en`, `uk`, `da`).

## Features

- **3 onboard profiles** with local preset persistence (`~/.config/mk170/profiles.json`, atomic save via `QSaveFile`)
- **Lighting effects**: all 20 modes (Off, Wave, Cloud, Vortex, Spectrum, Breathing, Static, Trail, Ripple, Laser, Stars, Fireworks, Roll, Wave Bar, Supernova, Rain, Scan, Saturation, Speed, Custom), brightness (0–4), speed (0–4), rainbow toggle, RGB swatches
- **Per-Key RGB**: interactive 97-key MK170 physical layout with click/drag painting, 3 custom slots (`C1`–`C3`), fill/clear actions
- **Key remapping**: remap any of the 97 keys to letters, digits, function keys, modifiers, navigation, numpad, symbols, control, media keys, or disabled; reset single key or all keys
- **System settings**: USB polling rate (1000 / 500 / 250 / 125 Hz), N-Key Rollover (NKRO vs 6KRO), Windows/Super key lock, WASD ↔ Arrow swap
- **CLI mode**: headless control for scripts and diagnostics

## Keyboard shortcuts

| Key | Action |
|-----|--------|
| `1` – `4` | Switch tabs (Lighting, Per-Key RGB, Key Remap, System) |
| `Ctrl+S` | Apply settings to keyboard (or save locally when offline) |
| `R` | Reconnect keyboard |
| `?` / `F1` | Show shortcuts |
| `Q` | Quit (prompts if there are unsaved changes) |
| `Escape` | Close popup or dialog |

## USB permissions (udev)

Add this rule so non-root users can talk to the vendor HID interface (`320f:505b`, Usage Page `0xFF1C`, Usage `0x92`, Report ID `0x04`):

```bash
echo 'KERNEL=="hidraw*", ATTRS{idVendor}=="320f", ATTRS{idProduct}=="505b", MODE="0660", TAG+="uaccess"' \
  | sudo tee /etc/udev/rules.d/70-evision-mk170.rules \
  && sudo udevadm control --reload-rules \
  && sudo udevadm trigger --action=change --subsystem-match=hidraw
```

## CLI

```bash
mk170 status --json
mk170 light --mode 6 --brightness 4 --color "#00b4ff"
mk170 polling 1000
mk170 udev-rule
```

## Build & test

```bash
./bin/build
./bin/test
cmake --install build --prefix ~/.local
```

## Protocol summary (reverse-engineered from `MK170_driver.exe`)

- 64-byte vendor HID report on `hidraw` (Report ID `0x04`, Usage Page `0xFF1C`, Usage `0x92`)
- `[0]=0x04`, `[1..2]=uint16_le(sum(buf[3..63]))`, `[3]=cmd`, `[4]=len` (max `56`), `[5..6]=addr_le`, `[7]=param`, `[8..63]=payload`
- Commands: `0x01` begin session, `0x02` end session, `0x05` read config, `0x06` write config, `0x07` read keymap (512 B), `0x1b` write keymap (512 B), `0x09` write custom per-key RGB (378 B = 126 × RGB), `0x1a` read device info (6 B)
