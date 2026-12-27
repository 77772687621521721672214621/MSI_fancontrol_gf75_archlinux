#include "MainWindow.hpp"
#include "../common/ec_protocol.hpp"

#include <QApplication>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("msifan-gui");
    app.setDesktopFileName("msifan-gui");
    app.setQuitOnLastWindowClosed(false);

    bool start_tray = false;
    bool start_widget = false;
    QString socket_path = msifan::SOCKET_PATH;

    for (int i = 1; i < argc; ++i) {
        QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == "--tray") {
            start_tray = true;
        } else if (arg == "--widget") {
            start_tray = true;
            start_widget = true;
        } else if (arg == "--socket" && i + 1 < argc) {
            socket_path = QString::fromLocal8Bit(argv[++i]);
        }
    }

    MainWindow w(socket_path, start_widget);
    if (!start_tray) {
        w.show();
    }

    return app.exec();
}
