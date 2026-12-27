#include "DesktopWidget.hpp"
#include "FanIcon.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QTimer>
#include <QWindow>
#include <algorithm>
#include <cmath>

DesktopWidget::DesktopWidget(QWidget* parent)
    : QWidget(parent, Qt::FramelessWindowHint) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setWindowTitle("MSI Fan Widget");
    setFixedSize(252, 164);

    QSettings s("msifan", "msifan-gui");
    QPoint saved = s.value("widget_pos", QPoint(40, 40)).toPoint();
    move(saved);

    anim_timer_ = new QTimer(this);
    anim_timer_->setInterval(60);
    connect(anim_timer_, &QTimer::timeout, this, [this]() {
        bool changed = false;
        if (telemetry_.cpu_rpm > 0) {
            double step = std::clamp(telemetry_.cpu_rpm / 160.0, 4.0, 32.0);
            cpu_angle_ = std::fmod(cpu_angle_ + step, 360.0);
            changed = true;
        }
        if (telemetry_.gpu_rpm > 0) {
            double step = std::clamp(telemetry_.gpu_rpm / 160.0, 4.0, 32.0);
            gpu_angle_ = std::fmod(gpu_angle_ + step, 360.0);
            changed = true;
        }
        if (changed) update();
    });
}

void DesktopWidget::updateTelemetry(const msifan::Telemetry& t) {
    telemetry_ = t;
    if (isVisible()) {
        if ((t.cpu_rpm > 0 || t.gpu_rpm > 0) && !anim_timer_->isActive()) {
            anim_timer_->start();
        } else if (t.cpu_rpm == 0 && t.gpu_rpm == 0 && anim_timer_->isActive()) {
            anim_timer_->stop();
        }
        update();
    }
}

void DesktopWidget::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (telemetry_.cpu_rpm > 0 || telemetry_.gpu_rpm > 0) {
        anim_timer_->start();
    }
}

void DesktopWidget::hideEvent(QHideEvent* event) {
    anim_timer_->stop();
    QWidget::hideEvent(event);
}

void DesktopWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    QRectF card(2, 2, width() - 4, height() - 4);
    p.setPen(QPen(QColor(255, 255, 255, 36), 1));
    p.setBrush(QColor(18, 22, 30, 220));
    p.drawRoundedRect(card, 12, 12);

    QFont titleFont = font();
    titleFont.setBold(true);
    titleFont.setPointSize(std::max(8, titleFont.pointSize() - 1));
    p.setFont(titleFont);
    p.setPen(QColor(226, 232, 240));
    p.drawText(QRectF(14, 10, width() - 28, 18), Qt::AlignLeft | Qt::AlignVCenter,
               QString("MSI Fan  •  %1").arg(msifan::fan_mode_to_str(telemetry_.ec_mode)));

    QPixmap cpuFan = msifan::render_fan_pixmap(24, cpu_angle_, telemetry_.cpu_rpm > 0,
                                               QColor(59, 130, 246));
    QPixmap gpuFan = msifan::render_fan_pixmap(24, gpu_angle_, telemetry_.gpu_rpm > 0,
                                               QColor(16, 185, 129));
    p.drawPixmap(14, 34, cpuFan);
    p.drawPixmap(14, 64, gpuFan);

    QFont rowFont = font();
    rowFont.setPointSize(std::max(9, rowFont.pointSize()));
    p.setFont(rowFont);
    p.setPen(QColor(241, 245, 249));
    p.drawText(QRectF(46, 34, 190, 24), Qt::AlignLeft | Qt::AlignVCenter,
               QString("CPU  %1°C   •   %2 RPM").arg(telemetry_.cpu_temp).arg(telemetry_.cpu_rpm));
    p.drawText(QRectF(46, 64, 190, 24), Qt::AlignLeft | Qt::AlignVCenter,
               QString("GPU  %1°C   •   %2 RPM").arg(telemetry_.gpu_temp).arg(telemetry_.gpu_rpm));

    p.setPen(QPen(QColor(255, 255, 255, 24), 1));
    p.drawLine(14, 96, width() - 14, 96);

    QFont subFont = font();
    subFont.setPointSize(std::max(8, subFont.pointSize() - 1));
    p.setFont(subFont);
    p.setPen(QColor(148, 163, 184));

    p.drawText(QRectF(14, 104, 108, 22), Qt::AlignLeft | Qt::AlignVCenter,
               QString("PCH: %1°C").arg(telemetry_.pch_temp));
    p.drawText(QRectF(128, 104, 110, 22), Qt::AlignLeft | Qt::AlignVCenter,
               QString("NVMe: %1°C").arg(telemetry_.nvme_temp));
    p.drawText(QRectF(14, 128, 108, 22), Qt::AlignLeft | Qt::AlignVCenter,
               QString("Board: %1°C").arg(telemetry_.acpi_temp));
    p.drawText(QRectF(128, 128, 110, 22), Qt::AlignLeft | Qt::AlignVCenter,
               QString("Wi-Fi: %1°C").arg(telemetry_.wifi_temp));
}

void DesktopWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        if (windowHandle() && windowHandle()->startSystemMove()) {
            return;
        }
        dragging_ = true;
        drag_offset_ = event->globalPosition().toPoint() - frameGeometry().topLeft();
    }
}

void DesktopWidget::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_) {
        move(event->globalPosition().toPoint() - drag_offset_);
    }
}

void DesktopWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && dragging_) {
        dragging_ = false;
        QSettings s("msifan", "msifan-gui");
        s.setValue("widget_pos", pos());
    }
}

void DesktopWidget::mouseDoubleClickEvent(QMouseEvent*) {
    emit openMainWindowRequested();
}
