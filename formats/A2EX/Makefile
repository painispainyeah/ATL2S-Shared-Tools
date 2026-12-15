
CXX := g++
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Wpedantic

BUILD := build
INCLUDE := include
CORE := core
TOOLS := tools

COMMON_SOURCE := $(CORE)/a2ex.cpp
COMMON_HEADER := $(INCLUDE)/a2ex/a2ex.hpp

PACK_SOURCE := $(TOOLS)/a2ex-pack.cpp
INSPECT_SOURCE := $(TOOLS)/a2ex-inspect.cpp

PACK_TARGET := $(BUILD)/a2ex-pack
INSPECT_TARGET := $(BUILD)/a2ex-inspect

.PHONY: all clean

all: $(PACK_TARGET) $(INSPECT_TARGET)

$(BUILD):
	mkdir -p $(BUILD)

$(PACK_TARGET): $(PACK_SOURCE) $(COMMON_SOURCE) $(COMMON_HEADER) | $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(INCLUDE) $(PACK_SOURCE) $(COMMON_SOURCE) -o $@

$(INSPECT_TARGET): $(INSPECT_SOURCE) $(COMMON_SOURCE) $(COMMON_HEADER) | $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(INCLUDE) $(INSPECT_SOURCE) $(COMMON_SOURCE) -o $@

clean:
	rm -rf $(BUILD)
