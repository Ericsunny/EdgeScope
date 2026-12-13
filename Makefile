CXX ?= c++
BUILD ?= build
CPPFLAGS += -Iagent
CXXFLAGS ?= -O2
FLAGS = -std=c++17 -Wall -Wextra -Wpedantic
HEADERS = $(wildcard agent/*.hpp)
CORE = $(filter-out agent/main.cpp,$(wildcard agent/*.cpp))

.PHONY: all test
all: $(BUILD)/edgescope $(BUILD)/edgescope-trace

$(BUILD):
	mkdir -p $@

$(BUILD)/edgescope: agent/main.cpp $(CORE) $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< $(CORE) $(LDFLAGS) -o $@

$(BUILD)/tests: tests/unit.cpp $(CORE) $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< $(CORE) $(LDFLAGS) -o $@

$(BUILD)/edgescope-trace: trace/main.cpp agent/system.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< agent/system.cpp $(LDFLAGS) -o $@

$(BUILD)/activity: tests/activity.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(FLAGS) $< -pthread $(LDFLAGS) -o $@

test: all $(BUILD)/tests $(BUILD)/activity
	$(BUILD)/tests
	$(BUILD)/edgescope --count 1 >/dev/null

# Stage the two native programs only. Never install a service or change privileges.
PREFIX ?= /usr/local
BIN := $(DESTDIR)$(PREFIX)/bin

.PHONY: install uninstall
install: all
	mkdir -p "$(BIN)"
	test ! -e "$(BIN)/edgescope" && test ! -L "$(BIN)/edgescope"
	test ! -e "$(BIN)/edgescope-trace" && test ! -L "$(BIN)/edgescope-trace"
	install -m 0755 "$(BUILD)/edgescope" "$(BIN)/edgescope"
	install -m 0755 "$(BUILD)/edgescope-trace" "$(BIN)/edgescope-trace"

uninstall:
	test ! -L "$(BIN)/edgescope" && test ! -L "$(BIN)/edgescope-trace"
	cmp "$(BUILD)/edgescope" "$(BIN)/edgescope"
	cmp "$(BUILD)/edgescope-trace" "$(BIN)/edgescope-trace"
	rm -- "$(BIN)/edgescope" "$(BIN)/edgescope-trace"
