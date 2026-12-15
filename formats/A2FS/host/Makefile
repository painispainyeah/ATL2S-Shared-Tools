CXX ?= g++

CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic

BUILD := build
TARGET := $(BUILD)/a2fs-tool

A2FS_SOURCE := ../../../../HYPER/formats/A2FS/core/ondisk.cpp
A2FS_INCLUDE := ../../../../HYPER/formats/A2FS/include
A2FS_HEADER := $(A2FS_INCLUDE)/a2fs/ondisk.hpp

all: $(TARGET)

$(TARGET): a2fs-tool.cpp $(A2FS_SOURCE) $(A2FS_HEADER)
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(A2FS_INCLUDE) \
		a2fs-tool.cpp $(A2FS_SOURCE) -o $(TARGET)

clean:
	rm -rf $(BUILD)

.PHONY: all clean