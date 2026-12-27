#pragma once

#include "../common/ec_protocol.hpp"
#include <QColor>
#include <QWidget>

class FanCurveWidget : public QWidget {
    Q_OBJECT

public:
    explicit FanCurveWidget(const QColor& accent, QWidget* parent = nullptr);

    void setCurve(const msifan::FanCurve& curve);
    msifan::FanCurve curve() const { return curve_; }
    void setCurrentTemp(int temp_c);

signals:
    void curveChanged(const msifan::FanCurve& curve);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    QRectF plotRect() const;
    QPointF pointToScreen(int temp_c, int speed_pct) const;
    int screenToTemp(double x) const;
    int screenToSpeed(double y) const;
    QPointF controlPointScreen(int index) const; // index 0..6
    int hitTestPoint(const QPointF& pos) const;

    msifan::FanCurve curve_;
    QColor accent_;
    int current_temp_ = -1;
    int active_idx_ = -1;
    int hover_idx_ = -1;
};
