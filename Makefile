CXX      := g++
MOC      := /usr/lib/qt6/moc
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -fPIC
QT_FLAGS := $(shell pkg-config --cflags --libs Qt6Widgets)

ifneq ($(wildcard /usr/include/LayerShellQt/window.h),)
CXXFLAGS += -DHAVE_LAYER_SHELL_QT
QT_FLAGS += -lLayerShellQtInterface
endif

BUILD_DIR := build

DAEMON_BIN := $(BUILD_DIR)/msifan-daemon
GUI_BIN    := $(BUILD_DIR)/msifan-gui

MOC_SRCS := $(BUILD_DIR)/moc_FanCurveWidget.cpp $(BUILD_DIR)/moc_MainWindow.cpp $(BUILD_DIR)/moc_DesktopWidget.cpp $(BUILD_DIR)/moc_MonitoringWidget.cpp
GUI_SRCS := gui/main.cpp gui/FanCurveWidget.cpp gui/MainWindow.cpp gui/DesktopWidget.cpp gui/MonitoringWidget.cpp $(MOC_SRCS)

.PHONY: all clean

all: $(DAEMON_BIN) $(GUI_BIN)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(DAEMON_BIN): daemon/main.cpp common/ec_protocol.hpp common/hardware.hpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) daemon/main.cpp -o $@

$(BUILD_DIR)/moc_FanCurveWidget.cpp: gui/FanCurveWidget.hpp | $(BUILD_DIR)
	$(MOC) $< -o $@

$(BUILD_DIR)/moc_MainWindow.cpp: gui/MainWindow.hpp | $(BUILD_DIR)
	$(MOC) $< -o $@

$(BUILD_DIR)/moc_DesktopWidget.cpp: gui/DesktopWidget.hpp | $(BUILD_DIR)
	$(MOC) $< -o $@

$(BUILD_DIR)/moc_MonitoringWidget.cpp: gui/MonitoringWidget.hpp | $(BUILD_DIR)
	$(MOC) $< -o $@

$(GUI_BIN): $(GUI_SRCS) Makefile common/ec_protocol.hpp common/hardware.hpp gui/FanIcon.hpp gui/Sensors.hpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $(GUI_SRCS) $(QT_FLAGS) -o $@

clean:
	rm -rf $(BUILD_DIR)

.PHONY: test
test: $(BUILD_DIR)/profiles-test
	QT_QPA_PLATFORM=offscreen $<

$(BUILD_DIR)/profiles-test: tests/profiles.cpp $(GUI_SRCS) common/ec_protocol.hpp common/hardware.hpp gui/FanIcon.hpp gui/Sensors.hpp Makefile | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -pthread $< $(filter-out gui/main.cpp,$(GUI_SRCS)) $(QT_FLAGS) -o $@
