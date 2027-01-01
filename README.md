# MSI Fan Control for Linux

[Русский](README.ru.md) · [Download for Arch Linux](https://github.com/77772687621521721672214621/MSI_fancontrol_gf75_archlinux/releases/latest)

Set separate CPU and GPU fan curves on the MSI GF75 Thin. Switch profiles from the tray, watch temperatures and RPM, or leave cooling to the BIOS.

![CPU fan curve editor in demo mode](docs/profiles.png)

## Compatibility

Fan control and keyboard backlight control target the GF75 Thin with board **MS-17F4** and G1/G1_1 EC layout. Tested on the GF75 Thin 9SCSR. The daemon checks the product, vendor and board before accessing the embedded controller. It cannot verify the register layout of every firmware revision.

Other laptops open a read-only sensor list. Linux decides which temperatures and fan speeds are available under `/sys/class/hwmon`. Some laptops expose no RPM readings.

## Try it

On Arch Linux x86_64, download the package and SHA256SUMS from the same release. In the download directory run

```sh
sha256sum --check --ignore-missing SHA256SUMS
sudo pacman -U ./msifan-1.0.0-1-x86_64.pkg.tar.zst
msifan-gui --monitor
```

The package leaves the service disabled. Run `msifan-gui --demo` to try the editor with sample readings. Neither preview requires root or a running service.

## Enable control on a compatible GF75 Thin

Direct EC writes can interfere with firmware cooling. Verify the model and EC layout first. Only run one fan controller. Do not mix the Arch package and a manual installation.

```sh
msifan-daemon --check-model && sudo usermod -aG msifan "$USER"
```

Sign out and back in. Then run

```sh
sudo systemctl enable --now msifan-daemon.service
msifan-gui
```

The service loads `ec_sys` with write support. Members of the msifan group can change fan curves and keyboard settings. Settings are saved in `/etc/msifan/config.ini`.

Select a profile or drag the points on the CPU and GPU curves. **Apply & Save** writes the changes. **Discard** restores the active settings. Tray selections take effect immediately. To return control to the BIOS, apply **BIOS Auto** before disabling the service.

## Build from source

```sh
sudo pacman -S --needed base-devel qt6-base layer-shell-qt
make
make test
./build/msifan-gui --monitor
```

For manual installation on a compatible GF75 Thin, `sudo ./install.sh` installs under /usr/local, enables EC writes at boot, starts the service and sets up desktop autostart. Sign out and back in for group membership.

## Desktop widget

Run `msifan-gui --widget`. Right-click the widget to toggle **Show usage limits**. The optional Antigravity and Codex counters use your own CLI logins. Run `msifan-setup` without sudo to select the executables and sign in. Codex reports usage for your ChatGPT plan, not chat message caps.

## Request another model

[Open an issue](https://github.com/77772687621521721672214621/MSI_fancontrol_gf75_archlinux/issues/new) with your laptop model, board name and the sensor names visible in the monitor. Omit serial numbers and account details.

```sh
cat /sys/class/dmi/id/{product_name,board_name}
```

MIT license. Independent project, unaffiliated with MSI.
