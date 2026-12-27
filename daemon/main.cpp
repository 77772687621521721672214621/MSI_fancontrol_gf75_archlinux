#include "../common/ec_protocol.hpp"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <poll.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

volatile sig_atomic_t g_running = 1;
volatile sig_atomic_t g_reload  = 0;

void handle_sigterm(int) { g_running = 0; }
void handle_sighup(int)  { g_reload = 1; }

class EcController {
public:
    explicit EcController(bool dry_run) : dry_run_(dry_run) {
        if (dry_run_) {
            fake_ec_[msifan::ec_reg::CPU_TEMP] = 52;
            fake_ec_[msifan::ec_reg::GPU_TEMP] = 46;
            fake_ec_[msifan::ec_reg::CPU_RPM_LO] = 0xC8; // 2400 RPM
            fake_ec_[msifan::ec_reg::FAN_MODE] = 0x8D;
        }
        discover_hwmon();
    }

    bool read_byte(uint8_t reg, uint8_t& out) const {
        if (dry_run_) {
            out = fake_ec_[reg];
            return true;
        }
        int fd = open(msifan::EC_IO_PATH, O_RDONLY);
        if (fd < 0) return false;
        ssize_t n = pread(fd, &out, 1, static_cast<off_t>(reg));
        close(fd);
        return n == 1;
    }

    bool write_byte(uint8_t reg, uint8_t val) {
        if (dry_run_) {
            fake_ec_[reg] = val;
            return true;
        }
        int fd = open(msifan::EC_IO_PATH, O_RDWR);
        if (fd < 0) return false;
        ssize_t n = pwrite(fd, &val, 1, static_cast<off_t>(reg));
        close(fd);
        return n == 1;
    }

    bool is_writable() const {
        if (dry_run_) return true;
        int fd = open(msifan::EC_IO_PATH, O_RDWR);
        if (fd < 0) return false;
        close(fd);
        return true;
    }

    msifan::Telemetry read_telemetry() const {
        msifan::Telemetry t;
        t.ec_writable = is_writable();

        uint8_t b = 0;
        if (!read_byte(msifan::ec_reg::CPU_TEMP, b)) {
            t.error = "Cannot read EC (" + std::string(msifan::EC_IO_PATH) + "): " + strerror(errno);
            return t;
        }
        t.cpu_temp = static_cast<int>(b);

        if (read_byte(msifan::ec_reg::GPU_TEMP, b)) {
            t.gpu_temp = static_cast<int>(b);
        }
        if (read_byte(msifan::ec_reg::FAN_MODE, b)) {
            t.ec_mode = msifan::byte_to_fan_mode(b);
        }

        t.cpu_rpm = read_rpm_pair(msifan::ec_reg::CPU_RPM_HI, msifan::ec_reg::CPU_RPM_LO);
        if (t.cpu_rpm == 0) {
            t.cpu_rpm = read_rpm_pair(msifan::ec_reg::CPU_RPM_ALT_HI, msifan::ec_reg::CPU_RPM_ALT_LO);
        }
        t.gpu_rpm = read_rpm_pair(msifan::ec_reg::GPU_RPM_HI, msifan::ec_reg::GPU_RPM_LO);

        t.pch_temp  = read_hwmon_temp(pch_path_);
        t.nvme_temp = read_hwmon_temp(nvme_path_);
        t.acpi_temp = read_hwmon_temp(acpi_path_);
        t.wifi_temp = read_hwmon_temp(wifi_path_);
        return t;
    }

    bool apply_config(const msifan::FanConfig& cfg, std::string& err) {
        msifan::FanConfig clean = cfg;
        clean.sanitize();

        if (!is_writable()) {
            err = "EC is not writable. Ensure ec_sys is loaded with write_support=1.";
            return false;
        }

        if (clean.mode == msifan::FanMode::Advanced) {
            for (uint8_t i = 0; i < 6; ++i) {
                if (!write_byte(msifan::ec_reg::CPU_TEMP_BASE + i, clean.cpu_curve.temps[i]) ||
                    !write_byte(msifan::ec_reg::GPU_TEMP_BASE + i, clean.gpu_curve.temps[i])) {
                    err = std::string("Failed writing temp curve: ") + strerror(errno);
                    return false;
                }
            }
            for (uint8_t i = 0; i < 7; ++i) {
                if (!write_byte(msifan::ec_reg::CPU_SPEED_BASE + i, clean.cpu_curve.speeds[i]) ||
                    !write_byte(msifan::ec_reg::GPU_SPEED_BASE + i, clean.gpu_curve.speeds[i])) {
                    err = std::string("Failed writing speed curve: ") + strerror(errno);
                    return false;
                }
            }
        }

        if (!write_byte(msifan::ec_reg::FAN_MODE, static_cast<uint8_t>(clean.mode))) {
            err = std::string("Failed writing fan mode: ") + strerror(errno);
            return false;
        }
        return true;
    }

    bool write_flat_speed(bool is_cpu, uint8_t pct) {
        uint8_t base = is_cpu ? msifan::ec_reg::CPU_SPEED_BASE : msifan::ec_reg::GPU_SPEED_BASE;
        for (uint8_t i = 0; i < 7; ++i) {
            if (!write_byte(base + i, pct)) return false;
        }
        return true;
    }

private:
    void discover_hwmon() {
        DIR* dir = opendir("/sys/class/hwmon");
        if (!dir) return;
        struct dirent* ent = nullptr;
        while ((ent = readdir(dir)) != nullptr) {
            if (ent->d_name[0] == '.') continue;
            std::string base = std::string("/sys/class/hwmon/") + ent->d_name;
            std::ifstream nf(base + "/name");
            std::string name;
            if (!std::getline(nf, name)) continue;
            std::string tpath = base + "/temp1_input";
            if (name == "pch_cannonlake") pch_path_ = tpath;
            else if (name == "nvme") nvme_path_ = tpath;
            else if (name == "acpitz") acpi_path_ = tpath;
            else if (name == "iwlwifi_1") wifi_path_ = tpath;
        }
        closedir(dir);
    }

    static int read_hwmon_temp(const std::string& path) {
        if (path.empty()) return 0;
        std::ifstream f(path);
        long millideg = 0;
        if (!(f >> millideg)) return 0;
        return static_cast<int>(millideg / 1000);
    }

    int read_rpm_pair(uint8_t hi_reg, uint8_t lo_reg) const {
        uint8_t hi = 0, lo = 0;
        if (!read_byte(hi_reg, hi) || !read_byte(lo_reg, lo)) return 0;
        uint16_t raw = (static_cast<uint16_t>(hi) << 8) | lo;
        if (raw == 0 || raw == 0xFFFF) return 0;
        int rpm = 480000 / static_cast<int>(raw);
        if (rpm < 100 || rpm > 12000) return 0;
        return rpm;
    }

    bool dry_run_;
    mutable uint8_t fake_ec_[256] = {};
    std::string pch_path_;
    std::string nvme_path_;
    std::string acpi_path_;
    std::string wifi_path_;
};

msifan::FanConfig load_config(const std::string& path) {
    msifan::FanConfig cfg;
    std::ifstream ifs(path);
    if (!ifs.is_open()) return cfg;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    msifan::parse_config_text(oss.str(), cfg);
    return cfg;
}

bool save_config(const std::string& path, const msifan::FanConfig& cfg) {
    mkdir(msifan::CONFIG_DIR, 0755);
    std::string tmp = path + ".tmp";
    {
        std::ofstream ofs(tmp, std::ios::trunc);
        if (!ofs.is_open()) return false;
        ofs << msifan::serialize_config(cfg);
        if (!ofs.good()) return false;
    }
    return rename(tmp.c_str(), path.c_str()) == 0;
}

int setup_server_socket(const std::string& sock_path) {
    unlink(sock_path.c_str());
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0);
    if (fd < 0) return -1;

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (sock_path.size() >= sizeof(addr.sun_path)) {
        close(fd);
        return -1;
    }
    std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);

    if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    chmod(sock_path.c_str(), 0666);
    if (listen(fd, 8) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

void write_all(int fd, const std::string& s) {
    size_t sent = 0;
    while (sent < s.size()) {
        ssize_t n = write(fd, s.data() + sent, s.size() - sent);
        if (n <= 0) break;
        sent += static_cast<size_t>(n);
    }
}

void handle_client(int client_fd, EcController& ec, msifan::FanConfig& cfg,
                   const std::string& config_path) {
    std::string req;
    char buf[1024];
    // Read until newline or END (bounded to 8KB)
    for (int iter = 0; iter < 16; ++iter) {
        pollfd pfd{client_fd, POLLIN, 0};
        if (poll(&pfd, 1, 200) <= 0) break;
        ssize_t n = read(client_fd, buf, sizeof(buf));
        if (n <= 0) break;
        req.append(buf, static_cast<size_t>(n));
        if (req.rfind("GET_STATUS\n", 0) == 0 || req.rfind("RELOAD\n", 0) == 0 ||
            req.find("\nEND\n") != std::string::npos || req.size() > 8192) {
            break;
        }
    }

    if (req.rfind("GET_STATUS", 0) == 0) {
        msifan::Telemetry t = ec.read_telemetry();
        std::ostringstream oss;
        oss << "OK\n"
            << "cpu_temp=" << t.cpu_temp << "\n"
            << "gpu_temp=" << t.gpu_temp << "\n"
            << "pch_temp=" << t.pch_temp << "\n"
            << "nvme_temp=" << t.nvme_temp << "\n"
            << "acpi_temp=" << t.acpi_temp << "\n"
            << "wifi_temp=" << t.wifi_temp << "\n"
            << "cpu_rpm=" << t.cpu_rpm << "\n"
            << "gpu_rpm=" << t.gpu_rpm << "\n"
            << "ec_mode=" << msifan::fan_mode_to_str(t.ec_mode) << "\n"
            << "ec_writable=" << (t.ec_writable ? 1 : 0) << "\n"
            << "error=" << t.error << "\n"
            << msifan::serialize_config(cfg)
            << "END\n";
        write_all(client_fd, oss.str());
    } else if (req.rfind("SET_CONFIG\n", 0) == 0) {
        std::string body = req.substr(std::strlen("SET_CONFIG\n"));
        msifan::FanConfig next = cfg;
        msifan::parse_config_text(body, next);
        std::string err;
        if (!ec.apply_config(next, err)) {
            write_all(client_fd, "ERR " + err + "\n");
        } else {
            cfg = next;
            if (!save_config(config_path, cfg)) {
                write_all(client_fd, "ERR Applied to EC, but failed saving config\n");
            } else {
                write_all(client_fd, "OK\n");
            }
        }
    } else if (req.rfind("RELOAD", 0) == 0) {
        cfg = load_config(config_path);
        std::string err;
        if (!ec.apply_config(cfg, err)) {
            write_all(client_fd, "ERR " + err + "\n");
        } else {
            write_all(client_fd, "OK\n");
        }
    } else {
        write_all(client_fd, "ERR Unknown command\n");
    }
}

struct PidChannel {
    double prev_temp = -1.0;
    double current_speed = -1.0;
    int last_written = -1;

    static double eval_curve(const msifan::FanCurve& c, double temp) {
        if (temp <= 30.0) return c.speeds[0];
        if (temp < c.temps[0]) {
            double t0 = 30.0, t1 = c.temps[0];
            double frac = (t1 > t0) ? (temp - t0) / (t1 - t0) : 0.0;
            return c.speeds[0] + frac * (c.speeds[1] - c.speeds[0]);
        }
        for (int i = 0; i < 5; ++i) {
            if (temp <= c.temps[i + 1]) {
                double t0 = c.temps[i], t1 = c.temps[i + 1];
                double frac = (t1 > t0) ? (temp - t0) / (t1 - t0) : 0.0;
                return c.speeds[i + 1] + frac * (c.speeds[i + 2] - c.speeds[i + 1]);
            }
        }
        return c.speeds[6];
    }

    int update(const msifan::FanCurve& c, int temp_c) {
        double temp = static_cast<double>(temp_c);
        double base = eval_curve(c, temp);

        // Derivative term: pre-emptively boost on rapid heat rise
        double d_boost = 0.0;
        if (prev_temp >= 0.0 && temp > prev_temp) {
            d_boost = (temp - prev_temp) * 2.5;
        }
        prev_temp = temp;

        double target = std::clamp(base + d_boost, 0.0, 100.0);
        if (current_speed < 0.0) {
            current_speed = target;
        } else if (target > current_speed) {
            // Fast ramp up to catch thermal spikes
            current_speed = std::min(target, current_speed + 12.0);
        } else if (target < current_speed) {
            // Smooth ramp down (hysteresis) to prevent fan pulsing
            current_speed = std::max(target, current_speed - 3.0);
        }
        return std::clamp(static_cast<int>(current_speed + 0.5), 0, 100);
    }

    void reset() {
        prev_temp = -1.0;
        current_speed = -1.0;
        last_written = -1;
    }
};

} // namespace

int main(int argc, char* argv[]) {
    bool dry_run = false;
    bool once = false;
    std::string config_path = msifan::CONFIG_PATH;
    std::string socket_path = msifan::SOCKET_PATH;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--dry-run") {
            dry_run = true;
        } else if (arg == "--once") {
            once = true;
        } else if (arg == "--config" && i + 1 < argc) {
            config_path = argv[++i];
        } else if (arg == "--socket" && i + 1 < argc) {
            socket_path = argv[++i];
        } else if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: msifan-daemon [--dry-run] [--once] [--config PATH] [--socket PATH]\n";
            return 0;
        }
    }

    signal(SIGINT, handle_sigterm);
    signal(SIGTERM, handle_sigterm);
    signal(SIGHUP, handle_sighup);
    signal(SIGPIPE, SIG_IGN);

    EcController ec(dry_run);
    msifan::FanConfig cfg = load_config(config_path);

    std::string err;
    if (!ec.apply_config(cfg, err)) {
        std::cerr << "[msifan-daemon] Initial apply warning: " << err << "\n";
    } else {
        std::cout << "[msifan-daemon] Applied mode=" << msifan::fan_mode_to_str(cfg.mode) << "\n";
    }

    if (once) return 0;

    int srv_fd = setup_server_socket(socket_path);
    if (srv_fd < 0) {
        std::cerr << "[msifan-daemon] Failed to bind socket " << socket_path
                  << ": " << strerror(errno) << "\n";
        return 1;
    }

    PidChannel cpu_pid, gpu_pid;

    while (g_running) {
        if (g_reload) {
            g_reload = 0;
            cfg = load_config(config_path);
            cpu_pid.reset();
            gpu_pid.reset();
            std::string reload_err;
            if (!ec.apply_config(cfg, reload_err)) {
                std::cerr << "[msifan-daemon] Reload apply warning: " << reload_err << "\n";
            }
        }

        int timeout_ms = (cfg.pid_smooth && cfg.mode == msifan::FanMode::Advanced)
            ? 2000
            : ((cfg.reapply_interval_sec > 0) ? (cfg.reapply_interval_sec * 1000) : 10000);
        pollfd pfd{srv_fd, POLLIN, 0};
        int rc = poll(&pfd, 1, timeout_ms);
        if (rc > 0 && (pfd.revents & POLLIN)) {
            int client_fd = accept(srv_fd, nullptr, nullptr);
            if (client_fd >= 0) {
                msifan::FanConfig prev_cfg = cfg;
                handle_client(client_fd, ec, cfg, config_path);
                close(client_fd);
                if (cfg.pid_smooth != prev_cfg.pid_smooth || cfg.mode != prev_cfg.mode) {
                    cpu_pid.reset();
                    gpu_pid.reset();
                }
            }
        } else if (rc == 0) {
            // Check if EC mode drifted (e.g. after suspend/resume)
            uint8_t mode_byte = 0;
            if (ec.read_byte(msifan::ec_reg::FAN_MODE, mode_byte) &&
                mode_byte != static_cast<uint8_t>(cfg.mode)) {
                std::string re_err;
                ec.apply_config(cfg, re_err);
                cpu_pid.reset();
                gpu_pid.reset();
            }

            if (cfg.pid_smooth && cfg.mode == msifan::FanMode::Advanced && ec.is_writable()) {
                uint8_t ct = 0, gt = 0;
                if (ec.read_byte(msifan::ec_reg::CPU_TEMP, ct)) {
                    int spd = cpu_pid.update(cfg.cpu_curve, ct);
                    if (spd != cpu_pid.last_written && ec.write_flat_speed(true, static_cast<uint8_t>(spd))) {
                        cpu_pid.last_written = spd;
                    }
                }
                if (ec.read_byte(msifan::ec_reg::GPU_TEMP, gt)) {
                    int spd = gpu_pid.update(cfg.gpu_curve, gt);
                    if (spd != gpu_pid.last_written && ec.write_flat_speed(false, static_cast<uint8_t>(spd))) {
                        gpu_pid.last_written = spd;
                    }
                }
            }
        }
    }

    close(srv_fd);
    unlink(socket_path.c_str());
    return 0;
}
