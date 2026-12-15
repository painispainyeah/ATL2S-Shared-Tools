#include "a2ex/a2ex.hpp"
#include <cstring>
#include <limits>
namespace a2ex {
static uint16_t r16(const uint8_t*p){return uint16_t(p[0])|(uint16_t(p[1])<<8);}
static uint32_t r32(const uint8_t*p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
static uint64_t r64(const uint8_t*p){return uint64_t(r32(p))|(uint64_t(r32(p+4))<<32);}
uint32_t crc32c(const void*d,size_t n,uint32_t seed){auto*p=(const uint8_t*)d;uint32_t c=~seed;for(size_t i=0;i<n;i++){c^=p[i];for(int b=0;b<8;b++)c=(c>>1)^(0x82F63B78u&(0u-(c&1u)));}return ~c;}
bool validate_header(const Header&h){
 if(memcmp(h.magic,"A2EX",4)||h.major_version!=1||h.minor_version>0||h.header_size!=64||h.abi_version!=1||h.flags||h.payload_offset!=64||!h.payload_size)return false;
 if(h.architecture!=1&&h.architecture!=2)return false;
 Header t=h;uint32_t expected=t.header_crc32c;t.header_crc32c=0;return crc32c(&t,sizeof(t))==expected;
}
ValidationResult validate_elf(const uint8_t*d,size_t n,Architecture a){
 auto fail=[](const char*s){return ValidationResult{false,s};};
 if(!d||n<16||d[0]!=0x7f||d[1]!='E'||d[2]!='L'||d[3]!='F')return fail("not ELF");
 uint8_t cls=a==Architecture::I386?1:2;uint16_t mach=a==Architecture::I386?3:62;
 if(d[4]!=cls||d[5]!=1||d[6]!=1)return fail("ELF class/data/version mismatch");
 size_t eh=cls==1?52:64,phmin=cls==1?32:56;if(n<eh||r16(d+16)!=2||r16(d+18)!=mach)return fail("expected static ET_EXEC for selected architecture");
 uint64_t po=cls==1?r32(d+28):r64(d+32);uint16_t es=cls==1?r16(d+40):r16(d+52),pe=cls==1?r16(d+42):r16(d+54),pn=cls==1?r16(d+44):r16(d+56);
 if(es<eh||!pn||pe<phmin||po>n||uint64_t(pn)>(n-po)/pe)return fail("invalid ELF program-header table");
 bool load=false;
 for(uint16_t i=0;i<pn;i++){const uint8_t*p=d+po+uint64_t(i)*pe;uint32_t type=r32(p);if(type==2||type==3)return fail("dynamic/interpreted ELF unsupported");if(type==1)load=true;}
 return load?ValidationResult{true,"valid static ELF"}:fail("ELF has no loadable segment");
}
ValidationResult validate_file(const uint8_t*d,size_t n){
 if (!d || n < 64) return {false, "short A2EX"};
 Header h{};
 memcpy(&h, d, 64);
 if (!validate_header(h)) return {false, "invalid A2EX header/checksum"};
 if (h.payload_offset > n || h.payload_size != n - h.payload_offset)
  return {false, "payload size mismatch"};
 if (crc32c(d + h.payload_offset, h.payload_size) != h.payload_crc32c)
  return {false, "payload checksum mismatch"};
 return validate_elf(d + h.payload_offset, size_t(h.payload_size), Architecture(h.architecture));
}
}
