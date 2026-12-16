#include <stdint.h>
#include <stddef.h>

static uint64_t call(uint64_t number, uint64_t a=0, uint64_t b=0, uint64_t c=0)
{
    register uint64_t rax asm("rax")=number;
    register uint64_t rdi asm("rdi")=a;
    register uint64_t rsi asm("rsi")=b;
    register uint64_t rdx asm("rdx")=c;
    asm volatile("int $0x80" : "+a"(rax) : "D"(rdi),"S"(rsi),"d"(rdx) : "rcx","r11","memory");
    return rax;
}

static unsigned length(const char* s)
{
    unsigned n=0; while(s && s[n]) ++n; return n;
}
static bool equal(const char* a,const char* b)
{
    unsigned i=0;
    while(a[i] && b[i]) {
        char x=a[i],y=b[i];
        if(x>='a'&&x<='z') x-=32;
        if(y>='a'&&y<='z') y-=32;
        if(x!=y) return false;
        ++i;
    }
    return a[i]==0&&b[i]==0;
}
static void put(const char* s)
{
    if(s) call(1,(uint64_t)s,length(s));
}
static void newline(){ put("\n"); }
static void prompt(){ put("ATL2S> "); }

static void execute(char* line)
{
    if(equal(line,"HELP")) {
        put("COMMANDS: HELP, VER, CLS, LS [PATH], CAT PATH, WRITE PATH TEXT, EXIT\n");
    } else if(equal(line,"VER")) {
        put("ATL2S HYPER 0.2.0-DEV / TERMINAL 1.0\n");
    } else if(equal(line,"CLS")) {
        call(6);
    } else if(equal(line,"EXIT") || equal(line,"QUIT")) {
        put("Leaving terminal.\n");
        call(0,0);
    } else if(equal(line,"LS") || line[0]=='L' && line[1]=='S' && line[2]==' ') {
        const char* path=line[2]==' '?line+3:"/";
        char listing[1800]={};
        uint64_t n=call(15,(uint64_t)path,(uint64_t)listing,sizeof(listing)-1);
        if((int64_t)n<0) put("LS: directory unavailable.\n");
        else { listing[n<sizeof(listing)?n:sizeof(listing)-1]=0; put(listing); if(!n) put("(empty)\n"); }
    } else if(line[0]=='C' && line[1]=='A' && line[2]=='T' && line[3]==' ') {
        const char* path=line+4; char data[2048]={};
        uint64_t n=call(3,(uint64_t)path,(uint64_t)data,sizeof(data)-1);
        if((int64_t)n<0) put("CAT: file could not be read.\n");
        else { data[n<sizeof(data)?n:sizeof(data)-1]=0; put(data); if(!n || data[n-1]!='\n') newline(); }
    } else if(line[0]=='W' && line[1]=='R' && line[2]=='I' && line[3]=='T' && line[4]=='E' && line[5]==' ') {
        char* path=line+6; char* content=path;
        while(*content && *content!=' ') ++content;
        if(!*content) { put("Usage: WRITE /PATH TEXT\n"); return; }
        *content++=0;
        uint64_t r=call(4,(uint64_t)path,(uint64_t)content,length(content));
        put((int64_t)r==0?"File written.\n":"WRITE: operation failed.\n");
    } else if(line[0]) {
        put("Unknown command. Type HELP.\n");
    }
}

extern "C" [[noreturn]] void _start()
{
    char line[160]={};
    unsigned used=0;
    call(6);
    put("ATL2S HYPER TERMINAL 1.0\n");
    put("A standalone Ring 3 command-line application. Type HELP.\n\n");
    prompt();
    for(;;) {
        char c=(char)call(2);
        if(c=='\r' || c=='\n') {
            newline(); line[used]=0; execute(line);
            used=0; line[0]=0; prompt();
        } else if(c=='\b' || c==127) {
            if(used) { --used; line[used]=0; put("\b \b"); }
        } else if(c>=32 && c<127 && used+1<sizeof(line)) {
            line[used++]=c; line[used]=0;
            char one[2]={c,0}; put(one);
        }
    }
}
