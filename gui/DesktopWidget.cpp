#include "DesktopWidget.hpp"
#include "FanIcon.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QPainter>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QWindow>
#include <algorithm>
#include <cmath>

namespace {

QString format_reset_delta(const QString& iso) {
    if (iso.isEmpty()) return {};
    QDateTime target = QDateTime::fromString(iso, Qt::ISODate);
    if (!target.isValid()) return {};
    qint64 secs = QDateTime::currentDateTimeUtc().secsTo(target.toUTC());
    if (secs <= 0) return "soon";
    qint64 days = secs / 86400;
    qint64 hours = (secs % 86400) / 3600;
    qint64 mins = (secs % 3600) / 60;
    if (days > 0) return QString("Resets in %1d %2h").arg(days).arg(hours);
    if (hours > 0) return QString("Resets in %1h %2m").arg(hours).arg(mins);
    return QString("Resets in %1m").arg(std::max<qint64>(1, mins));
}

void draw_ring(QPainter& p, QPointF center, double radius, int pct) {
    QColor track(255, 255, 255, 35);
    QColor fill = (pct > 50) ? QColor(74, 222, 128)
                : (pct > 20) ? QColor(250, 204, 21)
                             : QColor(248, 113, 113);

    QRectF rect(center.x() - radius, center.y() - radius, radius * 2.0, radius * 2.0);
    p.setPen(QPen(track, 2.2, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(rect);

    if (pct > 0) {
        p.setPen(QPen(fill, 2.2, Qt::SolidLine, Qt::RoundCap));
        int span = -static_cast<int>(std::lround((pct / 100.0) * 360.0 * 16.0));
        p.drawArc(rect, 90 * 16, span);
    }
}

} // namespace

DesktopWidget::DesktopWidget(QWidget* parent)
    : QWidget(parent, Qt::FramelessWindowHint) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setWindowTitle("MSI Fan Widget");
    setFixedSize(268, 292);

    QSettings s("msifan", "msifan-gui");
    QPoint saved = s.value("widget_pos", QPoint(1636, 16)).toPoint();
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

    agy_proc_ = new QProcess(this);
    connect(agy_proc_, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int code, QProcess::ExitStatus) { onAgyFinished(code); });

    agy_timer_ = new QTimer(this);
    agy_timer_->setInterval(90000);
    connect(agy_timer_, &QTimer::timeout, this, &DesktopWidget::fetchAgyUsage);
    agy_timer_->start();
    QTimer::singleShot(400, this, &DesktopWidget::fetchAgyUsage);
}

void DesktopWidget::fetchAgyUsage() {
    if (agy_proc_->state() != QProcess::NotRunning) return;
    QString bin = QStandardPaths::findExecutable("agy", {"/home/andrey/.local/bin", "/usr/local/bin", "/usr/bin"});
    if (bin.isEmpty()) {
        agy_status_ = "agy CLI not found";
        return;
    }
    agy_proc_->start(bin, {"usage", "--json"});
}

void DesktopWidget::onAgyFinished(int exitCode) {
    if (exitCode != 0) {
        QString err = QString::fromUtf8(agy_proc_->readAllStandardError() + agy_proc_->readAllStandardOutput());
        if (err.contains("sign in", Qt::CaseInsensitive)) {
            agy_status_ = "Run: agy login";
        } else {
            agy_status_ = "Quota unavailable";
        }
        if (isVisible()) update();
        return;
    }
    QByteArray raw = agy_proc_->readAllStandardOutput();
    QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject()) return;

    QJsonArray groups = doc.object()["command"].toObject()["data"].toObject()["groups"].toArray();
    if (groups.isEmpty()) return;

    QVector<AgyGroup> parsed;
    for (const auto& gVal : groups) {
        QJsonObject gObj = gVal.toObject();
        AgyGroup g;
        g.name = gObj["name"].toString();
        if (g.name.contains("Claude")) g.name = "Claude & GPT";
        for (const auto& bVal : gObj["buckets"].toArray()) {
            QJsonObject bObj = bVal.toObject();
            AgyBucket b;
            QString w = bObj["window"].toString();
            b.label = (w == "weekly") ? "Weekly limit" : "5h limit";
            double frac = bObj["remaining_fraction"].toDouble(1.0);
            b.percent = std::clamp(static_cast<int>(std::lround(frac * 100.0)), 0, 100);
            b.resets_in = format_reset_delta(bObj["reset_time"].toString());
            g.buckets.push_back(b);
        }
        parsed.push_back(g);
    }
    agy_groups_ = parsed;
    if (isVisible()) update();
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
    p.setBrush(QColor(18, 22, 30, 222));
    p.drawRoundedRect(card, 12, 12);

    QFont titleFont = font();
    titleFont.setBold(true);
    titleFont.setPointSize(std::max(8, titleFont.pointSize() - 1));
    p.setFont(titleFont);
    p.setPen(QColor(226, 232, 240));
    p.drawText(QRectF(14, 10, width() - 28, 18), Qt::AlignLeft | Qt::AlignVCenter,
               QString("MSI Fan  •  %1").arg(msifan::fan_mode_to_str(telemetry_.ec_mode)));

    QPixmap cpuFan = msifan::render_fan_pixmap(22, cpu_angle_, telemetry_.cpu_rpm > 0,
                                               QColor(59, 130, 246));
    QPixmap gpuFan = msifan::render_fan_pixmap(22, gpu_angle_, telemetry_.gpu_rpm > 0,
                                               QColor(16, 185, 129));
    p.drawPixmap(14, 34, cpuFan);
    p.drawPixmap(14, 60, gpuFan);

    QFont rowFont = font();
    rowFont.setPointSize(std::max(9, rowFont.pointSize()));
    p.setFont(rowFont);
    p.setPen(QColor(241, 245, 249));
    p.drawText(QRectF(44, 33, 210, 22), Qt::AlignLeft | Qt::AlignVCenter,
               QString("CPU  %1°C   •   %2 RPM").arg(telemetry_.cpu_temp).arg(telemetry_.cpu_rpm));
    p.drawText(QRectF(44, 59, 210, 22), Qt::AlignLeft | Qt::AlignVCenter,
               QString("GPU  %1°C   •   %2 RPM").arg(telemetry_.gpu_temp).arg(telemetry_.gpu_rpm));

    QFont subFont = font();
    subFont.setPointSize(std::max(8, subFont.pointSize() - 1));
    p.setFont(subFont);
    p.setPen(QColor(148, 163, 184));
    p.drawText(QRectF(14, 88, 118, 18), Qt::AlignLeft | Qt::AlignVCenter,
               QString("PCH: %1°C").arg(telemetry_.pch_temp));
    p.drawText(QRectF(138, 88, 118, 18), Qt::AlignLeft | Qt::AlignVCenter,
               QString("NVMe: %1°C").arg(telemetry_.nvme_temp));
    p.drawText(QRectF(14, 108, 118, 18), Qt::AlignLeft | Qt::AlignVCenter,
               QString("Board: %1°C").arg(telemetry_.acpi_temp));
    p.drawText(QRectF(138, 108, 118, 18), Qt::AlignLeft | Qt::AlignVCenter,
               QString("Wi-Fi: %1°C").arg(telemetry_.wifi_temp));

    p.setPen(QPen(QColor(255, 255, 255, 26), 1));
    p.drawLine(14, 134, width() - 14, 134);

    int y = 142;
    p.setFont(titleFont);
    p.setPen(QColor(226, 232, 240));
    p.drawText(QRectF(14, y, width() - 28, 16), Qt::AlignLeft | Qt::AlignVCenter,
               "Antigravity Usage");
    y += 20;

    if (agy_groups_.isEmpty()) {
        p.setFont(subFont);
        p.setPen(QColor(148, 163, 184));
        p.drawText(QRectF(14, y, width() - 28, 20), Qt::AlignLeft | Qt::AlignVCenter, agy_status_);
        return;
    }

    for (const auto& g : agy_groups_) {
        p.setFont(titleFont);
        p.setPen(QColor(203, 213, 225));
        p.drawText(QRectF(14, y, width() - 28, 16), Qt::AlignLeft | Qt::AlignVCenter, g.name);
        y += 18;

        for (const auto& b : g.buckets) {
            p.setFont(subFont);
            p.setPen(QColor(148, 163, 184));
            QString leftText = b.resets_in.isEmpty()
                ? b.label
                : QString("%1 (%2)").arg(b.label, b.resets_in);
            p.drawText(QRectF(14, y, width() - 96, 18), Qt::AlignLeft | Qt::AlignVCenter, leftText);

            p.setPen(QColor(226, 232, 240));
            p.drawText(QRectF(width() - 84, y, 48, 18), Qt::AlignRight | Qt::AlignVCenter,
                       QString("%1%").arg(b.percent));

            draw_ring(p, QPointF(width() - 22, y + 9), 6.5, b.percent);
            y += 20;
        }
        y += 4;
    }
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
