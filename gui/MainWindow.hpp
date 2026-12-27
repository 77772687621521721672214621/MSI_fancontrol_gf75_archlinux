#pragma once

#include "../common/ec_protocol.hpp"
#include <QMainWindow>
#include <QSystemTrayIcon>

class QAction;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QTabWidget;
class QTimer;
class DesktopWidget;
class FanCurveWidget;
class MonitoringWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(const QString& socket_path, bool force_widget = false, QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private slots:
    void pollTelemetry();
    void applyCurrentConfig();
    void onModeChanged(int index);
    void applyPreset(const msifan::FanCurve& cpu, const msifan::FanCurve& gpu, msifan::FanMode mode);
    void toggleDesktopWidget(bool visible);

private:
    bool sendDaemonRequest(const std::string& req, std::string& resp);
    void updateCurveSummary();
    void setupTray();
    void updateTrayAnimation();

    QString socket_path_;
    msifan::FanConfig config_;
    msifan::Telemetry last_telemetry_;
    bool updating_ui_ = false;
    bool config_loaded_ = false;
    bool really_quit_ = false;

    QLabel* cpu_temp_lbl_   = nullptr;
    QLabel* cpu_rpm_lbl_    = nullptr;
    QLabel* gpu_temp_lbl_   = nullptr;
    QLabel* gpu_rpm_lbl_    = nullptr;
    QLabel* extra_temp_lbl_ = nullptr;
    QLabel* status_lbl_     = nullptr;
    QLabel* summary_lbl_    = nullptr;

    QComboBox* mode_combo_      = nullptr;
    QTabWidget* tabs_           = nullptr;
    FanCurveWidget* cpu_widget_ = nullptr;
    FanCurveWidget* gpu_widget_ = nullptr;
    MonitoringWidget* mon_widget_ = nullptr;
    QPushButton* apply_btn_     = nullptr;
    QPushButton* widget_btn_    = nullptr;
    QCheckBox* pid_check_       = nullptr;

    DesktopWidget* desktop_widget_ = nullptr;
    QAction* widget_tray_action_   = nullptr;

    QTimer* poll_timer_      = nullptr;
    QTimer* tray_anim_timer_ = nullptr;
    double tray_angle_       = 0.0;
    QSystemTrayIcon* tray_   = nullptr;
};
