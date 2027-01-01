#include "FanCurveWidget.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

namespace {
constexpr int TEMP_MIN = 30;
constexpr int TEMP_MAX = 100;
constexpr int SPEED_MIN = 0;
constexpr int SPEED_MAX = 100;
constexpr int MARGIN_L = 48;
constexpr int MARGIN_R = 20;
constexpr int MARGIN_T = 20;
constexpr int MARGIN_B = 34;
} // namespace

FanCurveWidget::FanCurveWidget(const QColor& accent, QWidget* parent)
    : QWidget(parent), accent_(accent) {
    setMinimumSize(460, 260);
    setMouseTracking(true);
}

void FanCurveWidget::setCurve(const msifan::FanCurve& curve) {
    curve_ = curve;
    curve_.sanitize();
    update();
}

void FanCurveWidget::setCurrentTemp(int temp_c) {
    if (current_temp_ != temp_c) {
        current_temp_ = temp_c;
        update();
    }
}

QRectF FanCurveWidget::plotRect() const {
    return QRectF(MARGIN_L, MARGIN_T,
                  std::max(10.0, static_cast<double>(width() - MARGIN_L - MARGIN_R)),
                  std::max(10.0, static_cast<double>(height() - MARGIN_T - MARGIN_B)));
}

QPointF FanCurveWidget::pointToScreen(int temp_c, int speed_pct) const {
    QRectF r = plotRect();
    double tx = static_cast<double>(temp_c - TEMP_MIN) / (TEMP_MAX - TEMP_MIN);
    double sy = static_cast<double>(speed_pct - SPEED_MIN) / (SPEED_MAX - SPEED_MIN);
    return QPointF(r.left() + tx * r.width(), r.bottom() - sy * r.height());
}

int FanCurveWidget::screenToTemp(double x) const {
    QRectF r = plotRect();
    double tx = std::clamp((x - r.left()) / r.width(), 0.0, 1.0);
    return static_cast<int>(std::lround(TEMP_MIN + tx * (TEMP_MAX - TEMP_MIN)));
}

int FanCurveWidget::screenToSpeed(double y) const {
    QRectF r = plotRect();
    double sy = std::clamp((r.bottom() - y) / r.height(), 0.0, 1.0);
    return static_cast<int>(std::lround(SPEED_MIN + sy * (SPEED_MAX - SPEED_MIN)));
}

QPointF FanCurveWidget::controlPointScreen(int index) const {
    if (index == 0) {
        return pointToScreen(TEMP_MIN, curve_.speeds[0]);
    }
    return pointToScreen(curve_.temps[index - 1], curve_.speeds[index]);
}

int FanCurveWidget::hitTestPoint(const QPointF& pos) const {
    int best = -1;
    double best_dist = 14.0;
    for (int i = 0; i < 7; ++i) {
        QPointF p = controlPointScreen(i);
        double d = std::hypot(pos.x() - p.x(), pos.y() - p.y());
        if (d < best_dist) {
            best_dist = d;
            best = i;
        }
    }
    return best;
}

void FanCurveWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    QRectF r = plotRect();
    const QColor bg = palette().color(QPalette::Base);
    const QColor fg = palette().color(QPalette::Text);
    QColor gridColor = fg;
    gridColor.setAlpha(32);

    p.fillRect(rect(), palette().color(QPalette::Window));
    if (!isEnabled()) {
        p.setOpacity(0.45);
    }
    p.setPen(QPen(gridColor, 1));
    p.setBrush(bg);
    p.drawRoundedRect(r, 6, 6);

    // Grid & labels
    QFont labelFont = font();
    labelFont.setPointSize(std::max(8, labelFont.pointSize() - 1));
    p.setFont(labelFont);

    for (int s = 0; s <= 100; s += 20) {
        QPointF pt = pointToScreen(TEMP_MIN, s);
        p.setPen(QPen(gridColor, 1, Qt::DashLine));
        p.drawLine(QPointF(r.left(), pt.y()), QPointF(r.right(), pt.y()));
        p.setPen(fg);
        p.drawText(QRectF(4, pt.y() - 9, MARGIN_L - 10, 18),
                   Qt::AlignRight | Qt::AlignVCenter, QString::number(s) + "%");
    }

    for (int t = 30; t <= 100; t += 10) {
        QPointF pt = pointToScreen(t, 0);
        p.setPen(QPen(gridColor, 1, Qt::DashLine));
        p.drawLine(QPointF(pt.x(), r.top()), QPointF(pt.x(), r.bottom()));
        p.setPen(fg);
        p.drawText(QRectF(pt.x() - 18, r.bottom() + 6, 36, 20),
                   Qt::AlignHCenter | Qt::AlignTop, QString::number(t) + "°");
    }

    // Stepped EC curve path + smooth fill
    QPainterPath stepPath;
    QPointF p0 = controlPointScreen(0);
    stepPath.moveTo(p0);
    for (int i = 1; i < 7; ++i) {
        QPointF pi = controlPointScreen(i);
        stepPath.lineTo(pi.x(), stepPath.currentPosition().y());
        stepPath.lineTo(pi);
    }
    stepPath.lineTo(pointToScreen(TEMP_MAX, curve_.speeds[6]));

    QPainterPath fillPath = stepPath;
    fillPath.lineTo(r.right(), r.bottom());
    fillPath.lineTo(r.left(), r.bottom());
    fillPath.closeSubpath();

    QColor fillCol = accent_;
    fillCol.setAlpha(45);
    p.fillPath(fillPath, fillCol);

    p.setPen(QPen(accent_, 2.5));
    p.setBrush(Qt::NoBrush);
    p.drawPath(stepPath);

    // Live temperature line
    if (current_temp_ > 0) {
        int clamped_t = std::clamp(current_temp_, TEMP_MIN, TEMP_MAX);
        double lx = pointToScreen(clamped_t, 0).x();
        QColor liveCol(245, 158, 11);
        p.setPen(QPen(liveCol, 1.8, Qt::DashDotLine));
        p.drawLine(QPointF(lx, r.top()), QPointF(lx, r.bottom()));
    }

    // Control points
    for (int i = 0; i < 7; ++i) {
        QPointF pt = controlPointScreen(i);
        bool active = (i == active_idx_ || i == hover_idx_);
        double radius = active ? 7.5 : 5.5;
        p.setPen(QPen(bg, 2));
        p.setBrush(active ? accent_.lighter(120) : accent_);
        p.drawEllipse(pt, radius, radius);
    }

    // Tooltip badge for hovered/active point
    int show_idx = (active_idx_ >= 0) ? active_idx_ : hover_idx_;
    if (show_idx >= 0) {
        int t = (show_idx == 0) ? TEMP_MIN : curve_.temps[show_idx - 1];
        int s = curve_.speeds[show_idx];
        QString label = (show_idx == 0)
            ? QString("<%1°C → %2%").arg(curve_.temps[0]).arg(s)
            : QString("%1°C → %2%").arg(t).arg(s);
        QPointF pt = controlPointScreen(show_idx);
        QRectF badge(std::clamp(pt.x() - 42, r.left() + 4, r.right() - 88),
                     std::max(r.top() + 4, pt.y() - 32), 84, 22);
        QColor badgeBg = palette().color(QPalette::ToolTipBase);
        badgeBg.setAlpha(230);
        p.setPen(QPen(accent_, 1));
        p.setBrush(badgeBg);
        p.drawRoundedRect(badge, 4, 4);
        p.setPen(palette().color(QPalette::ToolTipText));
        p.drawText(badge, Qt::AlignCenter, label);
    }

    if (!isEnabled()) {
        p.setOpacity(1.0);
        p.setPen(fg);
        p.drawText(r, Qt::AlignCenter, "Switch Fan Mode to Custom Curve (Advanced) to edit");
    }
}

void FanCurveWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        active_idx_ = hitTestPoint(event->position());
        update();
    }
}

void FanCurveWidget::mouseMoveEvent(QMouseEvent* event) {
    if (active_idx_ >= 0) {
        int new_speed = std::clamp(screenToSpeed(event->position().y()), 0, 100);
        curve_.speeds[active_idx_] = static_cast<uint8_t>(new_speed);

        if (active_idx_ > 0) {
            int idx = active_idx_ - 1;
            int min_t = (idx == 0) ? 32 : std::min(95, static_cast<int>(curve_.temps[idx - 1]) + 2);
            int max_t = (idx == 5) ? 95 : std::max(min_t, static_cast<int>(curve_.temps[idx + 1]) - 2);
            int new_temp = std::clamp(screenToTemp(event->position().x()), min_t, max_t);
            curve_.temps[idx] = static_cast<uint8_t>(new_temp);
        }
        update();
        emit curveChanged(curve_);
    } else {
        int h = hitTestPoint(event->position());
        if (h != hover_idx_) {
            hover_idx_ = h;
            setCursor(hover_idx_ >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
            update();
        }
    }
}

void FanCurveWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && active_idx_ >= 0) {
        active_idx_ = -1;
        update();
    }
}

void FanCurveWidget::leaveEvent(QEvent*) {
    if (hover_idx_ >= 0 && active_idx_ < 0) {
        hover_idx_ = -1;
        setCursor(Qt::ArrowCursor);
        update();
    }
}
