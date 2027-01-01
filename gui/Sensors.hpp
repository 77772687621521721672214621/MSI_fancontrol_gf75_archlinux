#pragma once
#include <QDir>
#include <QFile>
#include <QHeaderView>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QLabel>

namespace sensors {
inline QString read(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.readLine()).trimmed();
}

inline void refresh(QTableWidget* table, const QDir& root) {
    int row = 0;
    for (const auto& device : root.entryList({"hwmon*"}, QDir::Dirs)) {
        const QDir dir(root.filePath(device));
        const auto name = read(dir.filePath("name"));
        for (auto file : dir.entryList({"temp*_input", "fan*_input"}, QDir::Files)) {
            bool ok = false;
            int value = read(dir.filePath(file)).toInt(&ok);
            if (!ok) continue;
            file.chop(6);
            const auto label = read(dir.filePath(file + "_label"));
            const auto reading = file.startsWith("temp")
                ? QString::number(value / 1000.0, 'f', 1) + " °C"
                : QString::number(value) + " RPM";
            if (row >= table->rowCount()) {
                table->insertRow(row);
                for (int col = 0; col < 3; ++col)
                    table->setItem(row, col, new QTableWidgetItem);
            }
            table->item(row, 0)->setText(name.isEmpty() ? device : name);
            table->item(row, 1)->setText(label.isEmpty() ? file : label);
            table->item(row, 2)->setText(reading);
            ++row;
        }
    }
    table->setRowCount(row);
}

inline void setup(QWidget& window, const QString& product) {
    window.setWindowTitle("MSI Fan Control");
    window.resize(590, 460);
    auto* layout = new QVBoxLayout(&window);
    auto* heading = new QLabel(&window);
    heading->setTextFormat(Qt::PlainText);
    heading->setText(product + "   (read-only)");
    layout->addWidget(heading);
    auto* table = new QTableWidget(0, 3, &window);
    table->setHorizontalHeaderLabels({"Device", "Sensor", "Reading"});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    layout->addWidget(table);
    auto* empty = new QLabel("No readable temperature or fan sensors in /sys/class/hwmon.");
    layout->addWidget(empty);
    auto poll = [table, empty] {
        refresh(table, QDir("/sys/class/hwmon"));
        empty->setVisible(table->rowCount() == 0);
    };
    auto* timer = new QTimer(&window);
    QObject::connect(timer, &QTimer::timeout, &window, poll);
    poll();
    timer->start(2000);
}
}
