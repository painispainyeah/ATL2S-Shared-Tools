
CXX ?= g++
LD ?= ld

BUILD ?= ./build
PACKER ?= ../../../../formats/A2EX/build/a2ex-pack

CXXFLAGS := -m32 -march=i386 -std=c++17 -O2 -Wall -Wextra \
	-ffreestanding -fno-exceptions -fno-rtti \
	-fno-stack-protector -fno-pic -fno-pie \
	-fno-builtin -fno-unwind-tables \
	-fno-asynchronous-unwind-tables

all: $(BUILD)/editor-square.a2ex

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/editor-square.o: editor.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/editor-square.elf: $(BUILD)/editor-square.o linker.ld
	$(LD) -m elf_i386 -nostdlib -static -T linker.ld --build-id=none -o $@ $(BUILD)/editor-square.o

$(BUILD)/editor-square.a2ex: $(BUILD)/editor-square.elf
	$(PACKER) --arch square $< $@

clean:
	rm -f $(BUILD)/editor-square.o $(BUILD)/editor-square.elf $(BUILD)/editor-square.a2ex

.PHONY: all clean
