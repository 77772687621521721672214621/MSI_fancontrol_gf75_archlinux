#pragma once
#include <fstream>
#include <string>

namespace msifan {
inline std::string dmi(const char* field) {
    std::ifstream input(std::string("/sys/class/dmi/id/") + field);
    std::string value;
    std::getline(input, value);
    return value;
}

inline bool supportsControl(const std::string& board, const std::string& vendor,
                            const std::string& product) {
    return board == "MS-17F4" && vendor == "Micro-Star International Co., Ltd." &&
           (product == "GF75 Thin" || product.rfind("GF75 Thin ", 0) == 0);
}

inline bool supportsControl() {
    return supportsControl(dmi("board_name"), dmi("sys_vendor"), dmi("product_name"));
}
}
