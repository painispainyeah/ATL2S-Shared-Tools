CXX := x86_64-linux-gnu-g++
LD := x86_64-linux-gnu-ld
PACKER := ../../../formats/A2EX/build/a2ex-pack
BUILD := build

CXXFLAGS := \
	-std=c++17 \
	-O2 \
	-Wall -Wextra \
	-ffreestanding \
	-fno-exceptions \
	-fno-rtti \
	-fno-stack-protector \
	-fno-pic \
	-fno-pie \
	-fno-builtin \
	-fno-unwind-tables \
	-fno-asynchronous-unwind-tables \
	-fno-use-cxa-atexit \
	-mno-red-zone \
	-mno-mmx \
	-mno-sse \
	-mno-sse2 \
	-mcmodel=small

.PHONY: all elf package clean

all: package

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/a2cc.o: a2cc.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/a2cc-hyper.elf: $(BUILD)/a2cc.o a2cc.ld
	$(LD) -nostdlib -static -T a2cc.ld -z max-page-size=0x1000 --build-id=none -o $@ $(BUILD)/a2cc.o

elf: $(BUILD)/a2cc-hyper.elf

package: $(BUILD)/a2cc-hyper.elf
	$(PACKER) --arch hyper $< a2cc-hyper.a2ex

clean:
	rm -rf $(BUILD) a2cc-hyper.a2ex
