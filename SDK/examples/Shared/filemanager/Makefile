PLATFORM ?= hyper
A2EX_PACK ?= ../../../../formats/A2EX/build/a2ex-pack
BUILD := build/$(PLATFORM)

CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Wpedantic \
	-ffreestanding -fno-exceptions -fno-rtti -fno-stack-protector \
	-fno-pic -fno-pie -fno-builtin -fno-unwind-tables \
	-fno-asynchronous-unwind-tables -mno-mmx -mno-sse -mno-sse2

ifeq ($(PLATFORM),hyper)
CXX = x86_64-linux-gnu-g++
ARCH_FLAGS := -m64 -mno-red-zone -mcmodel=small
A2EX_ARCH := hyper
else
$(error The file manager currently targets HYPER only)
endif

LDFLAGS := $(ARCH_FLAGS) -nostdlib -static -no-pie \
	-Wl,-Ttext-segment=0x40000000 -Wl,-e,_start -Wl,--build-id=none

.PHONY: all package clean
all: $(BUILD)/filemanager-hyper.elf

$(BUILD):
	mkdir -p $@

$(BUILD)/filemanager-hyper.elf: filemanager.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(ARCH_FLAGS) $< $(LDFLAGS) -o $@

package: $(BUILD)/filemanager-hyper.elf
	$(A2EX_PACK) --arch $(A2EX_ARCH) $< $(BUILD)/filemanager.a2ex

clean:
	rm -rf build
