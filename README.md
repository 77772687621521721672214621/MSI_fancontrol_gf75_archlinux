# msifan

[Русская версия](README.ru.md)

Lightweight fan control daemon and Qt6 GUI for **MSI GF75 Thin** laptops (`MS-17F4`, G1/G1_1 Embedded Controller) running Linux.

## Components

- **`msifan-daemon`**: Standalone C++17 `systemd` service (~4 MB RSS, 0% idle CPU, no Qt dependency). Reads and writes EC registers via `ec_sys` (`/sys/kernel/debug/ec/ec0/io`), applies the configured fan curve at boot, and re-applies it if the EC mode resets after suspend.
- **`msifan-gui`**: Native Qt6 Widgets application communicating with the daemon over `/run/msifan.sock`:
  - Interactive 7-point fan curve editor for CPU and GPU with live temperature indicator.
  - Presets (`Quiet`, `Balanced`, `Performance`) and EC modes (`Custom Curve`, `Auto`, `Silent`, `Basic`).
  - Animated system tray icon (spins when `RPM > 0`, stops at `0 RPM`).
  - Translucent desktop widget displaying fan speeds and hardware temperatures (`CPU`, `GPU`, `PCH`, `NVMe`, `Board`, `Wi-Fi`).

## EC Register Map (`MS-17F4` / `CONF_G1_1`)

| Register | Description |
| :--- | :--- |
| `0x68` | CPU temperature (C) |
| `0x6A..0x6F` | CPU temperature thresholds (6 points) |
| `0x72..0x78` | CPU fan speeds (7 points, %) |
| `0x80` | GPU temperature (C) |
| `0x82..0x87` | GPU temperature thresholds (6 points) |
| `0x8A..0x90` | GPU fan speeds (7 points, %) |
| `0xC8..0xC9` / `0xCC..0xCD` | CPU fan tachometer (`RPM = 480000 / raw`) |
| `0xCA..0xCB` | GPU fan tachometer (`RPM = 480000 / raw`) |
| `0xF4` | Fan mode (`0x0D` Auto, `0x1D` Silent, `0x4D` Basic, `0x8D` Advanced) |

> **Warning:** Direct EC writes are model-specific. Verify your EC register layout before running on other MSI models. If the EC stops responding, perform an EC reset (unplug AC and hold the power button for 25-30 seconds).

## Dependencies

- `g++` (C++17), `make`, `pkg-config`
- `qt6-base` (`/usr/lib/qt6/moc`, `Qt6Widgets`)
- `ec_sys` kernel module

On Arch Linux:

```bash
sudo pacman -S base-devel qt6-base layer-shell-qt kwindowsystem
```

## Build and Install

```bash
git clone https://github.com/77772687621521721672214621/MSI_fancontrol_gf75_archlinux.git
cd MSI_fancontrol_gf75_archlinux
sudo ./install.sh
```

`install.sh` performs the following steps:
1. Builds `build/msifan-daemon` and `build/msifan-gui`.
2. Installs binaries to `/usr/local/bin/`.
3. Enables `ec_sys` with `write_support=1` (`/etc/modprobe.d/msifan-ec_sys.conf`, `/etc/modules-load.d/msifan-ec_sys.conf`).
4. Installs and starts `msifan-daemon.service`.
5. Installs `/usr/local/share/applications/msifan-gui.desktop` and `/etc/xdg/autostart/msifan-tray.desktop`.

## Usage

- Open the curve editor: `msifan-gui`
- Start minimized to tray: `msifan-gui --tray`
- Start in tray with desktop widget: `msifan-gui --widget`
- Test daemon without hardware writes: `./build/msifan-daemon --dry-run`
- Configuration file: `/etc/msifan/config.ini`

## KDE Plasma Wayland Widget Placement

Wayland clients cannot position themselves globally. To pin the desktop widget to the top-right corner on a `1920x1080` display, add a KWin rule in `~/.config/kwinrulesrc`:

```ini
[1]
Description=MSI Fan Widget
below=true
belowrule=2
desktops=\0
desktopsrule=2
position=1652,16
positionrule=2
skippager=true
skippagerrule=2
skipswitcher=true
skipswitcherrule=2
skiptaskbar=true
skiptaskbarrule=2
title=MSI Fan Widget
titlematch=1
wmclass=msifan-gui
wmclassmatch=1

[General]
count=1
rules=1
```

Reload KWin rules with:

```bash
qdbus6 org.kde.KWin /KWin reconfigure
```

## License

MIT

## Desktop limits

Install Codex CLI and/or Antigravity CLI. After installation, run `msifan-setup` as your desktop user. Sign in with ChatGPT in Codex. Each CLI manages its own login. The setup tool only links executables under `~/.local/share/msifan/bin`. For an editor-bundled CLI, enter its full path when prompted. Never paste tokens into the path prompt.

Run `msifan-gui --widget`. Rings show remaining usage and reset times for Antigravity and Codex on your ChatGPT plan. General chat message caps are outside this view. The visible widget polls every 90 seconds. Right-click for **Refresh limits**. On KDE Wayland, build with LayerShellQt and KWindowSystem for Show Desktop support.
