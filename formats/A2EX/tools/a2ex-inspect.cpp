#include "a2ex/a2ex.hpp"
#include <fstream>
#include <cstring>
#include <iostream>
#include <iterator>
#include <vector>
int main(int argc,char**argv){if(argc!=2){std::cerr<<"usage: a2ex-inspect file.a2ex\n";return 2;}std::ifstream f(argv[1],std::ios::binary);if(!f){std::cerr<<"cannot open file\n";return 1;}std::vector<uint8_t>d((std::istreambuf_iterator<char>(f)),{});auto r=a2ex::validate_file(d.data(),d.size());if(!r.valid){std::cerr<<"invalid: "<<r.error<<"\n";return 1;}a2ex::Header h{};std::memcpy(&h,d.data(),64);std::cout<<"A2EX v"<<h.major_version<<"."<<h.minor_version<<"\nArchitecture: "<<(h.architecture==1?"i386":"x86-64")<<"\nPayload: "<<h.payload_size<<" bytes\n";return 0;}
