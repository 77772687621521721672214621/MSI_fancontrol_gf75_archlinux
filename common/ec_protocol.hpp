#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>

namespace msifan {

// Socket & config paths
constexpr const char* SOCKET_PATH = "/run/msifan.sock";
constexpr const char* CONFIG_DIR = "/etc/msifan";
constexpr const char* CONFIG_PATH = "/etc/msifan/config.ini";
constexpr const char* EC_IO_PATH = "/sys/kernel/debug/ec/ec0/io";

// MSI GF75 Thin 9SCSR (MS-17F4, G1/G1_1 EC layout) registers
namespace ec_reg {
    constexpr uint8_t CPU_TEMP        = 0x68;
    constexpr uint8_t CPU_TEMP_BASE   = 0x6A; // 6 bytes: 0x6A..0x6F
    constexpr uint8_t CPU_SPEED_BASE  = 0x72; // 7 bytes: 0x72..0x78

    constexpr uint8_t GPU_TEMP        = 0x80;
    constexpr uint8_t GPU_TEMP_BASE   = 0x82; // 6 bytes: 0x82..0x87
    constexpr uint8_t GPU_SPEED_BASE  = 0x8A; // 7 bytes: 0x8A..0x90

    constexpr uint8_t GPU_RPM_HI      = 0xCA;
    constexpr uint8_t GPU_RPM_LO      = 0xCB;
    constexpr uint8_t CPU_RPM_HI      = 0xCC;
    constexpr uint8_t CPU_RPM_LO      = 0xCD;
    constexpr uint8_t CPU_RPM_ALT_HI  = 0xC8;
    constexpr uint8_t CPU_RPM_ALT_LO  = 0xC9;

    constexpr uint8_t FAN_MODE        = 0xF4;
    constexpr uint8_t KBD_BACKLIGHT   = 0xF3; // 0x80=Off, 0x81=Low, 0x82=Med, 0x83=High
} // namespace ec_reg

enum class KbdEffect : uint8_t {
    Static    = 0,
    Breathing = 1,
    Heartbeat = 2,
    Thermal   = 3,
    Strobe    = 4,
};

inline const char* kbd_effect_to_str(KbdEffect e) {
    switch (e) {
        case KbdEffect::Static:    return "static";
        case KbdEffect::Breathing: return "breathing";
        case KbdEffect::Heartbeat: return "heartbeat";
        case KbdEffect::Thermal:   return "thermal";
        case KbdEffect::Strobe:    return "strobe";
    }
    return "static";
}

inline KbdEffect str_to_kbd_effect(const std::string& s) {
    if (s == "breathing") return KbdEffect::Breathing;
    if (s == "heartbeat") return KbdEffect::Heartbeat;
    if (s == "thermal")   return KbdEffect::Thermal;
    if (s == "strobe")    return KbdEffect::Strobe;
    return KbdEffect::Static;
}

enum class FanMode : uint8_t {
    Auto     = 0x0D,
    Silent   = 0x1D,
    Basic    = 0x4D,
    Advanced = 0x8D,
};

inline const char* fan_mode_to_str(FanMode m) {
    switch (m) {
        case FanMode::Auto:     return "auto";
        case FanMode::Silent:   return "silent";
        case FanMode::Basic:    return "basic";
        case FanMode::Advanced: return "advanced";
    }
    return "auto";
}

inline FanMode str_to_fan_mode(const std::string& s) {
    if (s == "silent")   return FanMode::Silent;
    if (s == "basic")    return FanMode::Basic;
    if (s == "advanced") return FanMode::Advanced;
    return FanMode::Auto;
}

inline FanMode byte_to_fan_mode(uint8_t b) {
    switch (b) {
        case 0x1D: return FanMode::Silent;
        case 0x4D: return FanMode::Basic;
        case 0x8D: return FanMode::Advanced;
        default:   return FanMode::Auto;
    }
}

struct FanCurve {
    // 6 temperature thresholds divide into 7 speed zones:
    // speed[0] (< temps[0]), speed[1] (temps[0]..temps[1]), ..., speed[6] (>= temps[5])
    std::array<uint8_t, 6> temps  = {50, 58, 65, 72, 80, 88};
    std::array<uint8_t, 7> speeds = {0, 30, 42, 55, 70, 85, 100};

    void sanitize() {
        for (size_t i = 0; i < temps.size(); ++i) {
            int t = std::clamp<int>(temps[i], 30, 95);
            if (i > 0 && t < temps[i - 1]) {
                t = temps[i - 1];
            }
            temps[i] = static_cast<uint8_t>(t);
        }
        for (size_t i = 0; i < speeds.size(); ++i) {
            speeds[i] = static_cast<uint8_t>(std::clamp<int>(speeds[i], 0, 100));
        }
    }

    static FanCurve preset_quiet() {
        FanCurve c;
        c.temps  = {55, 62, 70, 76, 82, 88};
        c.speeds = {0, 0, 28, 40, 55, 72, 95};
        return c;
    }

    static FanCurve preset_balanced() {
        return FanCurve{};
    }

    static FanCurve preset_performance() {
        FanCurve c;
        c.temps  = {45, 52, 60, 68, 75, 82};
        c.speeds = {25, 38, 52, 68, 82, 95, 100};
        return c;
    }
};

struct FanConfig {
    FanMode mode = FanMode::Advanced;
    FanCurve cpu_curve = FanCurve::preset_balanced();
    FanCurve gpu_curve = FanCurve::preset_balanced();
    bool pid_smooth = true;
    int reapply_interval_sec = 10;

    KbdEffect kbd_effect = KbdEffect::Static;
    int kbd_level = 3; // 0..3
    int kbd_speed = 50; // 1..100

    void sanitize() {
        cpu_curve.sanitize();
        gpu_curve.sanitize();
        reapply_interval_sec = std::clamp(reapply_interval_sec, 0, 300);
        kbd_level = std::clamp(kbd_level, 0, 3);
        kbd_speed = std::clamp(kbd_speed, 1, 100);
    }
};

struct Telemetry {
    int cpu_temp   = 0;
    int gpu_temp   = 0;
    int pch_temp   = 0;
    int nvme_temp  = 0;
    int acpi_temp  = 0;
    int wifi_temp  = 0;
    int cpu_rpm    = 0;
    int gpu_rpm    = 0;
    FanMode ec_mode = FanMode::Auto;
    bool ec_writable = false;
    std::string error;
};

template <size_t N>
inline std::string join_u8(const std::array<uint8_t, N>& arr) {
    std::ostringstream oss;
    for (size_t i = 0; i < N; ++i) {
        if (i > 0) oss << ',';
        oss << static_cast<int>(arr[i]);
    }
    return oss.str();
}

template <size_t N>
inline bool parse_u8_list(const std::string& s, std::array<uint8_t, N>& out) {
    std::istringstream iss(s);
    std::string tok;
    size_t idx = 0;
    while (std::getline(iss, tok, ',') && idx < N) {
        try {
            int val = std::stoi(tok);
            out[idx++] = static_cast<uint8_t>(std::clamp(val, 0, 255));
        } catch (...) {
            return false;
        }
    }
    return idx == N;
}

inline std::string serialize_config(const FanConfig& cfg) {
    std::ostringstream oss;
    oss << "mode=" << fan_mode_to_str(cfg.mode) << "\n"
        << "cpu_temps=" << join_u8(cfg.cpu_curve.temps) << "\n"
        << "cpu_speeds=" << join_u8(cfg.cpu_curve.speeds) << "\n"
        << "gpu_temps=" << join_u8(cfg.gpu_curve.temps) << "\n"
        << "gpu_speeds=" << join_u8(cfg.gpu_curve.speeds) << "\n"
        << "pid_smooth=" << (cfg.pid_smooth ? 1 : 0) << "\n"
        << "reapply_interval_sec=" << cfg.reapply_interval_sec << "\n"
        << "kbd_effect=" << kbd_effect_to_str(cfg.kbd_effect) << "\n"
        << "kbd_level=" << cfg.kbd_level << "\n"
        << "kbd_speed=" << cfg.kbd_speed << "\n";
    return oss.str();
}

inline void parse_config_text(const std::string& text, FanConfig& cfg) {
    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);
        while (!val.empty() && (val.back() == '\r' || val.back() == ' ')) val.pop_back();

        if (key == "mode") {
            cfg.mode = str_to_fan_mode(val);
        } else if (key == "cpu_temps") {
            parse_u8_list(val, cfg.cpu_curve.temps);
        } else if (key == "cpu_speeds") {
            parse_u8_list(val, cfg.cpu_curve.speeds);
        } else if (key == "gpu_temps") {
            parse_u8_list(val, cfg.gpu_curve.temps);
        } else if (key == "gpu_speeds") {
            parse_u8_list(val, cfg.gpu_curve.speeds);
        } else if (key == "pid_smooth") {
            cfg.pid_smooth = (val == "1" || val == "true");
        } else if (key == "reapply_interval_sec") {
            try { cfg.reapply_interval_sec = std::stoi(val); } catch (...) {}
        } else if (key == "kbd_effect") {
            cfg.kbd_effect = str_to_kbd_effect(val);
        } else if (key == "kbd_level") {
            try { cfg.kbd_level = std::stoi(val); } catch (...) {}
        } else if (key == "kbd_speed") {
            try { cfg.kbd_speed = std::stoi(val); } catch (...) {}
        }
    }
    cfg.sanitize();
}

} // namespace msifan
