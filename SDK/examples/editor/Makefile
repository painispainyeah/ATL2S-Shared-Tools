
CXX := g++

CXXFLAGS := \
	-std=c++17 \
	-O2 \
	-Wall \
	-Wextra \
	-Wpedantic \
	-ffreestanding \
	-fno-exceptions \
	-fno-rtti \
	-fno-stack-protector \
	-fno-pic \
	-fno-pie \
	-fno-builtin \
	-mno-red-zone \
	-mcmodel=small

LDFLAGS := \
	-nostdlib \
	-static \
	-no-pie \
	-Wl,-Ttext-segment=0x40000000 \
	-Wl,-e,_start \
	-Wl,-z,max-page-size=0x1000 \
	-Wl,--build-id=none

TARGET := editor-hyper.elf
PACKAGE := editor-hyper.a2ex
SOURCE := editor.cpp
PACKER := ../../../formats/A2EX/build/a2ex-pack

.PHONY: all clean package

all: $(TARGET)

$(TARGET): $(SOURCE)
	$(CXX) $(CXXFLAGS) $(SOURCE) $(LDFLAGS) -o $@

package: $(TARGET)
	$(PACKER) --arch hyper $(TARGET) $(PACKAGE)

clean:
	rm -f $(TARGET) $(PACKAGE)
