#include "MainWindow.hpp"
#include "DesktopWidget.hpp"
#include "FanCurveWidget.hpp"
#include "FanIcon.hpp"
#include "MonitoringWidget.hpp"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>
#include <cstring>
#include <poll.h>
#include <sstream>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {
using msifan::FanCurve;
using msifan::FanMode;
const QStringList names{"BIOS Auto", "Quiet", "Balanced", "Performance", "Custom"};
const FanCurve presets[]{FanCurve::preset_quiet(), FanCurve::preset_balanced(), FanCurve::preset_performance()};

int profile(const msifan::FanConfig& cfg) {
    if (cfg.mode == FanMode::Auto) return 0;
    if (cfg.mode != FanMode::Advanced) return -1;
    for (int i = 0; i < 3; ++i) {
        auto matches = [i](const FanCurve& curve) {
            return curve.temps == presets[i].temps && curve.speeds == presets[i].speeds;
        };
        if (matches(cfg.cpu_curve) && matches(cfg.gpu_curve)) return i + 1;
    }
    return 4;
}
}

MainWindow::MainWindow(const QString& socket_path, bool force_widget, QWidget* parent, bool demo)
    : QMainWindow(parent), socket_path_(socket_path), demo_(demo) {
    setWindowTitle("MSI Fan Control — GF75 Thin");
    resize(890, 680);
    setStyleSheet(R"(
        QMainWindow { background: #101218; color: #e7ebf3; }
        QLabel, QCheckBox { color: #d7dce7; }
        QFrame#telemetry { background: #1c202b; border-radius: 9px; }
        QLabel#active { color: #ff6577; font-weight: bold; }
        QPushButton, QComboBox { color: #ebedf4; background: #272d3b; border: 1px solid #394154;
            padding: 7px 12px; border-radius: 6px; }
        QPushButton:hover, QComboBox:hover { border-color: #ff6577; }
        QPushButton:checked { background: #45202c; border-color: #ff5065; color: #ffbec6; }
        QPushButton#save:enabled { background: #c72442; border-color: #e53a52; font-weight: bold; }
        QPushButton:disabled, QComboBox:disabled, QCheckBox:disabled { color: #9299ac; }
        QTabWidget::pane { border: 1px solid #323948; background: #171b25; }
        QTabBar::tab { background: #171b25; color: #abb3c6; padding: 9px 18px; border-bottom: 2px solid #323948; }
        QTabBar::tab:selected { border-bottom-color: #ff5065; color: white; }
    )");
    QPalette theme = palette();
    theme.setColor(QPalette::Window, QColor("#171b25"));
    theme.setColor(QPalette::Base, QColor("#10141e"));
    theme.setColor(QPalette::Text, QColor("#dde3ef"));
    theme.setColor(QPalette::WindowText, QColor("#dde3ef"));
    setPalette(theme);
    setWindowIcon(msifan::render_fan_icon(0.0, true));

    auto* central = new QWidget(this);
    auto* root = new QVBoxLayout(central);
    root->setSpacing(10);
    root->setContentsMargins(14, 14, 14, 14);

    auto* header = new QHBoxLayout;
    auto* heading = new QLabel("GF75 Thin");
    heading->setStyleSheet("font-size: 17px; font-weight: bold;");
    header->addWidget(heading);
    header->addStretch();
    active_lbl_ = new QLabel("Connecting…");
    active_lbl_->setObjectName("active");
    header->addWidget(active_lbl_);
    root->addLayout(header);

    // Telemetry header
    auto* card = new QFrame(central);
    card->setObjectName("telemetry");
    card->setFrameShape(QFrame::StyledPanel);
    auto* grid = new QGridLayout(card);
    grid->setContentsMargins(12, 10, 12, 10);

    auto makeTitle = [](const QString& t) {
        auto* l = new QLabel(t);
        QFont f = l->font();
        f.setBold(true);
        l->setFont(f);
        return l;
    };

    cpu_temp_lbl_   = new QLabel("-- °C");
    cpu_rpm_lbl_    = new QLabel("-- RPM");
    gpu_temp_lbl_   = new QLabel("-- °C");
    gpu_rpm_lbl_    = new QLabel("-- RPM");
    extra_temp_lbl_ = new QLabel("PCH: --°C  |  NVMe: --°C  |  Board: --°C  |  Wi-Fi: --°C");

    QFont valFont = font();
    valFont.setPointSize(valFont.pointSize() + 2);
    valFont.setBold(true);
    cpu_temp_lbl_->setFont(valFont);
    gpu_temp_lbl_->setFont(valFont);

    QFont subFont = font();
    subFont.setPointSize(std::max(8, subFont.pointSize() - 1));
    extra_temp_lbl_->setFont(subFont);

    grid->addWidget(makeTitle("CPU"), 0, 0);
    grid->addWidget(cpu_temp_lbl_,    0, 1);
    grid->addWidget(cpu_rpm_lbl_,     0, 2);
    grid->setColumnStretch(3, 1);
    grid->addWidget(makeTitle("GPU"), 0, 4);
    grid->addWidget(gpu_temp_lbl_, 0, 5);
    grid->addWidget(gpu_rpm_lbl_, 0, 6);
    grid->addWidget(extra_temp_lbl_, 1, 0, 1, 7);

    root->addWidget(card);

    auto* profiles = new QHBoxLayout;
    for (int i = 0; i < names.size(); ++i) {
        auto* button = new QPushButton(names[i]);
        button->setCheckable(true);
        button->setMinimumHeight(28);
        profiles->addWidget(button, 1);
        profiles_.append(button);
        connect(button, &QPushButton::clicked, this, [this, i] { selectProfile(i); });
    }
    root->addLayout(profiles);

    // Curve tabs
    tabs_ = new QTabWidget(central);
    cpu_widget_ = new FanCurveWidget(QColor(59, 130, 246), tabs_);
    gpu_widget_ = new FanCurveWidget(QColor(16, 185, 129), tabs_);
    mon_widget_ = new MonitoringWidget(tabs_);
    cpu_widget_->setPalette(theme);
    gpu_widget_->setPalette(theme);
    mon_widget_->setPalette(theme);
    tabs_->addTab(cpu_widget_, "CPU Fan Curve");
    tabs_->addTab(gpu_widget_, "GPU Fan Curve");
    tabs_->addTab(mon_widget_, "Monitoring");

    // Keyboard Backlight tab
    auto* kbdTab = new QWidget(tabs_);
    auto* kbdLay = new QVBoxLayout(kbdTab);
    kbdLay->setContentsMargins(16, 16, 16, 16);
    kbdLay->setSpacing(12);

    auto* kbdNote = new QLabel("Keyboard backlight");
    kbdNote->setWordWrap(true);
    kbdLay->addWidget(kbdNote);

    auto* fxRow = new QHBoxLayout();
    fxRow->addWidget(new QLabel("Effect:"));
    kbd_fx_combo_ = new QComboBox();
    kbd_fx_combo_->addItem("Static",        static_cast<int>(msifan::KbdEffect::Static));
    kbd_fx_combo_->addItem("Breathing",     static_cast<int>(msifan::KbdEffect::Breathing));
    kbd_fx_combo_->addItem("Heartbeat",     static_cast<int>(msifan::KbdEffect::Heartbeat));
    kbd_fx_combo_->addItem("Thermal Pulse", static_cast<int>(msifan::KbdEffect::Thermal));
    kbd_fx_combo_->addItem("Strobe",        static_cast<int>(msifan::KbdEffect::Strobe));
    fxRow->addWidget(kbd_fx_combo_, 1);
    kbdLay->addLayout(fxRow);

    auto* lvlRow = new QHBoxLayout();
    lvlRow->addWidget(new QLabel("Static Level:"));
    kbd_lvl_combo_ = new QComboBox();
    kbd_lvl_combo_->addItem("Off (0%)",     0);
    kbd_lvl_combo_->addItem("Low (33%)",    1);
    kbd_lvl_combo_->addItem("Medium (66%)", 2);
    kbd_lvl_combo_->addItem("High (100%)",  3);
    lvlRow->addWidget(kbd_lvl_combo_, 1);
    kbdLay->addLayout(lvlRow);

    auto* spdRow = new QHBoxLayout();
    spdRow->addWidget(new QLabel("Effect Speed:"));
    kbd_spd_slider_ = new QSlider(Qt::Horizontal);
    kbd_spd_slider_->setRange(1, 100);
    kbd_spd_slider_->setValue(50);
    spdRow->addWidget(kbd_spd_slider_, 1);
    kbdLay->addLayout(spdRow);

    kbdLay->addStretch(1);
    tabs_->addTab(kbdTab, "Keyboard");

    root->addWidget(tabs_, 1);

    // Action bar
    auto* actions = new QHBoxLayout();
    widget_btn_     = new QPushButton("Desktop Widget");
    widget_btn_->setCheckable(true);
    pid_check_      = new QCheckBox("Smooth fan speed");
    pid_check_->setChecked(true);
    apply_btn_      = new QPushButton("Apply && Save");
    apply_btn_->setDefault(true);

    apply_btn_->setObjectName("save");
    discard_btn_ = new QPushButton("Discard");
    connect(discard_btn_, &QPushButton::clicked, this, [this] {
        apply_error_.clear();
        restoreCustom();
        showConfig(active_);
    });
    actions->addStretch(1);
    actions->addWidget(pid_check_);
    actions->addWidget(widget_btn_);
    actions->addWidget(discard_btn_);
    actions->addWidget(apply_btn_);
    root->addLayout(actions);

    status_lbl_ = new QLabel("Connecting…");
    actions->insertWidget(0, status_lbl_);
    status_lbl_->setWordWrap(true);
    status_lbl_->setMinimumWidth(140);

    setCentralWidget(central);

    desktop_widget_ = new DesktopWidget();
    connect(desktop_widget_, &DesktopWidget::openMainWindowRequested, this, &MainWindow::presentMainWindow);
    connect(desktop_widget_, &DesktopWidget::hideWidgetRequested, this, [this]() {
        toggleDesktopWidget(false);
    });

    poll_timer_ = new QTimer(this);
    poll_timer_->setInterval(1500);
    connect(poll_timer_, &QTimer::timeout, this, &MainWindow::pollTelemetry);

    tray_anim_timer_ = new QTimer(this);
    tray_anim_timer_->setInterval(180);
    connect(tray_anim_timer_, &QTimer::timeout, this, &MainWindow::updateTrayAnimation);

    connect(cpu_widget_, &FanCurveWidget::curveChanged, this, [this](const msifan::FanCurve& c) {
        config_.cpu_curve = c;
        custom_ = config_;
        refreshDraft();
    });
    connect(gpu_widget_, &FanCurveWidget::curveChanged, this, [this](const msifan::FanCurve& c) {
        config_.gpu_curve = c;
        custom_ = config_;
        refreshDraft();
    });

    connect(pid_check_, &QCheckBox::toggled, this, [this](bool checked) {
        if (updating_ui_) return;
        config_.pid_smooth = checked;
        refreshDraft();
    });
    connect(kbd_fx_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (updating_ui_) return;
        config_.kbd_effect = static_cast<msifan::KbdEffect>(kbd_fx_combo_->itemData(idx).toInt());
        kbd_lvl_combo_->setEnabled(config_.kbd_effect == msifan::KbdEffect::Static);
        kbd_spd_slider_->setEnabled(config_.kbd_effect != msifan::KbdEffect::Static);
        refreshDraft();
    });
    connect(kbd_lvl_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (updating_ui_) return;
        config_.kbd_level = kbd_lvl_combo_->itemData(idx).toInt();
        refreshDraft();
    });
    connect(kbd_spd_slider_, &QSlider::valueChanged, this, [this](int) {
        if (updating_ui_) return;
        config_.kbd_speed = kbd_spd_slider_->value();
        refreshDraft();
    });
    connect(widget_btn_, &QPushButton::toggled, this, &MainWindow::toggleDesktopWidget);
    connect(apply_btn_, &QPushButton::clicked, this, &MainWindow::applyCurrentConfig);

    if (demo_) {
        widget_btn_->hide();
        apply_btn_->setText("Try profile");
        config_loaded_ = online_ = true;
        last_telemetry_.ec_writable = true;
        last_telemetry_.ec_mode = active_.mode;
        last_telemetry_.cpu_temp = 63;
        last_telemetry_.gpu_temp = 54;
        last_telemetry_.cpu_rpm = 2850;
        last_telemetry_.gpu_rpm = 2180;
        cpu_temp_lbl_->setText("63 °C");
        gpu_temp_lbl_->setText("54 °C");
        cpu_rpm_lbl_->setText("2850 RPM");
        gpu_rpm_lbl_->setText("2180 RPM");
        extra_temp_lbl_->setText("Sample readings");
        cpu_widget_->setCurrentTemp(63);
        gpu_widget_->setCurrentTemp(54);
        mon_widget_->pushTelemetry(last_telemetry_);
        showConfig(active_);
        return;
    }
    setupTray();
    QSettings s("msifan", "msifan-gui");
    toggleDesktopWidget(force_widget || s.value("widget_visible", false).toBool());
    pollTelemetry();
    poll_timer_->start();
}

MainWindow::~MainWindow() {
    delete desktop_widget_;
    desktop_widget_ = nullptr;
}

void MainWindow::presentMainWindow() {
    showNormal();
    raise();
    activateWindow();
}

void MainWindow::ensureDesktopWidgetVisible() {
    toggleDesktopWidget(true);
}

void MainWindow::setupTray() {
    if (tray_) return;
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        if (!tray_retry_timer_) {
            tray_retry_timer_ = new QTimer(this);
            tray_retry_timer_->setInterval(2000);
            connect(tray_retry_timer_, &QTimer::timeout, this, [this]() {
                if (++tray_retry_count_ > 30 || QSystemTrayIcon::isSystemTrayAvailable()) {
                    tray_retry_timer_->stop();
                    if (QSystemTrayIcon::isSystemTrayAvailable()) {
                        setupTray();
                    }
                }
            });
            tray_retry_timer_->start();
        }
        return;
    }

    tray_ = new QSystemTrayIcon(msifan::render_fan_icon(0.0, false), this);
    tray_->setToolTip("MSI Fan Control");

    auto* menu = new QMenu(this);
    menu->addAction("Show / Hide", this, [this]() {
        if (isVisible()) hide();
        else presentMainWindow();
    });
    widget_tray_action_ = menu->addAction("Desktop Widget");
    widget_tray_action_->setCheckable(true);
    widget_tray_action_->setChecked(desktop_widget_ && desktop_widget_->isVisible());
    connect(widget_tray_action_, &QAction::toggled, this, &MainWindow::toggleDesktopWidget);

    menu->addSeparator();
    for (int i = 0; i < names.size(); ++i) {
        auto* action = menu->addAction(names[i], this, [this, i] {
            if (dirty_ || !online_ || !last_telemetry_.ec_writable) {
                presentMainWindow();
                return;
            }
            selectProfile(i);
            if (dirty_) applyCurrentConfig();
            if (dirty_) presentMainWindow();
        });
        connect(menu, &QMenu::aboutToShow, action, [this, action, i] {
            action->setEnabled(!dirty_ && online_ && last_telemetry_.ec_writable &&
                               (i != 4 || profile(custom_) == 4));
        });
    }
    menu->addSeparator();
    menu->addAction("Quit", this, [this]() {
        really_quit_ = true;
        if (desktop_widget_) desktop_widget_->close();
        qApp->quit();
    });

    tray_->setContextMenu(menu);
    connect(tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger) {
            if (isVisible()) hide();
            else presentMainWindow();
        }
    });
    tray_->show();
}

void MainWindow::toggleDesktopWidget(bool visible) {
    if (desktop_widget_) {
        if (visible) desktop_widget_->show();
        else desktop_widget_->hide();
    }
    if (widget_btn_ && widget_btn_->isChecked() != visible) {
        widget_btn_->blockSignals(true);
        widget_btn_->setChecked(visible);
        widget_btn_->blockSignals(false);
    }
    if (widget_tray_action_ && widget_tray_action_->isChecked() != visible) {
        widget_tray_action_->blockSignals(true);
        widget_tray_action_->setChecked(visible);
        widget_tray_action_->blockSignals(false);
    }
    QSettings s("msifan", "msifan-gui");
    s.setValue("widget_visible", visible);
}

void MainWindow::updateTrayAnimation() {
    if (!tray_) return;
    int max_rpm = std::max(last_telemetry_.cpu_rpm, last_telemetry_.gpu_rpm);
    bool spinning = max_rpm > 0;
    if (!spinning) {
        tray_anim_timer_->stop();
        tray_->setIcon(msifan::render_fan_icon(tray_angle_, false));
        return;
    }
    double step = std::clamp(max_rpm / 120.0, 12.0, 48.0);
    tray_angle_ = std::fmod(tray_angle_ + step, 360.0);
    tray_->setIcon(msifan::render_fan_icon(tray_angle_, true));
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    if (!config_loaded_) {
        pollTelemetry();
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (tray_ && tray_->isVisible() && !really_quit_) {
        hide();
        event->ignore();
        return;
    }
    if (desktop_widget_) desktop_widget_->close();
    QMainWindow::closeEvent(event);
}

bool MainWindow::sendDaemonRequest(const std::string& req, std::string& resp) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return false;

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::string sp = socket_path_.toStdString();
    if (sp.size() >= sizeof(addr.sun_path)) {
        ::close(fd);
        return false;
    }
    std::strncpy(addr.sun_path, sp.c_str(), sizeof(addr.sun_path) - 1);

    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(fd);
        return false;
    }

    size_t sent = 0;
    while (sent < req.size()) {
        ssize_t n = send(fd, req.data() + sent, req.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) { ::close(fd); return false; }
        sent += static_cast<size_t>(n);
    }

    resp.clear();
    char buf[1024];
    for (int i = 0; i < 8; ++i) {
        pollfd pfd{fd, POLLIN, 0};
        if (poll(&pfd, 1, 200) <= 0) break;
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n <= 0) break;
        resp.append(buf, static_cast<size_t>(n));
        if (resp.find("\nEND\n") != std::string::npos ||
            (req != "GET_STATUS\n" && resp == "OK\n") ||
            (resp.rfind("ERR ", 0) == 0 && resp.find('\n') != std::string::npos)) {
            break;
        }
    }
    ::close(fd);
    return !resp.empty();
}

void MainWindow::pollTelemetry() {
    std::string resp;
    if (!sendDaemonRequest("GET_STATUS\n", resp) || resp.rfind("OK\n", 0) != 0 ||
        resp.find("\nEND\n") == std::string::npos || resp.find("\nmode=") == std::string::npos) {
        online_ = false;
        refreshDraft();
        status_lbl_->setText("Daemon offline (" + socket_path_ + "). Start msifan-daemon.service.");
        if (desktop_widget_) desktop_widget_->setDaemonOffline(true);
        if (tray_) {
            tray_anim_timer_->stop();
            tray_->setIcon(msifan::render_fan_icon(tray_angle_, false));
            tray_->setToolTip("MSI Fan Control (daemon offline)");
        }
        return;
    }

    std::istringstream iss(resp);
    std::string line;
    std::getline(iss, line);
    msifan::Telemetry t;
    std::string cfg_block;

    auto safe_stoi = [](const std::string& s) -> int {
        try { return std::stoi(s); } catch (...) { return 0; }
    };
    while (std::getline(iss, line)) {
        if (line == "END") break;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        if (k == "cpu_temp") t.cpu_temp = safe_stoi(v);
        else if (k == "gpu_temp") t.gpu_temp = safe_stoi(v);
        else if (k == "pch_temp") t.pch_temp = safe_stoi(v);
        else if (k == "nvme_temp") t.nvme_temp = safe_stoi(v);
        else if (k == "acpi_temp") t.acpi_temp = safe_stoi(v);
        else if (k == "wifi_temp") t.wifi_temp = safe_stoi(v);
        else if (k == "cpu_rpm") t.cpu_rpm = safe_stoi(v);
        else if (k == "gpu_rpm") t.gpu_rpm = safe_stoi(v);
        else if (k == "ec_mode") t.ec_mode = msifan::str_to_fan_mode(v);
        else if (k == "ec_writable") t.ec_writable = (v == "1");
        else if (k == "error") t.error = v;
        else cfg_block += line + "\n";
    }

    last_telemetry_ = t;

    cpu_temp_lbl_->setText(QString::number(t.cpu_temp) + " °C");
    gpu_temp_lbl_->setText(QString::number(t.gpu_temp) + " °C");
    cpu_rpm_lbl_->setText(QString::number(t.cpu_rpm) + " RPM");
    gpu_rpm_lbl_->setText(QString::number(t.gpu_rpm) + " RPM");
    extra_temp_lbl_->setText(
        QString("PCH: %1°C  |  NVMe: %2°C  |  Board: %3°C  |  Wi-Fi: %4°C")
            .arg(t.pch_temp).arg(t.nvme_temp).arg(t.acpi_temp).arg(t.wifi_temp));

    cpu_widget_->setCurrentTemp(t.cpu_temp);
    gpu_widget_->setCurrentTemp(t.gpu_temp);
    if (mon_widget_) mon_widget_->pushTelemetry(t);
    if (desktop_widget_) desktop_widget_->updateTelemetry(t);

    if (tray_) {
        bool spinning = (t.cpu_rpm > 0 || t.gpu_rpm > 0);
        if (spinning && !tray_anim_timer_->isActive()) {
            tray_anim_timer_->start();
        } else if (!spinning) {
            tray_anim_timer_->stop();
            tray_->setIcon(msifan::render_fan_icon(tray_angle_, false));
        }
        tray_->setToolTip(
            QString("CPU: %1°C (%2 RPM)\nGPU: %3°C (%4 RPM)\nPCH: %5°C | NVMe: %6°C")
                .arg(t.cpu_temp).arg(t.cpu_rpm)
                .arg(t.gpu_temp).arg(t.gpu_rpm)
                .arg(t.pch_temp).arg(t.nvme_temp));
    }

    online_ = true;
    msifan::FanConfig received;
    msifan::parse_config_text(cfg_block, received);
    bool changed = !config_loaded_ || msifan::serialize_config(received) != msifan::serialize_config(active_);
    config_loaded_ = true;
    if (changed && dirty_) conflict_ = true;
    active_ = received;
    if (changed && !dirty_) {
        restoreCustom();
        showConfig(active_);
    } else {
        refreshDraft();
    }
}

void MainWindow::restoreCustom() {
    custom_ = active_;
    if (!demo_ && profile(active_) != 4) {
        auto saved = QSettings("msifan", "msifan-gui").value("custom_profile").toString();
        if (!saved.isEmpty()) msifan::parse_config_text(saved.toStdString(), custom_);
    }
    custom_.mode = FanMode::Advanced;
}

void MainWindow::showConfig(const msifan::FanConfig& next) {
    config_ = next;
    updating_ui_ = true;
    cpu_widget_->setCurve(config_.cpu_curve);
    gpu_widget_->setCurve(config_.gpu_curve);
    pid_check_->setChecked(config_.pid_smooth);
    int kFx = kbd_fx_combo_->findData(static_cast<int>(config_.kbd_effect));
    if (kFx >= 0) kbd_fx_combo_->setCurrentIndex(kFx);
    int kLv = kbd_lvl_combo_->findData(config_.kbd_level);
    if (kLv >= 0) kbd_lvl_combo_->setCurrentIndex(kLv);
    kbd_lvl_combo_->setEnabled(config_.kbd_effect == msifan::KbdEffect::Static);
    kbd_spd_slider_->setEnabled(config_.kbd_effect != msifan::KbdEffect::Static);
    kbd_spd_slider_->setValue(config_.kbd_speed);
    updateModeEnabledState();
    updating_ui_ = false;
    refreshDraft();
}

void MainWindow::updateStatus() {
    if (!online_) {
        status_lbl_->setText("Daemon offline");
        active_lbl_->setText("Offline");
        return;
    }
    int id = profile(active_);
    QString name = id < 0 ? QString::fromUtf8(msifan::fan_mode_to_str(active_.mode)) : names[id];
    active_lbl_->setText((demo_ ? "Demo: " : "Active: ") + name);
    if (demo_) {
        status_lbl_->setText("Demo only. Changes are temporary.");
        return;
    }
    if (conflict_) status_lbl_->setText("Settings changed outside this window. Discard to load the new settings.");
    else if (!apply_error_.isEmpty()) status_lbl_->setText(apply_error_);
    else if (!last_telemetry_.error.empty()) status_lbl_->setText(QString::fromStdString(last_telemetry_.error));
    else if (!last_telemetry_.ec_writable) status_lbl_->setText("EC is read-only");
    else if (last_telemetry_.ec_mode != active_.mode) status_lbl_->setText("EC mode differs from the saved profile");
    else status_lbl_->setText(dirty_ ? "Unsaved changes" : "");
}

void MainWindow::updateModeEnabledState() {
    bool adv = config_loaded_ && (config_.mode == msifan::FanMode::Advanced);
    cpu_widget_->setEnabled(adv);
    gpu_widget_->setEnabled(adv);
    pid_check_->setEnabled(adv);
}

void MainWindow::refreshDraft() {
    dirty_ = config_loaded_ && msifan::serialize_config(config_) != msifan::serialize_config(active_);
    if (!dirty_) conflict_ = false;
    apply_btn_->setEnabled(!conflict_ && online_ && last_telemetry_.ec_writable && dirty_);
    discard_btn_->setEnabled(dirty_);
    tabs_->setTabEnabled(3, config_loaded_);
    updateModeEnabledState();
    int selected = profile(config_);
    profiles_[4]->setText(profile(custom_) == 4 ? "Custom" : "Edit curve");
    for (int i = 0; i < profiles_.size(); ++i) {
        profiles_[i]->setEnabled(config_loaded_);
        profiles_[i]->setChecked(i == selected);
    }
    updateStatus();
}

void MainWindow::selectProfile(int index) {
    auto next = config_;
    next.mode = index == 0 ? FanMode::Auto : FanMode::Advanced;
    if (index == 4) {
        if (tabs_->currentIndex() > 1) tabs_->setCurrentIndex(0);
        if (profile(custom_) == 4) {
            next.cpu_curve = custom_.cpu_curve;
            next.gpu_curve = custom_.gpu_curve;
        }
    } else if (index > 0) {
        next.cpu_curve = next.gpu_curve = presets[index - 1];
    }
    showConfig(next);
}

void MainWindow::applyCurrentConfig() {
    if (!apply_btn_->isEnabled()) return;
    if (demo_) {
        active_ = config_;
        last_telemetry_.ec_mode = active_.mode;
        refreshDraft();
        return;
    }
    std::string req = "SET_CONFIG\n" + msifan::serialize_config(config_) + "END\n";
    std::string resp;
    if (!sendDaemonRequest(req, resp) || resp != "OK\n") {
        apply_error_ = resp.empty() ? "No response from daemon" : QString::fromStdString(resp).trimmed();
        updateStatus();
        return;
    }
    apply_error_.clear();
    if (profile(active_) == 4 || profile(config_) == 4) {
        const auto& saved = profile(config_) == 4 ? config_ : active_;
        QSettings("msifan", "msifan-gui").setValue("custom_profile", QString::fromStdString(msifan::serialize_config(saved)));
    }
    active_ = config_;
    restoreCustom();
    refreshDraft();
    pollTelemetry();
}
