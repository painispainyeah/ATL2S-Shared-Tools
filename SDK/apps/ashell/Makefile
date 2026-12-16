PLATFORM ?= hyper
A2EX_PACK ?= ../../../formats/A2EX/build/a2ex-pack
BUILD := build/$(PLATFORM)

CXXFLAGS_COMMON := -std=c++17 -O2 -Wall -Wextra -Wpedantic \
	-ffreestanding -fno-exceptions -fno-rtti -fno-stack-protector \
	-fno-pic -fno-pie -fno-builtin -fno-unwind-tables \
	-fno-asynchronous-unwind-tables -mno-red-zone -mno-mmx \
	-mno-sse -mno-sse2

ifeq ($(PLATFORM),hyper)
CXX = x86_64-linux-gnu-g++
ARCH_FLAGS := -m64 -mno-red-zone -mcmodel=small
A2EX_ARCH := hyper
else ifeq ($(PLATFORM),square)
CXX = i686-linux-gnu-g++
ARCH_FLAGS := -m32
A2EX_ARCH := square
else
$(error Unsupported PLATFORM '$(PLATFORM)'; use hyper or square)
endif

CXXFLAGS := $(CXXFLAGS_COMMON) $(ARCH_FLAGS)
LDFLAGS := $(ARCH_FLAGS) -nostdlib -static -no-pie \
	-Wl,-Ttext-segment=0x40000000 -Wl,-e,_start -Wl,--build-id=none

.PHONY: all package clean
all: $(BUILD)/ashell-$(PLATFORM).elf

$(BUILD):
	mkdir -p $@

$(BUILD)/ashell.o: ashell.cpp platform.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/platform.o: platform_$(PLATFORM).cpp platform.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/ashell-$(PLATFORM).elf: $(BUILD)/ashell.o $(BUILD)/platform.o
	$(CXX) $(CXXFLAGS) $(LDFLAGS) $^ -o $@

package: $(BUILD)/ashell-$(PLATFORM).elf
	$(A2EX_PACK) --arch $(A2EX_ARCH) $< $(BUILD)/ashell-$(PLATFORM).a2ex

clean:
	rm -rf build
