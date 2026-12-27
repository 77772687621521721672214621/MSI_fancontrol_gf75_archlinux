#pragma once

#include "../common/ec_protocol.hpp"
#include <QVector>
#include <QWidget>

class MonitoringWidget : public QWidget {
    Q_OBJECT

public:
    explicit MonitoringWidget(QWidget* parent = nullptr);

    void pushTelemetry(const msifan::Telemetry& t);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    struct Sample {
        int cpu_temp = 0;
        int gpu_temp = 0;
        int cpu_rpm  = 0;
        int gpu_rpm  = 0;
        int cpu_mhz  = 0;
        int cpu_load = 0;
    };

    void readSystemStats(int& out_mhz, int& out_cpu_load, int& out_ram_pct,
                         double& out_ram_used_gb, double& out_ram_tot_gb,
                         double& out_swap_used_gb, double& out_swap_tot_gb);
    void drawGraph(QPainter& p, const QRectF& r, const QString& title,
                   const QColor& col1, const QString& label1, const QVector<int>& v1,
                   const QColor& col2, const QString& label2, const QVector<int>& v2,
                   int y_max, const QString& unit);

    QVector<Sample> history_;
    msifan::Telemetry last_t_;
    int min_cpu_ = 999, max_cpu_ = 0;
    int min_gpu_ = 999, max_gpu_ = 0;
    int ram_pct_ = 0;
    double ram_used_gb_ = 0.0, ram_tot_gb_ = 0.0;
    double swap_used_gb_ = 0.0, swap_tot_gb_ = 0.0;

    unsigned long long prev_idle_ = 0;
    unsigned long long prev_total_ = 0;
};
