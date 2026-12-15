// ATL2S SQUARE Ring 3 text editor. Deliberately uses only SQUARE syscalls 0-5.
#include <stdint.h>
static const uint32_t DOC_CAP=4096, PATH_CAP=256;
static char doc[DOC_CAP], path[PATH_CAP];
static uint32_t len=0,pos=0;
static bool dirty=false;
static inline int32_t call3(uint32_t n,uint32_t a,uint32_t b,uint32_t c){
 int32_t r;asm volatile("int $0x80":"=a"(r):"a"(n),"b"(a),"c"(b),"d"(c):"memory","cc");return r;
}
static uint32_t slen(const char*s){uint32_t n=0;while(s[n])n++;return n;}
static void write(const char*s){call3(1,(uint32_t)s,slen(s),0);}
static void put(char c){call3(1,(uint32_t)&c,1,0);}
static uint8_t key(){return (uint8_t)call3(2,0,0,0);}
static void clear(){call3(5,0,0,0);}
static void number(uint32_t n){char b[11];uint32_t k=0;do{b[k++]=char('0'+n%10);n/=10;}while(n&&k<10);while(k)put(b[--k]);}
static void redraw(){
 clear();write("ATL2S SQUARE TEXT EDITOR\n");
 write("File: ");write(path);write(dirty?"  [modified]\n":"\n");
 write("Ctrl+S save | Ctrl+Q quit | arrows move | Home/End | Del/Backspace\n");
 write("---------------------------------------------------------------\n");
 for(uint32_t i=0;i<=len;i++){if(i==pos)write("<|>");if(i<len)put(doc[i]);}
 write("\n\nPosition ");number(pos);write("/");number(len);
}
static bool input_path(){
 write("ATL2S SQUARE TEXT EDITOR\nFile path: ");uint32_t n=0;
 for(;;){uint8_t k=key();if(k=='\r'||k=='\n'){path[n]=0;put('\n');return n!=0;}
 if(k==8||k==127){if(n){--n;put('\b');put(' ');put('\b');}continue;}
 if(k>=32&&k<=126&&n<PATH_CAP-1){path[n++]=(char)k;put((char)k);}}
}
static bool load(){
 int32_t r=call3(3,(uint32_t)path,(uint32_t)doc,DOC_CAP-1);
 if(r==-7){len=0;doc[0]=0;return true;}
 if(r<0){write("A2FS read failed: ");number((uint32_t)-r);put('\n');return false;}
 len=(uint32_t)r;if(len>=DOC_CAP)len=DOC_CAP-1;doc[len]=0;pos=len;return true;
}
static void save(){int32_t r=call3(4,(uint32_t)path,(uint32_t)doc,len);if(r<0){write("\nSave failed: ");number((uint32_t)-r);put('\n');}else{dirty=false;write("\nSaved.\n");}}
static void insert(char c){if(len>=DOC_CAP-1)return;for(uint32_t i=len;i>pos;i--)doc[i]=doc[i-1];doc[pos++]=c;len++;doc[len]=0;dirty=true;}
static void backspace(){if(!pos)return;for(uint32_t i=pos-1;i+1<len;i++)doc[i]=doc[i+1];--pos;--len;doc[len]=0;dirty=true;}
static void del(){if(pos>=len)return;for(uint32_t i=pos;i+1<len;i++)doc[i]=doc[i+1];--len;doc[len]=0;dirty=true;}
static uint32_t line_start(uint32_t p){while(p&&doc[p-1]!='\n')--p;return p;}
static uint32_t line_end(uint32_t p){while(p<len&&doc[p]!='\n')++p;return p;}
static void move_up(){uint32_t col=pos-line_start(pos),s=line_start(pos);if(!s)return;uint32_t e=s-1,ps=line_start(e),t=ps+col;pos=t>e?e:t;}
static void move_down(){uint32_t col=pos-line_start(pos),e=line_end(pos);if(e>=len)return;uint32_t s=e+1,ne=line_end(s),t=s+col;pos=t>ne?ne:t;}
extern "C" [[noreturn]] void _start(){
 if(!input_path()){write("No path.\n");call3(0,1,0,0);for(;;){}}
 if(!load()){call3(0,1,0,0);for(;;){}}
 redraw();bool quit_armed=false;
 for(;;){uint8_t k=key();
 if(k==19){save();redraw();continue;}
 if(k==17){if(dirty&&!quit_armed){quit_armed=true;write("\nUnsaved changes. Ctrl+Q again discards.\n");continue;}call3(0,0,0,0);for(;;){}}
 if(k==0x80){move_up();}else if(k==0x81){move_down();}else if(k==0x82){if(pos)--pos;}else if(k==0x83){if(pos<len)++pos;}
 else if(k==0x84){pos=line_start(pos);}else if(k==0x85){pos=line_end(pos);}else if(k==0x86){del();}
 else if(k==8||k==127){backspace();}else if(k=='\r'||k=='\n'){insert('\n');}else if(k=='\t'){insert('\t');}
 else if(k>=32&&k<=126){insert((char)k);}else continue;
 quit_armed=false;redraw();
 }
}
