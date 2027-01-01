#include "DesktopWidget.hpp"
#include "FanIcon.hpp"

#include <QContextMenuEvent>
#include <QDateTime>
#include <QDir>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMargins>
#include <QMenu>
#include <QMouseEvent>
#include <QMoveEvent>
#include <QPainter>
#include <QProcess>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QWindow>
#include <algorithm>
#include <cmath>

#ifdef HAVE_LAYER_SHELL_QT
#include <LayerShellQt/Window>
#endif

namespace {

QString quotaCli(const QString& name) {
    auto bin = QStandardPaths::findExecutable(name, {QDir::homePath() + "/.local/share/msifan/bin"});
    return bin.isEmpty() ? QStandardPaths::findExecutable(name) : bin;
}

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
    : QWidget(parent, Qt::FramelessWindowHint | Qt::WindowStaysOnBottomHint) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setWindowTitle("MSI Fan Widget");
    setFixedSize(268, 292);

    QSettings s("msifan", "msifan-gui");
    layer_top_ = std::max(0, s.value("widget_margin_top", 16).toInt());
    layer_right_ = std::max(0, s.value("widget_margin_right", 16).toInt());

#ifdef HAVE_LAYER_SHELL_QT
    if (QGuiApplication::platformName().startsWith("wayland")) {
        using_layer_shell_ = true;
        configureLayerShell();
    }
#endif

    if (!using_layer_shell_) {
        setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnBottomHint | Qt::Tool);
        QPoint saved = s.value("widget_pos", QPoint(1636, 16)).toPoint();
        // Clamp saved position onto an active screen so the widget never gets lost off-screen
        bool on_screen = false;
        for (QScreen* scr : QGuiApplication::screens()) {
            if (scr->availableGeometry().contains(saved + QPoint(40, 40))) {
                on_screen = true;
                break;
            }
        }
        if (on_screen) {
            move(saved);
        } else if (QScreen* primary = QGuiApplication::primaryScreen()) {
            QRect g = primary->availableGeometry();
            move(g.right() - width() - 16, g.top() + 16);
        } else {
            move(40, 40);
        }
    }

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

    codex_ = new QProcess(this);
    codex_->setWorkingDirectory(QDir::homePath());
    connect(codex_, &QProcess::started, this, [this] {
        codex_->write(R"({"id":1,"method":"initialize","params":{"clientInfo":{"name":"msifan","version":"1.0"}}})" "\n");
    });
    connect(codex_, &QProcess::readyReadStandardOutput, this, &DesktopWidget::readCodex);
    connect(codex_, &QProcess::finished, this, [this] {
        if (!codex_received_) codex_limits_.clear();
    });
    connect(codex_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) codex_limits_.clear();
    });
    for (auto* proc : {agy_proc_, codex_}) {
        auto* timeout = new QTimer(proc);
        timeout->setSingleShot(true);
        connect(proc, &QProcess::started, timeout, [timeout] { timeout->start(20000); });
        connect(timeout, &QTimer::timeout, proc, &QProcess::kill);
        connect(proc, &QProcess::finished, timeout, &QTimer::stop);
        connect(proc, &QProcess::finished, this, &DesktopWidget::resizeCard);
        connect(proc, &QProcess::errorOccurred, this, &DesktopWidget::resizeCard);
    }
    agy_timer_ = new QTimer(this);
    agy_timer_->setInterval(90000);
    connect(agy_timer_, &QTimer::timeout, this, &DesktopWidget::refreshQuotas);
    show_limits_ = s.value("show_limits", QDir(QDir::homePath() + "/.local/share/msifan/bin").exists()).toBool();
    resizeCard();
    agy_timer_->start();

}

void DesktopWidget::resizeCard() {
    int h = 142 + 20 + (agy_groups_.isEmpty() ? 20 : 0);
    for (const auto& g : agy_groups_) h += 22 + 20 * g.buckets.size();
    h += 14 + 20 + 20 * std::max<qsizetype>(1, codex_limits_.size()) + 12;
    setFixedSize(268, show_limits_ ? h : 140);
    update();
}

void DesktopWidget::refreshQuotas() {
    if (!isVisible() || !show_limits_) return;
    fetchAgyUsage();
    if (codex_->state() != QProcess::NotRunning) return;
    QString bin = quotaCli("codex");
    if (bin.isEmpty())
        bin = QStandardPaths::findExecutable("codex", {QDir::homePath() + "/.local/bin"});
    if (bin.isEmpty()) {
        codex_limits_.clear();
        codex_status_ = "codex CLI not found";
        resizeCard();
        return;
    }
    codex_status_ = "Check codex login";
    codex_received_ = false;
    codex_->start(bin, {"app-server"});
}

void DesktopWidget::readCodex() {
    while (codex_->canReadLine()) {
        auto msg = QJsonDocument::fromJson(codex_->readLine()).object();
        int id = msg["id"].toInt();
        if (id == 1 && msg.contains("result")) {
            codex_->write(R"({"method":"initialized"})" "\n"
                          R"({"id":2,"method":"account/rateLimits/read","params":{}})" "\n");
            continue;
        }
        if (id != 2 && id != 1) continue;
        codex_received_ = true;
        codex_->closeWriteChannel();
        auto result = msg["result"].toObject();
        auto limits = result["rateLimitsByLimitId"].toObject()["codex"].toObject();
        if (limits.isEmpty()) limits = result["rateLimits"].toObject();
        codex_limits_.clear();
        for (auto key : {"primary", "secondary"}) {
            auto w = limits[key].toObject();
            double used = w["usedPercent"].toDouble(-1);
            if (used < 0 || used > 100) continue;
            int minutes = w["windowDurationMins"].toInt();
            QuotaBucket b;
            if (minutes == 10080) b.label = "Weekly limit";
            else if (minutes <= 0) b.label = QString::fromLatin1(key);
            else if (minutes % 60 == 0) b.label = QString("%1h limit").arg(minutes / 60);
            else b.label = QString("%1m limit").arg(minutes);
            b.percent = std::lround(100 - used);
            auto reset = w["resetsAt"].toInteger();
            if (reset > 0)
                b.resets_in = format_reset_delta(QDateTime::fromSecsSinceEpoch(reset).toUTC().toString(Qt::ISODate));
            codex_limits_.append(b);
        }
        resizeCard();
    }
}

void DesktopWidget::fetchAgyUsage() {
    if (agy_proc_->state() != QProcess::NotRunning) return;
    QString bin = quotaCli("agy");
    if (bin.isEmpty()) {
        const QString home = QDir::homePath();
        bin = QStandardPaths::findExecutable("agy", {
            home + "/.gemini/antigravity/bin",
            home + "/.local/bin",
            "/usr/local/bin",
            "/usr/bin"
        });
    }
    if (bin.isEmpty()) {
        agy_groups_.clear();
        agy_status_ = "agy CLI not found";
        if (isVisible()) update();
        return;
    }
    agy_proc_->start(bin, {"usage", "--json"});
}

void DesktopWidget::onAgyFinished(int exitCode) {
    agy_groups_.clear();
    agy_status_ = "Quota unavailable";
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
            QuotaBucket b;
            QString w = bObj["window"].toString();
            b.label = (w == "weekly") ? "Weekly limit" : "5h limit";
            double frac = bObj["remaining_fraction"].toDouble(-1);
            if (frac < 0 || frac > 1) continue;
            b.percent = std::clamp(static_cast<int>(std::lround(frac * 100.0)), 0, 100);
            b.resets_in = format_reset_delta(bObj["reset_time"].toString());
            g.buckets.push_back(b);
        }
        if (!g.buckets.isEmpty()) parsed.push_back(g);
    }
    agy_groups_ = parsed;
    if (isVisible()) update();
}

void DesktopWidget::configureLayerShell() {
#ifdef HAVE_LAYER_SHELL_QT
    if (!using_layer_shell_) return;
    winId();
    if (QWindow* win = windowHandle()) {
        if (auto* lsw = LayerShellQt::Window::get(win)) {
            lsw->setLayer(LayerShellQt::Window::LayerBottom);
            lsw->setAnchors(LayerShellQt::Window::Anchors(
                LayerShellQt::Window::AnchorTop | LayerShellQt::Window::AnchorRight));
            lsw->setExclusiveZone(0);
            lsw->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
            lsw->setActivateOnShow(false);
            // KWin exempts docks from Show Desktop. LayerBottom keeps the widget below apps.
            lsw->setScope("dock");
            lsw->setMargins(QMargins(0, layer_top_, layer_right_, 0));
        }
    }
#endif
}

void DesktopWidget::updateTelemetry(const msifan::Telemetry& t) {
    daemon_offline_ = false;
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

void DesktopWidget::setDaemonOffline(bool offline) {
    if (daemon_offline_ == offline) return;
    daemon_offline_ = offline;
    if (offline) {
        anim_timer_->stop();
    }
    if (isVisible()) update();
}

void DesktopWidget::showEvent(QShowEvent* event) {
    configureLayerShell();
    QWidget::showEvent(event);
    QTimer::singleShot(100, this, &DesktopWidget::refreshQuotas);
    if (!daemon_offline_ && (telemetry_.cpu_rpm > 0 || telemetry_.gpu_rpm > 0)) {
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
    p.setPen(daemon_offline_ ? QColor(248, 113, 113) : QColor(226, 232, 240));
    QString modeText = daemon_offline_ ? QStringLiteral("offline")
                                       : QString::fromUtf8(msifan::fan_mode_to_str(telemetry_.ec_mode));
    p.drawText(QRectF(14, 10, width() - 28, 18), Qt::AlignLeft | Qt::AlignVCenter,
               QString("MSI Fan  •  %1").arg(modeText));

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
    if (!show_limits_) return;
    p.drawLine(14, 134, width() - 14, 134);

    int y = 142;
    p.setFont(titleFont);
    p.setPen(QColor(226, 232, 240));
    p.drawText(QRectF(14, y, width() - 28, 16), Qt::AlignLeft | Qt::AlignVCenter,
               "Antigravity Usage");
    y += 20;

    auto drawLimits = [&](const QVector<QuotaBucket>& buckets, const QString& status) {
        if (buckets.isEmpty()) {
            p.setFont(subFont);
            p.setPen(QColor(148, 163, 184));
            p.drawText(QRectF(14, y, width() - 28, 20), Qt::AlignVCenter, status);
            y += 20;
        }
        for (const auto& b : buckets) {
            p.setFont(subFont);
            p.setPen(QColor(148, 163, 184));
            QString leftText = b.resets_in.isEmpty()
                ? b.label
                : QString("%1 (%2)").arg(b.label, b.resets_in);
            p.drawText(QRectF(14, y, width() - 96, 18), Qt::AlignLeft | Qt::AlignVCenter,
                       p.fontMetrics().elidedText(leftText, Qt::ElideRight, width() - 96));

            p.setPen(QColor(226, 232, 240));
            p.drawText(QRectF(width() - 84, y, 48, 18), Qt::AlignRight | Qt::AlignVCenter,
                       QString("%1%").arg(b.percent));

            draw_ring(p, QPointF(width() - 22, y + 9), 6.5, b.percent);
            y += 20;
        }
    };
    if (agy_groups_.isEmpty()) drawLimits({}, agy_status_);
    for (const auto& g : agy_groups_) {
        p.setFont(titleFont);
        p.setPen(QColor(203, 213, 225));
        p.drawText(QRectF(14, y, width() - 28, 16), Qt::AlignVCenter, g.name);
        y += 18;
        drawLimits(g.buckets, {});
        y += 4;
    }
    p.setPen(QColor(255, 255, 255, 26));
    p.drawLine(14, y + 5, width() - 14, y + 5);
    y += 14;
    p.setFont(titleFont);
    p.setPen(QColor(226, 232, 240));
    p.drawText(QRectF(14, y, width() - 28, 16), Qt::AlignVCenter, "ChatGPT • Codex Usage");
    y += 20;
    drawLimits(codex_limits_, codex_status_);
}

void DesktopWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        if (using_layer_shell_) {
            dragging_ = true;
            drag_offset_ = event->position().toPoint();
            return;
        }
        if (windowHandle() && windowHandle()->startSystemMove()) {
            return;
        }
        dragging_ = true;
        drag_offset_ = event->globalPosition().toPoint() - frameGeometry().topLeft();
    }
}

void DesktopWidget::mouseMoveEvent(QMouseEvent* event) {
    if (!dragging_) return;
#ifdef HAVE_LAYER_SHELL_QT
    if (using_layer_shell_) {
        QPoint cur = event->position().toPoint();
        int dx = cur.x() - drag_offset_.x();
        int dy = cur.y() - drag_offset_.y();
        if (dx == 0 && dy == 0) return;

        int max_right = 1600;
        int max_top = 900;
        if (QScreen* scr = screen() ? screen() : QGuiApplication::primaryScreen()) {
            QRect g = scr->availableGeometry();
            max_right = std::max(0, g.width() - width());
            max_top = std::max(0, g.height() - height());
        }
        layer_right_ = std::clamp(layer_right_ - dx, 0, max_right);
        layer_top_ = std::clamp(layer_top_ + dy, 0, max_top);
        if (QWindow* win = windowHandle()) {
            if (auto* lsw = LayerShellQt::Window::get(win)) {
                lsw->setMargins(QMargins(0, layer_top_, layer_right_, 0));
                win->requestUpdate();
            }
        }
        return;
    }
#endif
    move(event->globalPosition().toPoint() - drag_offset_);
}

void DesktopWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && dragging_) {
        dragging_ = false;
        QSettings s("msifan", "msifan-gui");
        if (using_layer_shell_) {
            s.setValue("widget_margin_top", layer_top_);
            s.setValue("widget_margin_right", layer_right_);
        } else {
            s.setValue("widget_pos", pos());
        }
    }
}

void DesktopWidget::moveEvent(QMoveEvent* event) {
    QWidget::moveEvent(event);
    if (!using_layer_shell_ && isVisible()) {
        QSettings s("msifan", "msifan-gui");
        s.setValue("widget_pos", pos());
    }
}

void DesktopWidget::contextMenuEvent(QContextMenuEvent* event) {
    QMenu menu(this);
    menu.addAction("Open MSI Fan Control", this, [this]() {
        emit openMainWindowRequested();
    });
    auto* limits = menu.addAction("Show usage limits");
    limits->setCheckable(true);
    limits->setChecked(show_limits_);
    connect(limits, &QAction::toggled, this, [this](bool enabled) {
        show_limits_ = enabled;
        QSettings("msifan", "msifan-gui").setValue("show_limits", enabled);
        resizeCard();
        refreshQuotas();
    });
    if (show_limits_) menu.addAction("Refresh limits", this, &DesktopWidget::refreshQuotas);
    menu.addAction("Hide Widget", this, [this]() {
        emit hideWidgetRequested();
    });
    menu.exec(event->globalPos());
}

void DesktopWidget::mouseDoubleClickEvent(QMouseEvent*) {
    emit openMainWindowRequested();
}
