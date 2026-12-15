#pragma once
#include <cstddef>
#include <cstdint>
namespace a2ex {
static constexpr uint16_t kMajorVersion=1, kMinorVersion=0, kAbiVersion=1;
static constexpr uint32_t kHeaderSize=64;
enum class Architecture:uint16_t { I386=1, X86_64=2 };
enum Flags:uint32_t { FlagNone=0 };
#pragma pack(push,1)
struct Header {
 char magic[4]; uint16_t major_version,minor_version; uint32_t header_size;
 uint16_t architecture,abi_version; uint32_t flags;
 uint64_t payload_offset,payload_size; uint32_t payload_crc32c,header_crc32c;
 uint8_t reserved[20];
};
#pragma pack(pop)
static_assert(sizeof(Header)==64,"A2EX header must be 64 bytes");
struct ValidationResult { bool valid; const char* error; };
uint32_t crc32c(const void*,size_t,uint32_t seed=0);
bool validate_header(const Header&);
ValidationResult validate_elf(const uint8_t*,size_t,Architecture);
ValidationResult validate_file(const uint8_t*,size_t);
}
