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

TARGET := hello-hyper.elf
SOURCE := hello.cpp

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SOURCE)
	$(CXX) $(CXXFLAGS) $(SOURCE) $(LDFLAGS) -o $(TARGET)

clean:
	rm -f $(TARGET)
