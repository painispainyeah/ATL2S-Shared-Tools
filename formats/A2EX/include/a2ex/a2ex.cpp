
#include "a2ex/a2ex.hpp"

#include <cstring>
#include <limits>

namespace a2ex {

static uint16_t read16(const uint8_t* p)
{
    return static_cast<uint16_t>(p[0]) |
           (static_cast<uint16_t>(p[1]) << 8);
}

static uint32_t read32(const uint8_t* p)
{
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

static uint64_t read64(const uint8_t* p)
{
    return static_cast<uint64_t>(read32(p)) |
           (static_cast<uint64_t>(read32(p + 4)) << 32);
}

uint32_t crc32c(
    const void* data,
    size_t length,
    uint32_t seed
)
{
    const auto* bytes =
        static_cast<const uint8_t*>(data);

    uint32_t crc = ~seed;

    for (size_t i = 0; i < length; ++i) {
        crc ^= bytes[i];

        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^
                (0x82F63B78u & (0u - (crc & 1u)));
        }
    }

    return ~crc;
}

bool validate_header(const Header& header)
{
    if (std::memcmp(header.magic, "A2EX", 4) != 0)
        return false;

    if (header.major_version != kMajorVersion)
        return false;

    if (header.minor_version > kMinorVersion)
        return false;

    if (header.header_size != kHeaderSize)
        return false;

    if (header.abi_version != kAbiVersion)
        return false;

    if (header.architecture !=
            static_cast<uint16_t>(Architecture::I386) &&
        header.architecture !=
            static_cast<uint16_t>(Architecture::X86_64))
        return false;

    if (header.flags != FlagNone)
        return false;

    if (header.payload_offset != kHeaderSize)
        return false;

    if (header.payload_size == 0)
        return false;

    Header copy = header;
    uint32_t expected = copy.header_crc32c;

    copy.header_crc32c = 0;

    return crc32c(&copy, sizeof(copy)) == expected;
}

ValidationResult validate_elf(
    const uint8_t* data,
    size_t size,
    Architecture architecture
)
{
    auto fail = [](const char* reason) {
        return ValidationResult{false, reason};
    };

    if (!data || size < 16)
        return fail("ELF file is too small");

    if (data[0] != 0x7F ||
        data[1] != 'E' ||
        data[2] != 'L' ||
        data[3] != 'F')
        return fail("Payload is not an ELF executable");

    const uint8_t elf_class = data[4];
    const uint8_t elf_data = data[5];
    const uint8_t elf_version = data[6];

    if (elf_data != 1)
        return fail("Only little-endian ELF is supported");

    if (elf_version != 1)
        return fail("Unsupported ELF version");

    uint16_t expected_machine = 0;
    uint8_t expected_class = 0;

    switch (architecture) {
        case Architecture::I386:
            expected_class = 1;
            expected_machine = 3;
            break;

        case Architecture::X86_64:
            expected_class = 2;
            expected_machine = 62;
            break;

        default:
            return fail("Unsupported A2EX architecture");
    }

    if (elf_class != expected_class)
        return fail("ELF architecture class mismatch");

    const size_t elf_header_size =
        elf_class == 1 ? 52 : 64;

    const size_t minimum_phdr_size =
        elf_class == 1 ? 32 : 56;

    if (size < elf_header_size)
        return fail("Incomplete ELF header");

    const uint16_t elf_type = read16(data + 16);
    const uint16_t machine = read16(data + 18);

    if (elf_type != 2)
        return fail("Only statically linked ET_EXEC ELF is supported");

    if (machine != expected_machine)
        return fail("ELF machine does not match A2EX architecture");

    uint64_t phoff;
    uint16_t phentsize;
    uint16_t phnum;
    uint16_t ehsize;

    if (elf_class == 1) {
        phoff = read32(data + 28);
        ehsize = read16(data + 40);
        phentsize = read16(data + 42);
        phnum = read16(data + 44);
    } else {
        phoff = read64(data + 32);
        ehsize = read16(data + 52);
        phentsize = read16(data + 54);
        phnum = read16(data + 56);
    }

    if (ehsize < elf_header_size)
        return fail("Invalid ELF header size");

    if (phnum == 0)
        return fail("ELF has no program headers");

    if (phentsize < minimum_phdr_size)
        return fail("Invalid ELF program header size");

    if (phoff > size)
        return fail("ELF program header offset is invalid");

    if (phnum >
        (std::numeric_limits<uint64_t>::max() - phoff) /
            phentsize)
        return fail("ELF program header table overflows");

    const uint64_t table_size =
        static_cast<uint64_t>(phnum) * phentsize;

    if (table_size > size - phoff)
        return fail("ELF program header table is truncated");

    for (uint16_t i = 0; i < phnum; ++i) {
        const uint8_t* ph =
            data + phoff +
            static_cast<uint64_t>(i) * phentsize;

        const uint32_t type = read32(ph);

        // PT_DYNAMIC = 2
        if (type == 2)
            return fail("Dynamic ELF executables are not supported");

        // PT_INTERP = 3
        if (type == 3)
            return fail("ELF requires an external interpreter");
    }

    return {true, "Valid static ELF executable"};
}

ValidationResult validate_file(
    const uint8_t* data,
    size_t size
)
{
    if (!data || size < sizeof(Header))
        return {false, "File is smaller than the A2EX header"};

    Header header{};

    std::memcpy(&header, data, sizeof(header));

    if (!validate_header(header))
        return {false, "Invalid A2EX header or checksum"};

    if (header.payload_offset > size)
        return {false, "A2EX payload offset is outside the file"};

    if (header.payload_size !=
        size - header.payload_offset)
        return {false, "A2EX payload size does not match file size"};

    const uint8_t* payload =
        data + header.payload_offset;

    if (crc32c(payload, header.payload_size) !=
        header.payload_crc32c)
        return {false, "A2EX payload checksum mismatch"};

    const auto architecture =
        static_cast<Architecture>(header.architecture);

    return validate_elf(
        payload,
        static_cast<size_t>(header.payload_size),
        architecture
    );
}

}
