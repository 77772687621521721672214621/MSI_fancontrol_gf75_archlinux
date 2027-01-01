# msifan

[English version](README.md)

Лёгкое управление кулерами и графический интерфейс на Qt6 для ноутбуков **MSI GF75 Thin** (`MS-17F4`, контроллер EC G1/G1_1) под Linux (проверено на Arch Linux + KDE Plasma 6 Wayland).

## Состав проекта

- **`msifan-daemon`** — фоновый `systemd`-сервис на C++17 без зависимости от Qt (~4 MB RAM, 0% CPU в простое). Работает с регистрами EC через модуль ядра `ec_sys` (`/sys/kernel/debug/ec/ec0/io`), применяет кривую при загрузке системы и восстанавливает режим после выхода из сна.
- **`msifan-gui`** — нативное приложение на Qt6 Widgets, общается с демоном через сокет `/run/msifan.sock`:
  - Интерактивный редактор 7-точечной кривой для CPU и GPU с отображением текущей температуры на графике.
  - Пресеты (`Quiet`, `Balanced`, `Performance`) и режимы EC (`Custom Curve`, `Auto`, `Silent`, `Basic`).
  - Анимированная иконка в трее (вращается при `RPM > 0`, останавливается при `0 RPM`).
  - Полупрозрачный виджет рабочего стола с оборотами кулеров и температурами (`CPU`, `GPU`, `PCH`, `NVMe`, `Board`, `Wi-Fi`).

## Карта регистров EC (`MS-17F4` / `CONF_G1_1`)

| Регистр | Назначение |
| :--- | :--- |
| `0x68` | Температура CPU (C) |
| `0x6A..0x6F` | 6 порогов температуры CPU |
| `0x72..0x78` | 7 значений скорости кулера CPU (%) |
| `0x80` | Температура GPU (C) |
| `0x82..0x87` | 6 порогов температуры GPU |
| `0x8A..0x90` | 7 значений скорости кулера GPU (%) |
| `0xC8..0xC9` / `0xCC..0xCD` | Тахометр кулера CPU (`RPM = 480000 / raw`) |
| `0xCA..0xCB` | Тахометр кулера GPU (`RPM = 480000 / raw`) |
| `0xF4` | Режим кулеров (`0x0D` Auto, `0x1D` Silent, `0x4D` Basic, `0x8D` Advanced) |

> **Внимание:** Смещения регистров EC зависят от модели ноутбука. Перед запуском на других моделях MSI проверьте совместимость карты EC. При зависании EC выполните сброс (отключите питание и удерживайте кнопку включения 25-30 секунд).

## Зависимости

- `g++` (C++17), `make`, `pkg-config`
- `qt6-base` (`/usr/lib/qt6/moc`, `Qt6Widgets`)
- Модуль ядра `ec_sys`

Установка на Arch Linux:

```bash
sudo pacman -S base-devel qt6-base layer-shell-qt kwindowsystem
```

## Сборка и установка

```bash
git clone https://github.com/77772687621521721672214621/MSI_fancontrol_gf75_archlinux.git
cd MSI_fancontrol_gf75_archlinux
sudo ./install.sh
```

Скрипт `install.sh` выполняет:
1. Сборку `build/msifan-daemon` и `build/msifan-gui`.
2. Установку бинарников в `/usr/local/bin/`.
3. Настройку автозагрузки `ec_sys` с параметром `write_support=1` (`/etc/modprobe.d/msifan-ec_sys.conf`, `/etc/modules-load.d/msifan-ec_sys.conf`).
4. Установку и запуск сервиса `msifan-daemon.service`.
5. Установку ярлыка `/usr/local/share/applications/msifan-gui.desktop` и автозапуска трея `/etc/xdg/autostart/msifan-tray.desktop`.

## Использование

- Открыть редактор кривой: `msifan-gui`
- Запуск только в трее: `msifan-gui --tray`
- Запуск в трее с виджетом рабочего стола: `msifan-gui --widget`
- Безопасный тест демона без записи в EC: `./build/msifan-daemon --dry-run`
- Файл конфигурации: `/etc/msifan/config.ini`

## Закрепление виджета на KDE Plasma Wayland

На Wayland окна не могут сами задавать экранные координаты. Чтобы закрепить виджет в правом верхнем углу экрана `1920x1080`, добавьте правило KWin в `~/.config/kwinrulesrc`:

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

Применить правила:

```bash
qdbus6 org.kde.KWin /KWin reconfigure
```

## Лицензия

MIT

## Лимиты на рабочем столе

Установите Codex CLI и/или Antigravity CLI. После установки приложения запустите `msifan-setup` без sudo. Для Codex выберите вход через ChatGPT. Авторизацией управляет каждый CLI. Мастер создаёт только ссылки на программы в `~/.local/share/msifan/bin`. Если CLI установлен вместе с редактором, укажите полный путь к программе по запросу. Не вставляйте ключи в поле пути.

Запустите `msifan-gui --widget`. Кольца показывают остаток лимитов Antigravity и Codex по подписке ChatGPT. Ограничения сообщений в обычном чате сюда не входят. Виджет обновляет данные каждые 90 секунд, пока виден. Для ручного обновления нажмите правой кнопкой и выберите **Refresh limits**. Для поддержки «Показать рабочий стол» на KDE Wayland установите LayerShellQt и KWindowSystem перед сборкой.
