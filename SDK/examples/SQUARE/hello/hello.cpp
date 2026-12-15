#include <stdint.h>
static inline int32_t sys3(uint32_t n,uint32_t a,uint32_t b,uint32_t c){
 int32_t r; asm volatile("int $0x80":"=a"(r):"a"(n),"b"(a),"c"(b),"d"(c):"memory","cc");return r;
}
extern "C" [[noreturn]] void _start(){
 static const char msg[]="\nHello from ATL2S SQUARE Ring 3!\nA2EX i386 execution is working.\n";
 sys3(1,(uint32_t)msg,sizeof(msg)-1,0);sys3(0,0,0,0);for(;;)asm volatile("hlt");
}
