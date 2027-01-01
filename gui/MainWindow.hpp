#pragma once

#include "../common/ec_protocol.hpp"
#include <QMainWindow>
#include <QSystemTrayIcon>

class QAction;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSlider;
class QTabWidget;
class QTimer;
class DesktopWidget;
class FanCurveWidget;
class MonitoringWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(const QString& socket_path, bool force_widget = false, QWidget* parent = nullptr, bool demo = false);
    ~MainWindow() override;

    void presentMainWindow();
    void ensureDesktopWidgetVisible();

protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private slots:
    void pollTelemetry();
    void applyCurrentConfig();
    void toggleDesktopWidget(bool visible);

private:
    bool sendDaemonRequest(const std::string& req, std::string& resp);
    void updateModeEnabledState();
    void refreshDraft();
    void showConfig(const msifan::FanConfig& config);
    void selectProfile(int index);
    void updateStatus();
    void restoreCustom();
    void setupTray();
    void updateTrayAnimation();

    QString socket_path_;
    msifan::FanConfig active_;
    msifan::FanConfig custom_;
    bool conflict_ = false;
    bool demo_ = false;
    bool online_ = false;
    QString apply_error_;
    QLabel* active_lbl_ = nullptr;
    QPushButton* discard_btn_ = nullptr;
    QList<QPushButton*> profiles_;
    msifan::FanConfig config_;
    msifan::Telemetry last_telemetry_;
    bool updating_ui_ = false;
    bool config_loaded_ = false;
    bool dirty_ = false;
    bool really_quit_ = false;
    int tray_retry_count_ = 0;

    QLabel* cpu_temp_lbl_   = nullptr;
    QLabel* cpu_rpm_lbl_    = nullptr;
    QLabel* gpu_temp_lbl_   = nullptr;
    QLabel* gpu_rpm_lbl_    = nullptr;
    QLabel* extra_temp_lbl_ = nullptr;
    QLabel* status_lbl_     = nullptr;

    QTabWidget* tabs_           = nullptr;
    FanCurveWidget* cpu_widget_ = nullptr;
    FanCurveWidget* gpu_widget_ = nullptr;
    MonitoringWidget* mon_widget_ = nullptr;
    QPushButton* apply_btn_     = nullptr;
    QPushButton* widget_btn_    = nullptr;
    QCheckBox* pid_check_       = nullptr;
    QComboBox* kbd_fx_combo_    = nullptr;
    QComboBox* kbd_lvl_combo_   = nullptr;
    QSlider* kbd_spd_slider_    = nullptr;

    DesktopWidget* desktop_widget_ = nullptr;
    QAction* widget_tray_action_   = nullptr;

    QTimer* poll_timer_       = nullptr;
    QTimer* tray_anim_timer_  = nullptr;
    QTimer* tray_retry_timer_ = nullptr;

    double tray_angle_        = 0.0;
    QSystemTrayIcon* tray_    = nullptr;
};
