#include <stdint.h>
#include "platform.hpp"

// SQUARE's i386 syscall frame uses EAX for the number, then
// EBX, ECX, EDX, ESI and EDI for up to five arguments.
// The SQUARE kernel must implement the matching logical calls 9-15
// and provide a VBE framebuffer before this backend is runnable.
uint64_t a2_call(uint64_t number,
                 uint64_t a,
                 uint64_t b,
                 uint64_t c,
                 uint64_t d,
                 uint64_t e)
{
    register uint32_t eax asm("eax") = static_cast<uint32_t>(number);
    register uint32_t ebx asm("ebx") = static_cast<uint32_t>(a);
    register uint32_t ecx asm("ecx") = static_cast<uint32_t>(b);
    register uint32_t edx asm("edx") = static_cast<uint32_t>(c);
    register uint32_t esi asm("esi") = static_cast<uint32_t>(d);
    register uint32_t edi asm("edi") = static_cast<uint32_t>(e);

    asm volatile("int $0x80"
        : "+a"(eax)
        : "b"(ebx), "c"(ecx), "d"(edx), "S"(esi), "D"(edi)
        : "memory", "cc");

    return static_cast<int32_t>(eax);
}
