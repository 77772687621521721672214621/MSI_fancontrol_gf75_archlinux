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

MainWindow::MainWindow(const QString& socket_path, bool force_widget, QWidget* parent)
    : QMainWindow(parent), socket_path_(socket_path) {
    setWindowTitle("MSI Fan Control — GF75 Thin");
    setMinimumSize(580, 500);
    setWindowIcon(msifan::render_fan_icon(0.0, true));

    auto* central = new QWidget(this);
    auto* root = new QVBoxLayout(central);
    root->setSpacing(10);
    root->setContentsMargins(14, 14, 14, 14);

    // Telemetry header
    auto* card = new QFrame(central);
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
    grid->addWidget(makeTitle("GPU"), 1, 0);
    grid->addWidget(gpu_temp_lbl_,    1, 1);
    grid->addWidget(gpu_rpm_lbl_,     1, 2);
    grid->setColumnStretch(3, 1);

    auto* modeBox = new QHBoxLayout();
    modeBox->addWidget(new QLabel("Fan Mode:"));
    mode_combo_ = new QComboBox();
    mode_combo_->addItem("Custom Curve (Advanced)", static_cast<int>(msifan::FanMode::Advanced));
    mode_combo_->addItem("Auto (BIOS)",             static_cast<int>(msifan::FanMode::Auto));
    mode_combo_->addItem("Silent",                  static_cast<int>(msifan::FanMode::Silent));
    mode_combo_->addItem("Basic",                   static_cast<int>(msifan::FanMode::Basic));
    modeBox->addWidget(mode_combo_);
    grid->addLayout(modeBox, 0, 4, 2, 1, Qt::AlignRight | Qt::AlignVCenter);
    grid->addWidget(extra_temp_lbl_, 2, 0, 1, 5);

    root->addWidget(card);

    // Curve tabs
    tabs_ = new QTabWidget(central);
    cpu_widget_ = new FanCurveWidget(QColor(59, 130, 246), tabs_);
    gpu_widget_ = new FanCurveWidget(QColor(16, 185, 129), tabs_);
    mon_widget_ = new MonitoringWidget(tabs_);
    tabs_->addTab(cpu_widget_, "CPU Fan Curve");
    tabs_->addTab(gpu_widget_, "GPU Fan Curve");
    tabs_->addTab(mon_widget_, "Monitoring");
    root->addWidget(tabs_, 1);

    summary_lbl_ = new QLabel(central);
    summary_lbl_->setWordWrap(true);
    summary_lbl_->setFont(subFont);
    root->addWidget(summary_lbl_);

    // Action bar
    auto* actions = new QHBoxLayout();
    auto* quiet_btn = new QPushButton("Quiet");
    auto* bal_btn   = new QPushButton("Balanced");
    auto* perf_btn  = new QPushButton("Performance");
    widget_btn_     = new QPushButton("Desktop Widget");
    widget_btn_->setCheckable(true);
    pid_check_      = new QCheckBox("PID Smooth");
    pid_check_->setChecked(true);
    apply_btn_      = new QPushButton("Apply && Save");
    apply_btn_->setDefault(true);

    actions->addWidget(new QLabel("Presets:"));
    actions->addWidget(quiet_btn);
    actions->addWidget(bal_btn);
    actions->addWidget(perf_btn);
    actions->addStretch(1);
    actions->addWidget(pid_check_);
    actions->addWidget(widget_btn_);
    actions->addWidget(apply_btn_);
    root->addLayout(actions);

    status_lbl_ = new QLabel("Connecting to msifan-daemon...");
    root->addWidget(status_lbl_);

    setCentralWidget(central);

    desktop_widget_ = new DesktopWidget();
    connect(desktop_widget_, &DesktopWidget::openMainWindowRequested, this, [this]() {
        showNormal();
        activateWindow();
    });

    connect(desktop_widget_, &DesktopWidget::hideWidgetRequested, this, [this]() { toggleDesktopWidget(false); });
    poll_timer_ = new QTimer(this);
    poll_timer_->setInterval(1500);
    connect(poll_timer_, &QTimer::timeout, this, &MainWindow::pollTelemetry);

    tray_anim_timer_ = new QTimer(this);
    tray_anim_timer_->setInterval(140);
    connect(tray_anim_timer_, &QTimer::timeout, this, &MainWindow::updateTrayAnimation);

    connect(mode_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onModeChanged);
    connect(cpu_widget_, &FanCurveWidget::curveChanged, this, [this](const msifan::FanCurve& c) {
        config_.cpu_curve = c;
        updateCurveSummary();
    });
    connect(gpu_widget_, &FanCurveWidget::curveChanged, this, [this](const msifan::FanCurve& c) {
        config_.gpu_curve = c;
        updateCurveSummary();
    });

    connect(quiet_btn, &QPushButton::clicked, this, [this]() {
        applyPreset(msifan::FanCurve::preset_quiet(), msifan::FanCurve::preset_quiet(), msifan::FanMode::Advanced);
        applyCurrentConfig();
    });
    connect(bal_btn, &QPushButton::clicked, this, [this]() {
        applyPreset(msifan::FanCurve::preset_balanced(), msifan::FanCurve::preset_balanced(), msifan::FanMode::Advanced);
        applyCurrentConfig();
    });
    connect(perf_btn, &QPushButton::clicked, this, [this]() {
        applyPreset(msifan::FanCurve::preset_performance(), msifan::FanCurve::preset_performance(), msifan::FanMode::Advanced);
        applyCurrentConfig();
    });
    connect(pid_check_, &QCheckBox::toggled, this, [this](bool checked) {
        if (updating_ui_) return;
        config_.pid_smooth = checked;
        applyCurrentConfig();
    });
    connect(widget_btn_, &QPushButton::toggled, this, &MainWindow::toggleDesktopWidget);
    connect(apply_btn_, &QPushButton::clicked, this, &MainWindow::applyCurrentConfig);

    setupTray();

    QSettings s("msifan", "msifan-gui");
    bool show_w = force_widget || s.value("widget_visible", false).toBool();
    toggleDesktopWidget(show_w);

    pollTelemetry();
    poll_timer_->start();
    updateCurveSummary();
}

void MainWindow::setupTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) return;

    tray_ = new QSystemTrayIcon(msifan::render_fan_icon(0.0, false), this);
    tray_->setToolTip("MSI Fan Control");

    auto* menu = new QMenu(this);
    menu->addAction("Show / Hide", this, [this]() {
        if (isVisible()) hide();
        else { showNormal(); activateWindow(); }
    });
    widget_tray_action_ = menu->addAction("Desktop Widget");
    widget_tray_action_->setCheckable(true);
    connect(widget_tray_action_, &QAction::toggled, this, &MainWindow::toggleDesktopWidget);

    menu->addSeparator();
    menu->addAction("Preset: Quiet", this, [this]() {
        applyPreset(msifan::FanCurve::preset_quiet(), msifan::FanCurve::preset_quiet(), msifan::FanMode::Advanced);
        applyCurrentConfig();
    });
    menu->addAction("Preset: Balanced", this, [this]() {
        applyPreset(msifan::FanCurve::preset_balanced(), msifan::FanCurve::preset_balanced(), msifan::FanMode::Advanced);
        applyCurrentConfig();
    });
    menu->addAction("Preset: Performance", this, [this]() {
        applyPreset(msifan::FanCurve::preset_performance(), msifan::FanCurve::preset_performance(), msifan::FanMode::Advanced);
        applyCurrentConfig();
    });
    menu->addAction("Mode: Auto", this, [this]() {
        config_.mode = msifan::FanMode::Auto;
        applyCurrentConfig();
    });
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
            else { showNormal(); activateWindow(); }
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
    poll_timer_->setInterval(1500);
    pollTelemetry();
}

void MainWindow::hideEvent(QHideEvent* event) {
    // Slow down polling when hidden (only for tray icon & desktop widget)
    poll_timer_->setInterval(desktop_widget_ && desktop_widget_->isVisible() ? 1500 : 3000);
    QMainWindow::hideEvent(event);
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
        ssize_t n = write(fd, req.data() + sent, req.size() - sent);
        if (n <= 0) { ::close(fd); return false; }
        sent += static_cast<size_t>(n);
    }

    resp.clear();
    char buf[1024];
    for (int i = 0; i < 16; ++i) {
        pollfd pfd{fd, POLLIN, 0};
        if (poll(&pfd, 1, 250) <= 0) break;
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n <= 0) break;
        resp.append(buf, static_cast<size_t>(n));
    }
    ::close(fd);
    return !resp.empty();
}

void MainWindow::pollTelemetry() {
    std::string resp;
    if (!sendDaemonRequest("GET_STATUS\n", resp)) {
        status_lbl_->setText("Daemon offline (" + socket_path_ + "). Start msifan-daemon.service.");
        return;
    }

    std::istringstream iss(resp);
    std::string line;
    if (!std::getline(iss, line) || line != "OK") {
        status_lbl_->setText("Daemon error: " + QString::fromStdString(resp));
        return;
    }

    msifan::Telemetry t;
    std::string cfg_block;

    while (std::getline(iss, line)) {
        if (line == "END") break;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        if (k == "cpu_temp") t.cpu_temp = std::stoi(v);
        else if (k == "gpu_temp") t.gpu_temp = std::stoi(v);
        else if (k == "pch_temp") t.pch_temp = std::stoi(v);
        else if (k == "nvme_temp") t.nvme_temp = std::stoi(v);
        else if (k == "acpi_temp") t.acpi_temp = std::stoi(v);
        else if (k == "wifi_temp") t.wifi_temp = std::stoi(v);
        else if (k == "cpu_rpm") t.cpu_rpm = std::stoi(v);
        else if (k == "gpu_rpm") t.gpu_rpm = std::stoi(v);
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

    if (!config_loaded_ && !cfg_block.empty()) {
        config_loaded_ = true;
        msifan::parse_config_text(cfg_block, config_);
        updating_ui_ = true;
        cpu_widget_->setCurve(config_.cpu_curve);
        gpu_widget_->setCurve(config_.gpu_curve);
        pid_check_->setChecked(config_.pid_smooth);
        int idx = mode_combo_->findData(static_cast<int>(config_.mode));
        if (idx >= 0) mode_combo_->setCurrentIndex(idx);
        bool adv = (config_.mode == msifan::FanMode::Advanced);
        cpu_widget_->setEnabled(adv);
        gpu_widget_->setEnabled(adv);
        updating_ui_ = false;
        updateCurveSummary();
    }

    if (!t.error.empty()) {
        status_lbl_->setText(QString::fromStdString(t.error));
    } else if (!t.ec_writable) {
        status_lbl_->setText("Connected (EC read-only: load ec_sys write_support=1)");
    } else {
        status_lbl_->setText("Connected — EC active (" +
                             QString::fromUtf8(msifan::fan_mode_to_str(config_.mode)) + ")");
    }
}

void MainWindow::onModeChanged(int index) {
    if (updating_ui_) return;
    config_.mode = static_cast<msifan::FanMode>(mode_combo_->itemData(index).toInt());
    bool adv = (config_.mode == msifan::FanMode::Advanced);
    cpu_widget_->setEnabled(adv);
    gpu_widget_->setEnabled(adv);
}

void MainWindow::applyPreset(const msifan::FanCurve& cpu, const msifan::FanCurve& gpu, msifan::FanMode mode) {
    config_.cpu_curve = cpu;
    config_.gpu_curve = gpu;
    config_.mode = mode;

    updating_ui_ = true;
    cpu_widget_->setCurve(config_.cpu_curve);
    gpu_widget_->setCurve(config_.gpu_curve);
    int idx = mode_combo_->findData(static_cast<int>(config_.mode));
    if (idx >= 0) mode_combo_->setCurrentIndex(idx);
    bool adv = (config_.mode == msifan::FanMode::Advanced);
    cpu_widget_->setEnabled(adv);
    gpu_widget_->setEnabled(adv);
    updating_ui_ = false;
    updateCurveSummary();
}

void MainWindow::applyCurrentConfig() {
    std::string req = "SET_CONFIG\n" + msifan::serialize_config(config_) + "END\n";
    std::string resp;
    if (!sendDaemonRequest(req, resp)) {
        status_lbl_->setText("Failed to reach msifan-daemon.");
        return;
    }
    if (resp.rfind("OK", 0) == 0) {
        status_lbl_->setText("Applied & saved to /etc/msifan/config.ini");
        pollTelemetry();
    } else {
        status_lbl_->setText(QString::fromStdString(resp).trimmed());
    }
}

void MainWindow::updateCurveSummary() {
    const auto& c = (tabs_->currentIndex() == 0) ? config_.cpu_curve : config_.gpu_curve;
    QString s = QString("<%1°:%2%").arg(c.temps[0]).arg(c.speeds[0]);
    for (int i = 0; i < 6; ++i) {
        s += QString("  |  ≥%1°:%2%").arg(c.temps[i]).arg(c.speeds[i + 1]);
    }
    summary_lbl_->setText(s);
}
