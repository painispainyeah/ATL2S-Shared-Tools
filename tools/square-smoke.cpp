#include <stdint.h>
static inline int32_t square_write(const char* text, unsigned length) {
    int32_t result;
    asm volatile("int $0x80"
        : "=a"(result)
        : "a"(1u), "b"((unsigned)text), "c"(length), "d"(0u)
        : "memory", "cc");
    return result;
}

extern "C" int main() {
    static const char message[] = "A2CC-SQUARE generated application works.\n";
    square_write(message, sizeof(message) - 1);
    return 0;
}
