CXX ?= x86_64-linux-gnu-g++
A2EX_PACK ?= ../../../formats/A2EX/build/a2ex-pack
BUILD := build
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Wpedantic \
	-ffreestanding -fno-exceptions -fno-rtti -fno-stack-protector \
	-fno-pic -fno-pie -fno-builtin -fno-unwind-tables \
	-fno-asynchronous-unwind-tables -mno-red-zone -mno-mmx \
	-mno-sse -mno-sse2 -mcmodel=small
LDFLAGS := -nostdlib -static -no-pie -Wl,-Ttext-segment=0x40000000 \
	-Wl,-e,_start -Wl,--build-id=none

.PHONY: all package clean
all: $(BUILD)/ashell-hyper.elf

$(BUILD):
	mkdir -p $@

$(BUILD)/ashell.o: ashell.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/ashell-hyper.elf: $(BUILD)/ashell.o
	$(CXX) $(CXXFLAGS) $(LDFLAGS) $< -o $@

package: $(BUILD)/ashell-hyper.elf
	$(A2EX_PACK) --arch hyper $< $(BUILD)/ashell.a2ex

clean:
	rm -rf $(BUILD)
