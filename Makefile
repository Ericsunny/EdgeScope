CXX ?= c++
BUILD ?= build
CPPFLAGS += -Iagent
CXXFLAGS ?= -O2
FLAGS = -std=c++17 -Wall -Wextra -Wpedantic
HEADERS = $(wildcard agent/*.hpp)
CORE = $(filter-out agent/main.cpp,$(wildcard agent/*.cpp))

.PHONY: all test
all: $(BUILD)/edgescope

$(BUILD):
	mkdir -p $@

$(BUILD)/edgescope: agent/main.cpp $(CORE) $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< $(CORE) $(LDFLAGS) -o $@

$(BUILD)/tests: tests/unit.cpp $(CORE) $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) $< $(CORE) $(LDFLAGS) -o $@

test: $(BUILD)/edgescope $(BUILD)/tests
	$(BUILD)/tests
	$(BUILD)/edgescope --count 1 >/dev/null
