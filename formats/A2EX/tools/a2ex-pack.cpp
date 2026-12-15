#include "a2ex/a2ex.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>
int main(int argc,char**argv){
 if(argc!=5||strcmp(argv[1],"--arch")){std::cerr<<"usage: a2ex-pack --arch square|hyper input.elf output.a2ex\n";return 2;}
 a2ex::Architecture arch;if(!strcmp(argv[2],"square"))arch=a2ex::Architecture::I386;else if(!strcmp(argv[2],"hyper"))arch=a2ex::Architecture::X86_64;else{std::cerr<<"unknown architecture\n";return 2;}
 std::ifstream in(argv[3],std::ios::binary);if(!in){std::cerr<<"cannot read input\n";return 1;}
 std::vector<uint8_t> elf((std::istreambuf_iterator<char>(in)),{});auto v=a2ex::validate_elf(elf.data(),elf.size(),arch);if(!v.valid){std::cerr<<"ELF validation failed: "<<v.error<<"\n";return 1;}
 a2ex::Header h{};memcpy(h.magic,"A2EX",4);h.major_version=1;h.header_size=64;h.architecture=uint16_t(arch);h.abi_version=1;h.payload_offset=64;h.payload_size=elf.size();h.payload_crc32c=a2ex::crc32c(elf.data(),elf.size());h.header_crc32c=0;h.header_crc32c=a2ex::crc32c(&h,sizeof(h));
 std::ofstream out(argv[4],std::ios::binary|std::ios::trunc);if(!out){std::cerr<<"cannot create output\n";return 1;}out.write((char*)&h,sizeof(h));out.write((char*)elf.data(),elf.size());if(!out){std::cerr<<"write failed\n";return 1;}
 std::cout<<"A2EX created: "<<argv[4]<<" ("<<(arch==a2ex::Architecture::I386?"i386":"x86-64")<<", "<<elf.size()<<" ELF bytes)\n";return 0;
}
