#pragma once

#include "../common/ec_protocol.hpp"
#include <QPoint>
#include <QString>
#include <QVector>
#include <QWidget>

class QProcess;
class QTimer;

struct AgyBucket {
    QString label;
    int percent = 100;
    QString resets_in;
};

struct AgyGroup {
    QString name;
    QVector<AgyBucket> buckets;
};

class DesktopWidget : public QWidget {
    Q_OBJECT

public:
    explicit DesktopWidget(QWidget* parent = nullptr);

    void updateTelemetry(const msifan::Telemetry& t);

signals:
    void openMainWindowRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private slots:
    void fetchAgyUsage();
    void onAgyFinished(int exitCode);

private:
    msifan::Telemetry telemetry_;
    QVector<AgyGroup> agy_groups_;
    QString agy_status_ = "Loading quota...";
    QProcess* agy_proc_ = nullptr;
    QTimer* agy_timer_  = nullptr;

    double cpu_angle_ = 0.0;
    double gpu_angle_ = 0.0;
    bool dragging_ = false;
    QPoint drag_offset_;
    QTimer* anim_timer_ = nullptr;
};
