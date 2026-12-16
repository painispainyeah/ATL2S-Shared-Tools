#include <stdint.h>
#include "platform.hpp"

uint64_t a2_call(uint64_t number,
                 uint64_t a,
                 uint64_t b,
                 uint64_t c,
                 uint64_t d,
                 uint64_t e)
{
    register uint64_t rax asm("rax") = number;
    register uint64_t rdi asm("rdi") = a;
    register uint64_t rsi asm("rsi") = b;
    register uint64_t rdx asm("rdx") = c;
    register uint64_t rcx asm("rcx") = d;
    register uint64_t r8  asm("r8")  = e;

    asm volatile("int $0x80"
        : "+a"(rax)
        : "D"(rdi), "S"(rsi), "d"(rdx), "c"(rcx), "r"(r8)
        : "r11", "memory");

    return rax;
}
