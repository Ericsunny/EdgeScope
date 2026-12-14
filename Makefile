CXX ?= c++
BUILD ?= build
CPPFLAGS += -Iagent
CXXFLAGS ?= -O2
FLAGS = -std=c++17 -Wall -Wextra -Wpedantic -pthread
HEADERS = $(wildcard agent/*.hpp) trace/pmu.hpp
CORE = $(filter-out agent/main.cpp,$(wildcard agent/*.cpp))

.PHONY: all test
all: $(BUILD)/edgescope $(BUILD)/edgescope-trace $(BUILD)/edgescope-timing

TIMING_CORE = agent/system.cpp agent/camera.cpp agent/diagnostics.cpp
$(BUILD)/edgescope-timing: timing/main.cpp timing/window.hpp timing/guard.hpp timing/worker.hpp timing/elf.hpp $(TIMING_CORE) $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< $(TIMING_CORE) $(LDFLAGS) -o $@

$(BUILD)/timing-target: tests/timing-target.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(FLAGS) $< -o $@

$(BUILD):
	mkdir -p $@

$(BUILD)/edgescope: agent/main.cpp $(CORE) $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< $(CORE) $(LDFLAGS) -o $@

$(BUILD)/tests: tests/unit.cpp timing/worker.hpp $(CORE) $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< $(CORE) $(LDFLAGS) -o $@

$(BUILD)/edgescope-trace: trace/main.cpp agent/system.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< agent/system.cpp $(LDFLAGS) -o $@

$(BUILD)/activity: tests/activity.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(FLAGS) $< -pthread $(LDFLAGS) -o $@

$(BUILD)/v2-tests: tests/v2.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< -o $@

$(BUILD)/timing-tests: tests/timing.cpp timing/guard.hpp timing/window.hpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< -o $@

$(BUILD)/locks: tests/locks.cpp trace/locks.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(FLAGS) $< -pthread -o $@

test: all $(BUILD)/tests $(BUILD)/v2-tests $(BUILD)/activity $(BUILD)/timing-tests $(BUILD)/timing-target $(BUILD)/locks
	$(BUILD)/locks > $(BUILD)/locks.ndjson
	$(BUILD)/timing-tests
	$(BUILD)/v2-tests $(BUILD)/edgescope
	! $(BUILD)/edgescope-timing --pid 1 --seconds 61 2>/dev/null
	$(BUILD)/tests
	$(BUILD)/edgescope --count 1 >/dev/null

# Stage the three native programs only. Never install a service or change privileges.
PREFIX ?= /usr/local
BIN := $(DESTDIR)$(PREFIX)/bin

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
