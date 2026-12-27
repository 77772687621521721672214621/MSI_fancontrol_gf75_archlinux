#pragma once

#include <QColor>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

namespace msifan {

inline QPixmap render_fan_pixmap(int size, double angle_deg, bool spinning, const QColor& color) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);

    const double cx = size / 2.0;
    const double cy = size / 2.0;
    const double r  = size * 0.44;

    QColor ringColor = color;
    ringColor.setAlpha(spinning ? 230 : 120);
    p.setPen(QPen(ringColor, std::max(1.5, size * 0.06)));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(cx, cy), r, r);

    p.save();
    p.translate(cx, cy);
    p.rotate(angle_deg);

    QColor bladeColor = color;
    bladeColor.setAlpha(spinning ? 245 : 130);
    p.setPen(Qt::NoPen);
    p.setBrush(bladeColor);

    // 5 curved fan blades
    for (int i = 0; i < 5; ++i) {
        p.save();
        p.rotate(i * 72.0);
        QPainterPath blade;
        blade.moveTo(0, -r * 0.18);
        blade.cubicTo(r * 0.45, -r * 0.25, r * 0.80, -r * 0.55, r * 0.72, -r * 0.05);
        blade.cubicTo(r * 0.55, r * 0.25, r * 0.20, r * 0.18, 0, r * 0.10);
        blade.closeSubpath();
        p.drawPath(blade);
        p.restore();
    }

    // Center hub
    p.setBrush(ringColor);
    p.drawEllipse(QPointF(0, 0), r * 0.22, r * 0.22);
    p.restore();

    return pm;
}

inline QIcon render_fan_icon(double angle_deg, bool spinning) {
    QColor col = spinning ? QColor(56, 189, 248) : QColor(148, 163, 184);
    return QIcon(render_fan_pixmap(32, angle_deg, spinning, col));
}

} // namespace msifan
