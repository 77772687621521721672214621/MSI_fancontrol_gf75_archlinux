#!/usr/bin/env bash
set -euo pipefail

if [[ $EUID -ne 0 ]]; then
    echo "Запустите с sudo: sudo ./install.sh"
    exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

echo "1. Сборка msifan-daemon и msifan-gui..."
if [[ -n "${SUDO_USER:-}" ]]; then
    sudo -u "$SUDO_USER" make -j"$(nproc)"
else
    make -j"$(nproc)"
fi

build/msifan-daemon --check-model
getent group msifan >/dev/null || groupadd --system msifan
if [[ -n "${SUDO_USER:-}" && "$SUDO_USER" != root ]]; then
    usermod -aG msifan "$SUDO_USER"
fi

echo "2. Установка бинарников в /usr/local/bin..."
install -Dm755 build/msifan-daemon /usr/local/bin/msifan-daemon
install -Dm755 build/msifan-gui /usr/local/bin/msifan-gui
install -Dm755 msifan-setup /usr/local/bin/msifan-setup

echo "3. Настройка модуля ядра ec_sys (write_support=1)..."
install -d /etc/modprobe.d /etc/modules-load.d /etc/msifan
echo "options ec_sys write_support=1" > /etc/modprobe.d/msifan-ec_sys.conf
echo "ec_sys" > /etc/modules-load.d/msifan-ec_sys.conf
modprobe -r ec_sys 2>/dev/null || true
modprobe ec_sys write_support=1

echo "4. Установка и запуск systemd-сервиса..."
install -Dm644 systemd/msifan-daemon.service /etc/systemd/system/msifan-daemon.service
systemctl daemon-reload
systemctl enable msifan-daemon.service
systemctl restart msifan-daemon.service

echo "5. Установка ярлыка приложения и автозапуска трея..."
install -Dm644 msifan-gui.desktop /usr/local/share/applications/msifan-gui.desktop
install -d /etc/xdg/autostart
cat > /etc/xdg/autostart/msifan-tray.desktop << 'EOF'
[Desktop Entry]
Type=Application
Name=MSI Fan Control (Tray)
Comment=Animated fan tray icon and desktop widget
Exec=/usr/local/bin/msifan-gui --widget
Icon=sensors-fan-symbolic
Terminal=false
X-KDE-autostart-after=panel
EOF

echo "Выйдите из сеанса и войдите снова для применения прав группы msifan."
echo "Откройте 'MSI Fan Control' в меню приложений или выполните: msifan-gui"
