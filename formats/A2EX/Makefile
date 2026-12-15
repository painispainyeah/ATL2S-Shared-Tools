CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic
BUILD := build
INCLUDE := include
.PHONY: all clean
all: $(BUILD)/a2ex-pack $(BUILD)/a2ex-inspect
$(BUILD):
	mkdir -p $@
$(BUILD)/a2ex-pack: tools/a2ex-pack.cpp core/a2ex.cpp include/a2ex/a2ex.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(INCLUDE) tools/a2ex-pack.cpp core/a2ex.cpp -o $@
$(BUILD)/a2ex-inspect: tools/a2ex-inspect.cpp core/a2ex.cpp include/a2ex/a2ex.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(INCLUDE) tools/a2ex-inspect.cpp core/a2ex.cpp -o $@
clean:
	rm -rf $(BUILD)
