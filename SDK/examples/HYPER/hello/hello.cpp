
// ATL2S Hello World
// Ring 3 application test.

extern "C" long a2syscall(
    unsigned long number,
    unsigned long arg1,
    unsigned long arg2,
    unsigned long arg3
) {
    register unsigned long rax asm("rax") = number;
    register unsigned long rdi asm("rdi") = arg1;
    register unsigned long rsi asm("rsi") = arg2;
    register unsigned long rdx asm("rdx") = arg3;

    asm volatile(
        "int $0x80"
        : "+a"(rax)
        : "D"(rdi), "S"(rsi), "d"(rdx)
        : "rcx", "r11", "memory"
    );

    return (long)rax;
}

extern "C" [[noreturn]] void _start() {
    static const char message[] =
        "\nHello from ATL2S HYPER Ring 3!\n"
        "A2EX execution is working.\n";

    a2syscall(1, (unsigned long)message,
              sizeof(message) - 1, 0);

    a2syscall(0, 0, 0, 0);

    while (true) {
        asm volatile("pause");
    }
}
