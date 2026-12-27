#pragma once

#include "../common/ec_protocol.hpp"
#include <QPoint>
#include <QWidget>

class QTimer;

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

private:
    msifan::Telemetry telemetry_;
    double cpu_angle_ = 0.0;
    double gpu_angle_ = 0.0;
    bool dragging_ = false;
    QPoint drag_offset_;
    QTimer* anim_timer_ = nullptr;
};
