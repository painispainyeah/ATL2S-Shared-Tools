
#pragma once

#include <cstddef>
#include <cstdint>

namespace a2ex {

static constexpr uint16_t kMajorVersion = 1;
static constexpr uint16_t kMinorVersion = 0;
static constexpr uint32_t kHeaderSize = 64;
static constexpr uint16_t kAbiVersion = 1;

enum class Architecture : uint16_t {
    I386   = 1,
    X86_64 = 2
};

enum Flags : uint32_t {
    FlagNone = 0
};

#pragma pack(push, 1)

struct Header {
    char magic[4];

    uint16_t major_version;
    uint16_t minor_version;

    uint32_t header_size;

    uint16_t architecture;
    uint16_t abi_version;

    uint32_t flags;

    uint64_t payload_offset;
    uint64_t payload_size;

    uint32_t payload_crc32c;
    uint32_t header_crc32c;

    uint8_t reserved[20];
};

#pragma pack(pop)

static_assert(sizeof(Header) == kHeaderSize,
              "A2EX header must be exactly 64 bytes");

struct ValidationResult {
    bool valid;
    const char* error;
};

uint32_t crc32c(
    const void* data,
    size_t length,
    uint32_t seed = 0
);

bool validate_header(const Header& header);

ValidationResult validate_elf(
    const uint8_t* data,
    size_t size,
    Architecture architecture
);

ValidationResult validate_file(
    const uint8_t* data,
    size_t size
);

}
