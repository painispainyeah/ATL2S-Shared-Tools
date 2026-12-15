CXX ?= g++
LD ?= ld
BUILD ?= ../../../../../build
PACKER ?= ../../../../../formats/A2EX/build/a2ex-pack
CXXFLAGS := -m32 -march=i386 -std=c++17 -O2 -Wall -Wextra -ffreestanding -fno-exceptions -fno-rtti -fno-stack-protector -fno-pic -fno-pie -fno-builtin -fno-unwind-tables -fno-asynchronous-unwind-tables
all: $(BUILD)/hello-square.a2ex
$(BUILD)/hello-square.o: hello.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@
$(BUILD)/hello-square.elf: $(BUILD)/hello-square.o linker.ld
	$(LD) -m elf_i386 -nostdlib -static -T linker.ld --build-id=none -o $@ $(BUILD)/hello-square.o
$(BUILD)/hello-square.a2ex: $(BUILD)/hello-square.elf
	$(PACKER) --arch square $< $@
clean:
	rm -f $(BUILD)/hello-square.o $(BUILD)/hello-square.elf $(BUILD)/hello-square.a2ex
.PHONY: all clean
