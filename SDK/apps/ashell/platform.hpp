#pragma once
#include <stdint.h>

// Shared UI calls a small logical syscall surface. Each architecture supplies
// the register-level int 0x80 adapter.
uint64_t a2_call(uint64_t number,
                 uint64_t a = 0,
                 uint64_t b = 0,
                 uint64_t c = 0,
                 uint64_t d = 0,
                 uint64_t e = 0);
