# MK170

Native Linux desktop configurator (C++17 / Qt Quick / CMake) for the **Evision MK170 RGB Keyboard** (`320f:505b`), built from the vendor HID protocol reverse-engineered out of the official Windows driver (`MK170_driver.exe`).

Designed for [Omarchy](https://omarchy.org/) — follows the Omarchy theme (light and dark), Hyprland corner rounding, and desktop language live (`en`, `uk`, `da`) — and builds cleanly on other Linux distributions as well.

## Features

- **3 independent software profiles** with atomic local persistence (`~/.config/mk170/profiles.json` via `QSaveFile`), applied to onboard active slot `0` on save.
- **20 lighting modes** with live animated preview: Off, Wave, Cloud, Vortex, Spectrum, Breathing, Static, Trail, Ripple, Laser, Stars, Fireworks, Roll, Wave Bar, Supernova, Rain, Scan, Saturation, Speed, and Custom — plus brightness (`0–4`), speed (`0–4`), direction, rainbow mode, and RGB color swatches.
- **Per-Key RGB editor**: interactive 97-key MK170 physical layout with click/drag painting, 3 onboard custom slots (`C1`–`C3`), fill, and clear actions.
- **Key remapping**: remap any of the 97 keys to letters, digits, function keys, modifiers, navigation, numpad, symbols, control, media keys, or disabled; reset individual keys or the entire profile.
- **System settings**: USB polling rate (`1000` / `500` / `250` / `125 Hz`), N-Key Rollover (`NKRO` vs `6KRO`), Windows/Super key lock, and `WASD` ↔ Arrow swap.
- **Background companion & system tray**:
  - Minimal `org.kde.StatusNotifierItem` + `com.canonical.dbusmenu` tray icon (stays on `QGuiApplication`, no `QtWidgets`), with **Show/Hide**, **Test screensaver**, and **Quit**.
  - Launch minimized with `mk170 --tray`.
  - **Wayland idle screensaver**: automatically switches to a chosen profile after `1–60` min of inactivity and restores the working profile on any key/pointer input (via `ext-idle-notify-v1`).
- **Live RAM per-key animations (`cmd 0x12`, zero flash wear)**:
  - Presets including WASD/arrow pulse, wave/aurora/starlight effects, and a scrolling `3×5` pixel-text **marquee** with optional rainbow colors.
  - **Volume OSD** on digit keys `1`–`0` (keeps other keys at full brightness).
  - **Language layout flag OSD** on `F1`–`F3` (2-second OSD on layout change).
- **CLI mode** for headless control and scripting (`mk170 status --json`, `light`, `polling`, `udev-rule`).

## Support & Compatibility

| Feature | Omarchy (Arch + Hyprland) | Other Arch / Wayland | Other Linux (Fedora / Debian / Ubuntu) |
|---------|---------------------------|----------------------|----------------------------------------|
| GUI configurator, profiles, RGB, keymap, polling, NKRO | Supported | Supported | Supported |
| CLI (`mk170 status`, `light`, `polling`) | Supported | Supported | Supported |
| Live theme & language sync (`en`, `uk`, `da`) | Supported | Falls back to default dark palette / English | Falls back to default dark palette / English |
| Idle screensaver (`ext-idle-notify-v1`) | Supported | Requires compositor with `ext-idle-notify-v1` (Sway, Niri, KDE, etc.) | Requires compositor with `ext-idle-notify-v1` |
| System tray icon & menu (`StatusNotifierItem`) | Supported | Requires SNI host (Waybar, Quickshell, KDE, etc.) | Requires SNI host |
| Volume OSD (`1`–`0`) | Supported | Requires `pactl` + `wpctl` (PipeWire/WirePlumber) | Requires `pactl` + `wpctl` |
| Layout flag OSD (`F1`–`F3`) | Supported | Hyprland only (`hyprctl` + `.socket2.sock`) | Hyprland only |

> **Hardware requirement:** tested against **Evision MK170 (`320f:505b`, FW `2.0`)**. It will not match keyboards with a different USB protocol or matrix layout.

## Installation

### 1. Omarchy / Arch Linux

Install build and runtime dependencies:

```bash
sudo pacman -S --needed base-devel cmake pkgconf qt6-base qt6-declarative hidapi wayland wayland-protocols
```

Optional runtime tools for Volume OSD:

```bash
sudo pacman -S --needed libpulse wireplumber
```

Clone, build, test, and install to `~/.local`:

```bash
git clone https://github.com/R0STEFAN/mk170.git
cd mk170
./bin/build
./bin/test
cmake --install build --prefix ~/.local
```

This installs:
- `~/.local/bin/mk170`
- `~/.local/share/applications/mk170.desktop`
- `~/.local/share/icons/hicolor/scalable/apps/mk170.svg`
- `~/.local/share/licenses/mk170/LICENSE`

To install system-wide instead, replace `--prefix ~/.local` with `--prefix /usr` (run with `sudo`).

### 2. Fedora

```bash
sudo dnf install cmake gcc-c++ pkgconf-pkg-config qt6-qtbase-devel qt6-qtdeclarative-devel \
  hidapi-devel wayland-devel wayland-protocols-devel pipewire-utils wireplumber
git clone https://github.com/R0STEFAN/mk170.git
cd mk170
./bin/build
./bin/test
cmake --install build --prefix ~/.local
```

*(Package names may vary slightly across Fedora releases; `hidapi-hidraw.pc` and `/usr/share/wayland-protocols/staging/ext-idle-notify/ext-idle-notify-v1.xml` are required at build time.)*

### 3. Debian / Ubuntu

```bash
sudo apt install build-essential cmake pkg-config qt6-base-dev qt6-declarative-dev \
  qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-layouts \
  libhidapi-dev libwayland-dev wayland-protocols pulseaudio-utils wireplumber
git clone https://github.com/R0STEFAN/mk170.git
cd mk170
./bin/build
./bin/test
cmake --install build --prefix ~/.local
```

*(Requires Qt 6 and a `wayland-protocols` package recent enough to include `staging/ext-idle-notify/ext-idle-notify-v1.xml`.)*

### 4. USB permissions (udev) — required on all distros

Add this rule so your regular user can access the vendor HID interface (`320f:505b`, Usage Page `0xFF1C`, Usage `0x92`, Report ID `0x04`):

```bash
echo 'KERNEL=="hidraw*", ATTRS{idVendor}=="320f", ATTRS{idProduct}=="505b", MODE="0660", TAG+="uaccess"' \
  | sudo tee /etc/udev/rules.d/70-evision-mk170.rules \
  && sudo udevadm control --reload-rules \
  && sudo udevadm trigger --action=change --subsystem-match=hidraw
```

> The `70-` prefix is important on systemd/Arch systems so `TAG+="uaccess"` runs **before** `/usr/lib/udev/rules.d/73-seat-late.rules`.

### 5. Autostart in the tray (optional)

- **Omarchy (Hyprland Lua config):** add to `~/.config/hypr/autostart.lua`:
  ```lua
  o.launch_on_start(os.getenv("HOME") .. "/.local/bin/mk170 --tray")
  ```
- **Standard Hyprland (`hyprland.conf`):**
  ```ini
  exec-once = ~/.local/bin/mk170 --tray
  ```
- **XDG desktops (KDE, GNOME, etc.):** enable the **Start in tray** switch in the **System** tab, which writes `~/.config/autostart/mk170.desktop` with `Exec=".../mk170" --tray`.

## Keyboard Shortcuts

| Key | Action |
|-----|--------|
| `1` – `4` | Switch tabs (Lighting, Per-Key RGB, Key Remap, System) |
| `Ctrl+S` | Apply settings to keyboard (or save locally when offline) |
| `R` | Reconnect keyboard |
| `?` / `F1` | Show shortcuts |
| `Q` | Quit (prompts if there are unsaved changes) |
| `Ctrl+Q` | Quit immediately |
| `Escape` | Close popup or dialog |

## CLI Usage

```bash
mk170                      # Launch GUI
mk170 --tray               # Launch hidden in the system tray
mk170 status --json        # Connection status, firmware version, and active config
mk170 light --mode 6 --brightness 4 --color "#00b4ff"
mk170 light --mode 1 --speed 2 --rainbow 1
mk170 polling 1000         # 1000, 500, 250, or 125 Hz
mk170 udev-rule            # Print the udev rule
```

## Protocol Summary (verified on live MK170 FW 2.0)

- Vendor HID interface on `hidraw`: Usage Page `0xFF1C`, Usage `0x92`, Report ID `0x04`, 64-byte packets.
- Framing: `[0]=0x04`, `[1..2]=LE16(sum(buf[3..63]))`, `[3]=cmd`, `[4]=len` (max `56`), `[5..6]=addr_le`, `[7]=param`, `[8..63]=payload`; response status at `resp[7]` (`0x00` = OK).
- Verified commands:
  - `0x01` / `0x02` — Begin / End session
  - `0x03` — Read info block (starts with `0xAA 0x55`, firmware version at `[8].[9]`)
  - `0x05` / `0x06` — Read / Write profile config (`34` B, stride `0x40`; active onboard slot is `0x00`)
  - `0x07` / `0x1b` — Read / Write keymap (`128 × 3` B big-endian = `384` B)
  - `0x0a` / `0x09` — Read / Write custom per-key RGB (`128 × [R, G, B]` = `384` B, groups at `group << 9`)
  - `0x12` — Live RAM RGB streaming (`384` B, no Begin/End, zero flash wear)

> **Known firmware behavior (FW 2.0):** `MK170_driver.exe` has no explicit "exit live RGB" opcode. On FW `2.0`, exiting `cmd 0x12` live RAM streaming triggers a brief full-keyboard hardware blink when the firmware watchdog returns to flash mode.

## License

MIT — see [LICENSE](LICENSE).
