# MSI GF75 Thin Fan Control (`msifan`)

Лёгкое нативное управление кулерами для ноутбуков **MSI GF75 Thin** (`MS-17F4`, G1/G1_1 Embedded Controller) под Linux (проверено на Arch Linux + KDE Plasma 6 Wayland).

Состоит из двух независимых частей:
1. **`msifan-daemon`** — минималистичный `systemd`-демон на чистом C++17 без Qt (~4 MB RAM, 0.0% CPU в простое). Применяет сохранённую кривую при загрузке системы и следит, чтобы режим EC не сбрасывался после сна.
2. **`msifan-gui`** — нативный интерфейс на **Qt6 Widgets**:
   - Интерактивный редактор 7-точечной кривой для **CPU** и **GPU** с живым индикатором текущей температуры.
   - Пресеты (`Quiet`, `Balanced`, `Performance`) и режимы EC (`Custom Curve`, `Auto`, `Silent`, `Basic`).
   - Анимированный значок в системном трее (крутится, когда кулеры работают, и останавливается при `0 RPM`).
   - Полупрозрачный **виджет на рабочий стол** с крутящимися иконками кулеров, оборотами (`RPM`) и температурами (`CPU`, `GPU`, `PCH`, `NVMe`, `Board`, `Wi-Fi`).

---

## Поддерживаемое железо и карта EC

Протестировано на **MSI GF75 Thin 9SCSR** (`MS-17F4`, `E17F4IMS.502`), семейство EC `CONF_G1_1` через модуль ядра `ec_sys` (`/sys/kernel/debug/ec/ec0/io`):

| Регистр EC | Назначение |
| :--- | :--- |
| `0x68` | Температура CPU (°C) |
| `0x6A..0x6F` | 6 порогов температуры CPU |
| `0x72..0x78` | 7 значений скорости кулера CPU (%) |
| `0x80` | Температура GPU (°C) |
| `0x82..0x87` | 6 порогов температуры GPU |
| `0x8A..0x90` | 7 значений скорости кулера GPU (%) |
| `0xC8..0xC9` / `0xCC..0xCD` | Тахометр CPU (`RPM = 480000 / raw`) |
| `0xCA..0xCB` | Тахометр GPU (`RPM = 480000 / raw`) |
| `0xF4` | Режим кулера (`0x0D` Auto, `0x1D` Silent, `0x4D` Basic, `0x8D` Advanced) |

> ⚠️ **Предупреждение:** Не используйте на других моделях ноутбуков без проверки карты регистров EC. В случае зависания EC выполните EC Reset (отключите зарядку и удерживайте кнопку питания 25–30 секунд или нажмите кнопку сброса на нижней крышке).

---

## Зависимости

- `g++` (C++17), `make`, `pkg-config`
- `qt6-base` (`/usr/lib/qt6/moc`, `Qt6Widgets`)
- Модуль ядра `ec_sys` (включён в стандартные ядра Arch Linux)

Установка зависимостей на Arch Linux:
```bash
sudo pacman -S base-devel qt6-base
```

---

## Сборка и установка

```bash
git clone <URL_РЕПОЗИТОРИЯ>
cd <ПАПКА_РЕПОЗИТОРИЯ>
sudo ./install.sh
```

Скрипт `install.sh` автоматически:
1. Соберёт `build/msifan-daemon` и `build/msifan-gui`.
2. Установит бинарники в `/usr/local/bin/`.
3. Настроит автозагрузку модуля `ec_sys` с `write_support=1` (`/etc/modprobe.d/msifan-ec_sys.conf`, `/etc/modules-load.d/msifan-ec_sys.conf`).
4. Установит и запустит `systemd`-сервис `msifan-daemon.service`.
5. Добавит ярлык в меню приложений (`/usr/local/share/applications/msifan-gui.desktop`) и автозапуск трея (`/etc/xdg/autostart/msifan-tray.desktop`).

### Использование
- Главное окно: `msifan-gui` (или **MSI Fan Control** в меню приложений).
- Запуск только в трее: `msifan-gui --tray`
- Запуск в трее + виджет рабочего стола: `msifan-gui --widget`
- Проверка демона в безопасном режиме без записи в EC: `./build/msifan-daemon --dry-run`
- Конфигурация сохраняется в `/etc/msifan/config.ini`.

---

## Закрепление виджета на KDE Plasma Wayland (опционально)

На Wayland приложения не могут сами задавать экранные координаты, поэтому для закрепления виджета в правом верхнем углу рабочего стола используйте правило окна KWin (`~/.config/kwinrulesrc` для `1920x1080`):

```ini
[1]
Description=MSI Fan Widget (Top-Right Desktop)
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

После сохранения перезагрузите правила: `qdbus6 org.kde.KWin /KWin reconfigure`.

---

## Дополнительно: андервольт и лимиты питания (Intel i7-9750H + GTX 1650 Ti)

На ноутбуках с **i7-9750H** заводские лимиты `PL1/PL2` часто задраны до 200 Вт, из-за чего процессор сильно греется даже с кастомной кривой кулеров.

1. **Андервольт CPU (`intel-undervolt`):**
   ```bash
   sudo pacman -S intel-undervolt
   ```
   В `/etc/intel-undervolt.conf`:
   ```ini
   enable yes
   undervolt 0 'CPU' -115
   undervolt 1 'GPU' -50
   undervolt 2 'CPU Cache' -115
   undervolt 3 'System Agent' -50
   power package 45 35
   ```
   Включить сервис:
   ```bash
   sudo intel-undervolt apply
   sudo systemctl enable --now intel-undervolt.service
   ```
   *(Если запись заблокирована в BIOS, на MSI откройте скрытое меню `Right Shift + Right Ctrl + Left Alt + F2` → `Advanced` → `Overclocking Performance Menu` → `Overclocking Feature: Enabled`.)*

2. **Тихий режим Turbo Boost на рабочем столе:**
   Переведите `energy_performance_preference` в `balance_power` (чтобы процессор не бустился до 4.5 GHz на фоновых задачах).

3. **Ограничение пиковой частоты NVIDIA GPU:**
   ```bash
   sudo nvidia-smi -lgc 300,1755
   ```
   Отсекает неэффективные пики напряжения на верхних частотах при сохранении ~95% производительности.
