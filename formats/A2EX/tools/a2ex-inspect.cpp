
#include <a2ex/a2ex.hpp>

#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: a2ex-inspect <file.a2ex>\n";
        return 1;
    }

    std::ifstream file(argv[1], std::ios::binary);

    if (!file) {
        std::cerr << "Error: Could not open file: "
                  << argv[1] << "\n";
        return 1;
    }

    std::vector<uint8_t> data{
        std::istreambuf_iterator<char>(file),
        std::istreambuf_iterator<char>()
    };

    if (data.size() < sizeof(a2ex::Header)) {
        std::cerr << "Error: File is too small to contain an A2EX header.\n";
        return 1;
    }

    const auto* header =
        reinterpret_cast<const a2ex::Header*>(data.data());

    const a2ex::ValidationResult result =
        a2ex::validate_file(data.data(), data.size());

    std::cout << "ATL2S A2EX Executable Inspector\n";
    std::cout << "================================\n";

    std::cout << "File: " << argv[1] << "\n";
    std::cout << "Total size: " << data.size() << " bytes\n";

    std::cout << "\nFormat information\n";
    std::cout << "------------------\n";

    std::cout << "Magic: "
              << header->magic[0]
              << header->magic[1]
              << header->magic[2]
              << header->magic[3] << "\n";

    std::cout << "Version: "
              << header->major_version << "."
              << header->minor_version << "\n";

    std::cout << "Header size: "
              << header->header_size << " bytes\n";

    std::cout << "Architecture: ";

    switch (static_cast<a2ex::Architecture>(header->architecture)) {
        case a2ex::Architecture::I386:
            std::cout << "i386 (SQUARE)\n";
            break;

        case a2ex::Architecture::X86_64:
            std::cout << "x86_64 (HYPER)\n";
            break;

        default:
            std::cout << "Unknown (" << header->architecture << ")\n";
            break;
    }

    std::cout << "ABI version: "
              << header->abi_version << "\n";

    std::cout << "Flags: 0x"
              << std::hex << header->flags
              << std::dec << "\n";

    std::cout << "\nPayload information\n";
    std::cout << "--------------------\n";

    std::cout << "Payload offset: "
              << header->payload_offset << "\n";

    std::cout << "Payload size: "
              << header->payload_size << " bytes\n";

    std::cout << "Payload CRC32C: 0x"
              << std::hex << std::uppercase
              << header->payload_crc32c
              << std::dec << "\n";

    std::cout << "Header CRC32C: 0x"
              << std::hex << std::uppercase
              << header->header_crc32c
              << std::dec << "\n";

    std::cout << "\nValidation\n";
    std::cout << "----------\n";

    if (result.valid) {
        std::cout << "A2EX validation: PASSED\n";
        std::cout << "Executable structure: VALID\n";
        return 0;
    }

    std::cout << "A2EX validation: FAILED\n";
    std::cout << "Reason: "
              << (result.error ? result.error : "Unknown error")
              << "\n";

    return 1;
}
