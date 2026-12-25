CXX ?= c++
BUILD ?= build
CPPFLAGS += -Iagent
EDGESCOPE_VERSION := $(shell cat VERSION 2>/dev/null || echo 0.0.0-dev)
CPPFLAGS += -DEDGESCOPE_VERSION='"$(EDGESCOPE_VERSION)"'
CXXFLAGS ?= -O2
FLAGS = -std=c++17 -Wall -Wextra -Wpedantic -pthread
HEADERS = $(wildcard agent/*.hpp) trace/pmu.hpp
CORE = $(filter-out agent/main.cpp,$(wildcard agent/*.cpp))

.PHONY: all test packets capture
all: $(BUILD)/edgescope $(BUILD)/edgescope-trace $(BUILD)/edgescope-timing

TIMING_CORE = agent/system.cpp agent/camera.cpp agent/diagnostics.cpp
$(BUILD)/edgescope-timing: timing/main.cpp timing/window.hpp timing/guard.hpp timing/worker.hpp timing/elf.hpp $(TIMING_CORE) $(HEADERS) VERSION | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< $(TIMING_CORE) $(LDFLAGS) -o $@

$(BUILD)/timing-target: tests/timing-target.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(FLAGS) $< -o $@

$(BUILD):
	mkdir -p $@

$(BUILD)/edgescope: agent/main.cpp $(CORE) $(HEADERS) VERSION | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< $(CORE) $(LDFLAGS) -o $@

$(BUILD)/tests: tests/unit.cpp timing/worker.hpp $(CORE) $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< $(CORE) $(LDFLAGS) -o $@

$(BUILD)/edgescope-trace: trace/main.cpp agent/system.cpp $(HEADERS) VERSION | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< agent/system.cpp $(LDFLAGS) -o $@

$(BUILD)/activity: tests/activity.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(FLAGS) $< -pthread $(LDFLAGS) -o $@

$(BUILD)/v2-tests: tests/v2.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< -o $@

$(BUILD)/timing-tests: tests/timing.cpp timing/guard.hpp timing/window.hpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< -o $@

$(BUILD)/locks: tests/locks.cpp trace/locks.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(FLAGS) $< -pthread -o $@

$(BUILD)/tcp-tests: tests/tcp.cpp agent/tcp.cpp agent/system.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< agent/tcp.cpp agent/system.cpp $(LDFLAGS) -o $@

# Optional, player-side tools. Normal builds and installs never link libpcap.
packets: $(BUILD)/edgescope-packets
.PHONY: player install-player
player: packets $(BUILD)/edgescope-preview-check
capture: player $(BUILD)/edgescope-capture
$(BUILD)/edgescope-preview-check: packet/preview.cpp timeline/player.hpp timeline/record.hpp timeline/stream.hpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< $(LDFLAGS) -o $@

PCAP_LIBS ?= -lpcap
$(BUILD)/edgescope-packets: packet/analyze.cpp packet/model.hpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< $(LDFLAGS) -o $@

$(BUILD)/edgescope-capture: packet/capture.cpp packet/decode.hpp packet/model.hpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(PCAP_CFLAGS) $(CXXFLAGS) $(FLAGS) $< $(LDFLAGS) $(PCAP_LIBS) -o $@

$(BUILD)/packet-tests: tests/packets.cpp packet/model.hpp packet/decode.hpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< $(LDFLAGS) -o $@

$(BUILD)/packet-pair: tests/cases/packet-pair.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< $(LDFLAGS) -o $@

$(BUILD)/timeline-tests: tests/timeline.cpp timeline/stream.hpp | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< $(LDFLAGS) -o $@

test: all $(BUILD)/timeline-tests $(BUILD)/packet-tests $(BUILD)/tcp-tests $(BUILD)/tests $(BUILD)/v2-tests $(BUILD)/activity $(BUILD)/timing-tests $(BUILD)/timing-target $(BUILD)/locks
	$(BUILD)/locks > $(BUILD)/locks.ndjson
	$(BUILD)/timing-tests
	$(BUILD)/tcp-tests
	$(BUILD)/packet-tests
	$(BUILD)/timeline-tests
	$(BUILD)/v2-tests $(BUILD)/edgescope
	! $(BUILD)/edgescope-timing --pid 1 --seconds 61 2>/dev/null
	$(BUILD)/tests
	$(BUILD)/edgescope --count 1 >/dev/null

# The default install is the agent set. The explicitly selected player
# bundle is separate, needs no service, and receives no file capabilities.
PREFIX ?= /usr/local
BIN := $(DESTDIR)$(PREFIX)/bin

install-player: capture
	mkdir -p "$(BIN)"
	test ! -e "$(BIN)/edgescope-preview-check" && test ! -L "$(BIN)/edgescope-preview-check"
	test ! -e "$(BIN)/edgescope-capture" && test ! -L "$(BIN)/edgescope-capture"
	test ! -e "$(BIN)/edgescope-packets" && test ! -L "$(BIN)/edgescope-packets"
	install -m 0755 "$(BUILD)/edgescope-preview-check" "$(BIN)/edgescope-preview-check"
	install -m 0755 "$(BUILD)/edgescope-packets" "$(BIN)/edgescope-packets"
	install -m 0700 "$(BUILD)/edgescope-capture" "$(BIN)/edgescope-capture"

.PHONY: install uninstall
install: all
	mkdir -p "$(BIN)"
	test ! -e "$(BIN)/edgescope" && test ! -L "$(BIN)/edgescope"
	test ! -e "$(BIN)/edgescope-trace" && test ! -L "$(BIN)/edgescope-trace"
	test ! -e "$(BIN)/edgescope-timing" && test ! -L "$(BIN)/edgescope-timing"
	install -m 0755 "$(BUILD)/edgescope-timing" "$(BIN)/edgescope-timing"
	install -m 0755 "$(BUILD)/edgescope" "$(BIN)/edgescope"
	install -m 0755 "$(BUILD)/edgescope-trace" "$(BIN)/edgescope-trace"

uninstall:
	test ! -L "$(BIN)/edgescope" && test ! -L "$(BIN)/edgescope-trace"
	cmp "$(BUILD)/edgescope" "$(BIN)/edgescope"
	cmp "$(BUILD)/edgescope-trace" "$(BIN)/edgescope-trace"
	test ! -L "$(BIN)/edgescope-timing"
	cmp "$(BUILD)/edgescope-timing" "$(BIN)/edgescope-timing"
	rm -- "$(BIN)/edgescope-timing" "$(BIN)/edgescope" "$(BIN)/edgescope-trace"
