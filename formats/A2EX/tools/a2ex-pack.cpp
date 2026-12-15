
#include "a2ex/a2ex.hpp"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

static bool read_file(
    const char* path,
    std::vector<uint8_t>& output
)
{
    std::ifstream file(path, std::ios::binary);

    if (!file)
        return false;

    output.assign(
        std::istreambuf_iterator<char>(file),
        std::istreambuf_iterator<char>()
    );

    return !file.bad();
}

static bool write_file(
    const char* path,
    const std::vector<uint8_t>& data
)
{
    std::ofstream file(
        path,
        std::ios::binary | std::ios::trunc
    );

    if (!file)
        return false;

    file.write(
        reinterpret_cast<const char*>(data.data()),
        static_cast<std::streamsize>(data.size())
    );

    return file.good();
}

int main(int argc, char** argv)
{
    if (argc != 5 ||
        std::strcmp(argv[1], "--arch") != 0) {
        std::cerr
            << "Usage:\n"
            << "  a2ex-pack --arch hyper input.elf output.a2ex\n"
            << "  a2ex-pack --arch square input.elf output.a2ex\n";

        return 2;
    }

    a2ex::Architecture architecture;

    if (std::strcmp(argv[2], "hyper") == 0) {
        architecture = a2ex::Architecture::X86_64;
    } else if (std::strcmp(argv[2], "square") == 0) {
        architecture = a2ex::Architecture::I386;
    } else {
        std::cerr << "Unknown architecture: " << argv[2] << "\n";
        return 2;
    }

    std::vector<uint8_t> elf;

    if (!read_file(argv[3], elf)) {
        std::cerr << "Cannot read input ELF file.\n";
        return 1;
    }

    const auto validation =
        a2ex::validate_elf(
            elf.data(),
            elf.size(),
            architecture
        );

    if (!validation.valid) {
        std::cerr << "ELF validation failed: "
                  << validation.error << "\n";
        return 1;
    }

    a2ex::Header header{};

    std::memcpy(header.magic, "A2EX", 4);

    header.major_version = a2ex::kMajorVersion;
    header.minor_version = a2ex::kMinorVersion;
    header.header_size = a2ex::kHeaderSize;

    header.architecture =
        static_cast<uint16_t>(architecture);

    header.abi_version = a2ex::kAbiVersion;
    header.flags = a2ex::FlagNone;

    header.payload_offset = a2ex::kHeaderSize;
    header.payload_size = elf.size();

    header.payload_crc32c =
        a2ex::crc32c(elf.data(), elf.size());

    header.header_crc32c = 0;

    header.header_crc32c =
        a2ex::crc32c(&header, sizeof(header));

    std::vector<uint8_t> output(
        sizeof(header) + elf.size()
    );

    std::memcpy(
        output.data(),
        &header,
        sizeof(header)
    );

    std::memcpy(
        output.data() + sizeof(header),
        elf.data(),
        elf.size()
    );

    if (!write_file(argv[4], output)) {
        std::cerr << "Cannot write output A2EX file.\n";
        return 1;
    }

    std::cout << "A2EX created successfully.\n"
              << "Architecture: "
              << (architecture == a2ex::Architecture::X86_64
                    ? "x86-64" : "i386")
              << "\nPayload: " << elf.size() << " bytes"
              << "\nOutput: " << argv[4] << "\n";

    return 0;
}
