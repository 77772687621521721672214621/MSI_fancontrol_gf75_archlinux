#include "MonitoringWidget.hpp"

#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>

namespace {
constexpr int MAX_SAMPLES = 60;
} // namespace

MonitoringWidget::MonitoringWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(460, 260);
}

void MonitoringWidget::readSystemStats(int& out_mhz, int& out_cpu_load, int& out_ram_pct,
                                       double& out_ram_used_gb, double& out_ram_tot_gb,
                                       double& out_swap_used_gb, double& out_swap_tot_gb) {
    // Average CPU frequency across online cores
    long long sum_khz = 0;
    int count = 0;
    for (int i = 0; i < 64; ++i) {
        std::ifstream f("/sys/devices/system/cpu/cpu" + std::to_string(i) + "/cpufreq/scaling_cur_freq");
        long long khz = 0;
        if (f >> khz) {
            sum_khz += khz;
            ++count;
        } else {
            break;
        }
    }
    out_mhz = (count > 0) ? static_cast<int>(sum_khz / count / 1000) : 0;

    // CPU utilization from /proc/stat
    out_cpu_load = 0;
    {
        std::ifstream f("/proc/stat");
        std::string cpu_lbl;
        unsigned long long user = 0, nice = 0, sys = 0, idle = 0, iowait = 0, irq = 0, softirq = 0, steal = 0;
        if (f >> cpu_lbl >> user >> nice >> sys >> idle >> iowait >> irq >> softirq >> steal) {
            unsigned long long cur_idle = idle + iowait;
            unsigned long long cur_total = user + nice + sys + cur_idle + irq + softirq + steal;
            if (prev_total_ > 0 && cur_total > prev_total_) {
                unsigned long long d_total = cur_total - prev_total_;
                unsigned long long d_idle = cur_idle - prev_idle_;
                out_cpu_load = static_cast<int>(std::clamp<long long>(
                    100LL * static_cast<long long>(d_total - d_idle) / static_cast<long long>(d_total), 0, 100));
            }
            prev_idle_ = cur_idle;
            prev_total_ = cur_total;
        }
    }

    // RAM & Swap from /proc/meminfo (line-by-line so unitless lines never break parsing)
    long long mem_tot_kb = 0, mem_avail_kb = 0, swap_tot_kb = 0, swap_free_kb = 0;
    {
        std::ifstream f("/proc/meminfo");
        std::string line;
        while (std::getline(f, line)) {
            std::istringstream iss(line);
            std::string key;
            long long val = 0;
            if (!(iss >> key >> val)) continue;
            if (key == "MemTotal:") mem_tot_kb = val;
            else if (key == "MemAvailable:") mem_avail_kb = val;
            else if (key == "SwapTotal:") swap_tot_kb = val;
            else if (key == "SwapFree:") swap_free_kb = val;
        }
    }
    out_ram_tot_gb = mem_tot_kb / (1024.0 * 1024.0);
    out_ram_used_gb = std::max(0LL, mem_tot_kb - mem_avail_kb) / (1024.0 * 1024.0);
    out_ram_pct = (mem_tot_kb > 0) ? static_cast<int>((mem_tot_kb - mem_avail_kb) * 100 / mem_tot_kb) : 0;
    out_swap_tot_gb = swap_tot_kb / (1024.0 * 1024.0);
    out_swap_used_gb = std::max(0LL, swap_tot_kb - swap_free_kb) / (1024.0 * 1024.0);
}

void MonitoringWidget::pushTelemetry(const msifan::Telemetry& t) {
    last_t_ = t;
    if (t.cpu_temp > 0) {
        min_cpu_ = std::min(min_cpu_, t.cpu_temp);
        max_cpu_ = std::max(max_cpu_, t.cpu_temp);
    }
    if (t.gpu_temp > 0) {
        min_gpu_ = std::min(min_gpu_, t.gpu_temp);
        max_gpu_ = std::max(max_gpu_, t.gpu_temp);
    }

    Sample s;
    s.cpu_temp = t.cpu_temp;
    s.gpu_temp = t.gpu_temp;
    s.cpu_rpm  = t.cpu_rpm;
    s.gpu_rpm  = t.gpu_rpm;
    readSystemStats(s.cpu_mhz, s.cpu_load, ram_pct_, ram_used_gb_, ram_tot_gb_, swap_used_gb_, swap_tot_gb_);

    history_.push_back(s);
    if (history_.size() > MAX_SAMPLES) {
        history_.removeFirst();
    }
    if (isVisible()) update();
}

void MonitoringWidget::drawGraph(QPainter& p, const QRectF& r, const QString& title,
                                 const QColor& col1, const QString& label1, const QVector<int>& v1,
                                 const QColor& col2, const QString& label2, const QVector<int>& v2,
                                 int y_max, const QString& unit) {
    const QColor bg = palette().color(QPalette::Base);
    const QColor fg = palette().color(QPalette::Text);
    QColor gridCol = fg;
    gridCol.setAlpha(28);

    p.setPen(QPen(gridCol, 1));
    p.setBrush(bg);
    p.drawRoundedRect(r, 6, 6);

    QFont f = font();
    f.setPointSize(std::max(8, f.pointSize() - 1));
    p.setFont(f);

    // Header inside graph
    p.setPen(fg);
    p.drawText(QRectF(r.left() + 8, r.top() + 4, r.width() * 0.45, 16),
               Qt::AlignLeft | Qt::AlignVCenter, title);
    p.setPen(col1);
    p.drawText(QRectF(r.left() + r.width() * 0.45, r.top() + 4, r.width() * 0.27, 16),
               Qt::AlignRight | Qt::AlignVCenter, label1);
    p.setPen(col2);
    p.drawText(QRectF(r.left() + r.width() * 0.72, r.top() + 4, r.width() * 0.26 - 8, 16),
               Qt::AlignRight | Qt::AlignVCenter, label2);

    QRectF plot(r.left() + 34, r.top() + 24, r.width() - 42, r.height() - 32);
    if (plot.width() <= 10 || plot.height() <= 10) return;

    for (int k = 0; k <= 2; ++k) {
        double y = plot.bottom() - (k / 2.0) * plot.height();
        p.setPen(QPen(gridCol, 1, Qt::DashLine));
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        p.setPen(fg);
        p.drawText(QRectF(r.left() + 2, y - 8, 30, 16),
                   Qt::AlignRight | Qt::AlignVCenter,
                   QString::number(y_max * k / 2) + unit);
    }

    auto drawSeries = [&](const QVector<int>& vals, const QColor& col) {
        if (vals.size() < 2) return;
        QPainterPath path;
        int offset = MAX_SAMPLES - vals.size();
        for (int i = 0; i < vals.size(); ++i) {
            double x = plot.left() + (static_cast<double>(offset + i) / (MAX_SAMPLES - 1)) * plot.width();
            double norm = std::clamp(static_cast<double>(vals[i]) / y_max, 0.0, 1.0);
            double y = plot.bottom() - norm * plot.height();
            if (i == 0) path.moveTo(x, y);
            else path.lineTo(x, y);
        }
        p.setPen(QPen(col, 2.0));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
    };

    drawSeries(v1, col1);
    drawSeries(v2, col2);
}

void MonitoringWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.fillRect(rect(), palette().color(QPalette::Window));

    QVector<int> cpu_t, gpu_t, cpu_r, gpu_r;
    for (const auto& s : history_) {
        cpu_t.push_back(s.cpu_temp);
        gpu_t.push_back(s.gpu_temp);
        cpu_r.push_back(s.cpu_rpm);
        gpu_r.push_back(s.gpu_rpm);
    }

    int cur_mhz = history_.isEmpty() ? 0 : history_.back().cpu_mhz;
    int cur_load = history_.isEmpty() ? 0 : history_.back().cpu_load;

    const double pad = 6.0;
    const double info_h = 44.0;
    const double gh = std::max(70.0, (height() - info_h - pad * 3) / 2.0);

    QRectF g1(pad, pad, width() - pad * 2, gh);
    QRectF g2(pad, pad * 2 + gh, width() - pad * 2, gh);

    int max_rpm_seen = 6000;
    for (int r : cpu_r) max_rpm_seen = std::max(max_rpm_seen, r);
    for (int r : gpu_r) max_rpm_seen = std::max(max_rpm_seen, r);
    int rpm_ymax = ((max_rpm_seen + 999) / 1000) * 1000;

    drawGraph(p, g1, "Temperatures (90s)",
              QColor(59, 130, 246), QString("CPU %1°C").arg(last_t_.cpu_temp), cpu_t,
              QColor(16, 185, 129), QString("GPU %1°C").arg(last_t_.gpu_temp), gpu_t,
              100, "°");

    drawGraph(p, g2, "Fan Speed (90s)",
              QColor(59, 130, 246), QString("CPU %1").arg(last_t_.cpu_rpm), cpu_r,
              QColor(16, 185, 129), QString("GPU %1").arg(last_t_.gpu_rpm), gpu_r,
              rpm_ymax, "");

    // Bottom live stats strip
    QRectF bar(pad, g2.bottom() + pad, width() - pad * 2, info_h - pad);
    p.setPen(Qt::NoPen);
    p.setBrush(palette().color(QPalette::Base));
    p.drawRoundedRect(bar, 6, 6);

    QFont f = font();
    f.setPointSize(std::max(8, f.pointSize() - 1));
    p.setFont(f);
    p.setPen(palette().color(QPalette::Text));

    QString line1 = QString("CPU: %1%  @ %2 MHz   |   Min/Max CPU: %3/%4°C   |   GPU: %5/%6°C")
        .arg(cur_load)
        .arg(cur_mhz)
        .arg(min_cpu_ == 999 ? 0 : min_cpu_)
        .arg(max_cpu_)
        .arg(min_gpu_ == 999 ? 0 : min_gpu_)
        .arg(max_gpu_);

    QString line2 = QString("RAM: %1 / %2 GiB (%3%)   |   Swap+ZRAM: %4 / %5 GiB")
        .arg(ram_used_gb_, 0, 'f', 1)
        .arg(ram_tot_gb_, 0, 'f', 1)
        .arg(ram_pct_)
        .arg(swap_used_gb_, 0, 'f', 1)
        .arg(swap_tot_gb_, 0, 'f', 1);

    p.drawText(QRectF(bar.left() + 10, bar.top() + 3, bar.width() - 20, 16),
               Qt::AlignLeft | Qt::AlignVCenter, line1);
    p.drawText(QRectF(bar.left() + 10, bar.top() + 20, bar.width() - 20, 16),
               Qt::AlignLeft | Qt::AlignVCenter, line2);
}
