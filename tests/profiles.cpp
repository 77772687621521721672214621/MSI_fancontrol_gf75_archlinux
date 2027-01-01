#include "../common/hardware.hpp"
#include "../gui/Sensors.hpp"
#include "../gui/MainWindow.hpp"
#include "../gui/FanCurveWidget.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QPushButton>
#include <QSlider>
#include <QTemporaryDir>
#include <atomic>
#include <cassert>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>

int main(int argc, char** argv) {
    QTemporaryDir tmp;
    assert(tmp.isValid());
    qputenv("XDG_CONFIG_HOME", tmp.path().toUtf8());
    QApplication app(argc, argv);
    const char* vendor = "Micro-Star International Co., Ltd.";
    assert(msifan::supportsControl("MS-17F4", vendor, "GF75 Thin 9SCSR"));
    assert(!msifan::supportsControl("MS-17F5", vendor, "GF75 Thin"));
    assert(!msifan::supportsControl("MS-17F4", vendor, "Other"));
    assert(!msifan::supportsControl("", "", ""));
    QDir root(tmp.path());
    assert(root.mkdir("hwmon0"));
    for (auto name : {"temp1_input", "fan1_input", "temp2_input"}) {
        QFile f(root.filePath(QString("hwmon0/") + name));
        assert(f.open(QIODevice::WriteOnly));
        f.write(name[0] == 'f' ? "0" : name[4] == '1' ? "43500" : "invalid");
    }
    QTableWidget table(0, 3);
    sensors::refresh(&table, root);
    assert(table.rowCount() == 2);
    assert(table.item(0, 2)->text() == "0 RPM");
    assert(table.item(1, 2)->text() == "43.5 °C");
    auto button = [](MainWindow& window, QString name) -> QPushButton* {
        for (auto* b : window.findChildren<QPushButton*>())
            if (b->text() == name) return b;
        qFatal("Missing button %s", qPrintable(name));
    };
    {
        MainWindow demo({}, false, nullptr, true);
        demo.show();
        app.processEvents();
        if (argc > 1) assert(demo.grab().save(argv[1]));
        button(demo, "Performance")->click();
        button(demo, "Try profile")->click();
        assert(!button(demo, "Discard")->isEnabled());
    }

    auto path = tmp.path() + "/daemon";
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    assert(size_t(path.size()) < sizeof(addr.sun_path));
    strcpy(addr.sun_path, qPrintable(path));
    int server = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(bind(server, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
    assert(listen(server, 4) == 0);
    std::atomic<int> writes{0};
    std::atomic<bool> writable{true}, reject{false};
    std::thread daemon([&] {
        msifan::FanConfig cfg;
        for (;;) {
            int client = accept(server, nullptr, nullptr);
            if (client < 0) break;
            char buf[2048];
            std::string req;
            while (req != "GET_STATUS\n" && req.find("\nEND\n") == std::string::npos) {
                auto n = read(client, buf, sizeof(buf));
                assert(n > 0);
                req.append(buf, n);
            }
            std::string response;
            if (req == "GET_STATUS\n") {
                response = std::string("OK\nec_mode=advanced\nec_writable=") +
                           (writable ? "1" : "0") + "\n" + msifan::serialize_config(cfg) + "END\n";
            } else {
                ++writes;
                if (reject) response = "ERR rejected\n";
                else {
                    msifan::parse_config_text(req, cfg);
                    response = "OK\n";
                }
            }
            assert(write(client, response.data(), response.size()) == ssize_t(response.size()));
            close(client);
        }
    });
    MainWindow window(path);
    auto apply = button(window, "Apply && Save");
    auto discard = button(window, "Discard");
    auto cpu = window.findChildren<FanCurveWidget*>().front();
    auto curve = cpu->curve();
    curve.speeds[2] = 47;
    cpu->curveChanged(curve);
    window.findChild<QCheckBox*>()->click();
    window.findChild<QSlider*>()->setValue(73);
    assert(writes == 0 && apply->isEnabled());
    QMetaObject::invokeMethod(&window, "pollTelemetry");
    assert(apply->isEnabled());
    apply->click();
    assert(writes == 1 && !discard->isEnabled());
    button(window, "Quiet")->click();
    assert(writes == 1 && discard->isEnabled());
    discard->click();
    assert(cpu->curve().speeds[2] == 47);
    button(window, "Performance")->click();
    apply->click();
    button(window, "Custom")->click();
    assert(cpu->curve().speeds[2] == 47);
    writable = false;
    QMetaObject::invokeMethod(&window, "pollTelemetry");
    assert(!apply->isEnabled());
    writable = true;
    reject = true;
    QMetaObject::invokeMethod(&window, "pollTelemetry");
    apply->click();
    assert(writes == 3 && discard->isEnabled());
    shutdown(server, SHUT_RDWR);
    daemon.join();
    close(server);
}
