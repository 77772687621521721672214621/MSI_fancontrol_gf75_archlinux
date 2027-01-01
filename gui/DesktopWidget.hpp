#pragma once

#include "../common/ec_protocol.hpp"
#include <QPoint>
#include <QString>
#include <QVector>
#include <QWidget>

class QProcess;
class QTimer;

struct QuotaBucket {
    QString label;
    int percent = 100;
    QString resets_in;
};

struct AgyGroup {
    QString name;
    QVector<QuotaBucket> buckets;
};

class DesktopWidget : public QWidget {
    Q_OBJECT

public:
    explicit DesktopWidget(QWidget* parent = nullptr);

    void updateTelemetry(const msifan::Telemetry& t);
    void setDaemonOffline(bool offline);

signals:
    void openMainWindowRequested();
    void hideWidgetRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void moveEvent(QMoveEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private slots:
    void refreshQuotas();
    void fetchAgyUsage();
    void readCodex();
    void resizeCard();
    void onAgyFinished(int exitCode);

private:
    void configureLayerShell();

    msifan::Telemetry telemetry_;
    bool daemon_offline_ = false;
    QVector<AgyGroup> agy_groups_;
    QString agy_status_ = "Loading quota...";
    QVector<QuotaBucket> codex_limits_;
    QString codex_status_ = "Loading quota...";
    QProcess* codex_ = nullptr;
    bool codex_received_ = false;
    bool desktop_shown_ = false;
    QProcess* agy_proc_ = nullptr;
    QTimer* agy_timer_ = nullptr;

    double cpu_angle_ = 0.0;
    double gpu_angle_ = 0.0;
    bool using_layer_shell_ = false;
    int layer_top_ = 16;
    int layer_right_ = 16;
    bool dragging_ = false;
    QPoint drag_offset_;
    QTimer* anim_timer_ = nullptr;
};
