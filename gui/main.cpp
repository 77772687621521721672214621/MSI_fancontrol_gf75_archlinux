#include "../common/hardware.hpp"
#include "Sensors.hpp"
#include "MainWindow.hpp"
#include "../common/ec_protocol.hpp"

#include <QApplication>
#include <QSocketNotifier>

#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

std::string ipc_socket_path() {
    const char* xdg = std::getenv("XDG_RUNTIME_DIR");
    if (xdg && xdg[0] != '\0') {
        return std::string(xdg) + "/msifan-gui.ipc";
    }
    return "/tmp/msifan-gui-" + std::to_string(getuid()) + ".ipc";
}

bool notify_existing_instance(const std::string& path, const std::string& cmd) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return false;

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof(addr.sun_path)) {
        ::close(fd);
        return false;
    }
    std::strncpy(addr.sun_path, path.c_str(), sizeof(addr.sun_path) - 1);

    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(fd);
        return false;
    }
    (void)!::write(fd, cmd.data(), cmd.size());
    ::close(fd);
    return true;
}

int create_ipc_server(const std::string& path) {
    ::unlink(path.c_str());
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0);
    if (fd < 0) return -1;

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof(addr.sun_path)) {
        ::close(fd);
        return -1;
    }
    std::strncpy(addr.sun_path, path.c_str(), sizeof(addr.sun_path) - 1);

    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0 ||
        ::listen(fd, 4) < 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

} // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("msifan-gui");
    app.setDesktopFileName("msifan-gui");
    app.setQuitOnLastWindowClosed(false);

    if (app.arguments().contains("--demo")) {
        app.setQuitOnLastWindowClosed(true);
        MainWindow demo({}, false, nullptr, true);
        demo.show();
        return app.exec();
    }

    if (app.arguments().contains("--monitor") || !msifan::supportsControl()) {
        app.setQuitOnLastWindowClosed(true);
        QWidget monitor;
        sensors::setup(monitor, QString::fromStdString(msifan::dmi("product_name")));
        monitor.show();
        return app.exec();
    }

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

    const std::string ipc_path = ipc_socket_path();
    const std::string ipc_cmd = !start_tray ? "SHOW\n" : (start_widget ? "WIDGET\n" : "PING\n");
    if (notify_existing_instance(ipc_path, ipc_cmd)) {
        return 0;
    }

    MainWindow w(socket_path, start_widget);

    int ipc_fd = create_ipc_server(ipc_path);
    QSocketNotifier* ipc_notifier = nullptr;
    if (ipc_fd >= 0) {
        ipc_notifier = new QSocketNotifier(ipc_fd, QSocketNotifier::Read, &app);
        QObject::connect(ipc_notifier, &QSocketNotifier::activated, &w, [&w, ipc_fd]() {
            int cfd = ::accept(ipc_fd, nullptr, nullptr);
            if (cfd < 0) return;
            char buf[64] = {};
            ssize_t n = ::read(cfd, buf, sizeof(buf) - 1);
            ::close(cfd);
            if (n <= 0) return;
            std::string cmd(buf, static_cast<size_t>(n));
            if (cmd.rfind("SHOW", 0) == 0) {
                w.presentMainWindow();
            } else if (cmd.rfind("WIDGET", 0) == 0) {
                w.ensureDesktopWidgetVisible();
            }
        });
    }

    if (!start_tray) {
        w.show();
    }

    int rc = app.exec();
    if (ipc_fd >= 0) {
        delete ipc_notifier;
        ::close(ipc_fd);
        ::unlink(ipc_path.c_str());
    }
    return rc;
}
