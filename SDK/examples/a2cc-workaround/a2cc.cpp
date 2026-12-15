#include <stdint.h>
#include <stddef.h>

// ATL2S A2CC 0.4.1 - single-file native HYPER compiler.
// Freestanding C++17. Architecture follows the staged design used by chibicc:
// tokenization, declaration discovery, recursive-descent parsing, then x86-64
// code generation. It deliberately does not import third-party compiler code.
// Current language is a documented integer-oriented C++ subset. This is not
// an ISO C++ implementation; unsupported constructs must fail compilation.
// Integer arithmetic uses 64-bit machine slots; char/bool are accepted aliases.

static constexpr uint64_t SOURCE_CAP=32768, ELF_CAP=131072, PACKAGE_CAP=ELF_CAP+64;

static constexpr uint64_t USER_BASE=0x40000000ULL;

alignas(16) static char source_buffer[SOURCE_CAP];

alignas(16) static uint8_t elf_buffer[ELF_CAP];

alignas(16) static uint8_t package_buffer[PACKAGE_CAP];

// Verification buffers are deliberately separate from every compiler buffer.
alignas(16) static char source_verify_buffer[SOURCE_CAP];
alignas(16) static uint8_t package_verify_buffer[PACKAGE_CAP];

static inline uint64_t sc3(uint64_t n,uint64_t a,uint64_t b,uint64_t c){
    register uint64_t rax asm("rax")=n;
    register uint64_t rdi asm("rdi")=a;
    register uint64_t rsi asm("rsi")=b;
    register uint64_t rdx asm("rdx")=c;
    asm volatile("int $0x80":"+a"(rax):"D"(rdi),"S"(rsi),"d"(rdx):"rcx","r11","memory");
    return rax;
}

static inline uint64_t sc1(uint64_t n,uint64_t a){
    register uint64_t rax asm("rax")=n;
    register uint64_t rdi asm("rdi")=a;
    asm volatile("int $0x80":"+a"(rax):"D"(rdi):"rcx","r11","memory");
    return rax;
}

static void outn(const char*s,uint64_t n){
    sc3(1,(uint64_t)s,n,0);
}

static uint64_t slen(const char*s){
    uint64_t n=0;
    while(s[n])n++;
    return n;
}

static void out(const char*s){
    outn(s,slen(s));
}

static void putc(char c){
    outn(&c,1);
}

static void number(uint64_t v){
    char b[24];
    unsigned n=0;
    if(!v){
        putc('0');
        return;
    }

while(v&&n<sizeof(b)){
    b[n++]=char('0'+v%10);
    v/=10;
}

while(n)putc(b[--n]);
}

static char key(){
    return char(sc1(2,0));
}

static void line(char*b,uint64_t cap){
    uint64_t n=0;
    for(;;){
        char c=key();
        if(c=='\r'||c=='\n'){
            putc('\n');
            break;
        }

    if(c==8||c==127){
        if(n){
            --n;
            out("\b \b");
        }

    continue;
}

if(c>=32&&c<127&&n+1<cap){
    b[n++]=c;
    putc(c);
}

}

b[n]=0;
}

static void quit(uint64_t c){
    sc1(0,c);
    for(;;)asm volatile("hlt");
}

static uint32_t crc32c(const uint8_t*p,uint64_t n){
    uint32_t c=0xffffffffu;
    for(uint64_t i=0;i<n;i++){
        c^=p[i];
        for(int j=0;j<8;j++){
            uint32_t m=0u-(c&1u);
            c=(c>>1)^(0x82f63b78u&m);
        }

}

return ~c;
}

static void p16(uint8_t*p,uint16_t v){
    p[0]=uint8_t(v);
    p[1]=uint8_t(v>>8);
}

static void p32(uint8_t*p,uint32_t v){
    for(int i=0;i<4;i++)p[i]=uint8_t(v>>(i*8));
}

static void p64(uint8_t*p,uint64_t v){
    for(int i=0;i<8;i++)p[i]=uint8_t(v>>(i*8));
}

static bool eq(const char*a,const char*b){
    uint64_t i=0;
    while(a[i]&&a[i]==b[i])i++;
    return a[i]==b[i];
}

static bool bytes_equal(const uint8_t*a,const uint8_t*b,uint64_t n){
    for(uint64_t i=0;i<n;i++)if(a[i]!=b[i])return false;
    return true;
}

static void print_address(const char*label,const void*address){
    out(label);
    number(reinterpret_cast<uint64_t>(address));
    putc('\n');
}

struct Emit{
    uint8_t*p;
    uint32_t n,cap;
    bool bad;
    void b(uint8_t x){
        if(n>=cap){
            bad=true;
            return;
        }

    p[n++]=x;
}

void d(uint32_t x){
    for(int i=0;i<4;i++)b(uint8_t(x>>(8*i)));
}

void q(uint64_t x){
    for(int i=0;i<8;i++)b(uint8_t(x>>(8*i)));
}

uint32_t j32(uint8_t op){
    b(op);
    uint32_t at=n;
    d(0);
    return at;
}

uint32_t jcc(uint8_t cc){
    b(0x0f);
    b(cc);
    uint32_t at=n;
    d(0);
    return at;
}

void patch(uint32_t at,uint32_t target){
    if(at+4>n){
        bad=true;
        return;
    }

int32_t r=int32_t(target)-int32_t(at+4);
p32(p+at,uint32_t(r));
}

}
;

enum TK:uint8_t{
    T_END,T_ID,T_NUM,T_STR,T_CHAR,T_P}
;

struct Tok{
    TK k;
    uint16_t pos,len;
    uint64_t val;
}
;

static Tok toks[12000];
static uint32_t ntok;

static bool ident0(char c){
    return(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';
}

static bool ident(char c){
    return ident0(c)||(c>='0'&&c<='9');
}

static bool lex(const char*s){
    ntok=0;
    uint32_t i=0;
    while(s[i]){
        char c=s[i];
        if(c==' '||c=='\t'||c=='\r'||c=='\n'){
            i++;
            continue;
        }

    if(c=='/'&&s[i+1]=='/'){
        while(s[i]&&s[i]!='\n')i++;
        continue;
    }

if(c=='/'&&s[i+1]=='*'){
    i+=2;
    while(s[i]&&!(s[i]=='*'&&s[i+1]=='/'))i++;
    if(!s[i])return false;
    i+=2;
    continue;
}

if(ntok+1>=12000)return false;
Tok&t=toks[ntok++];
t.pos=uint16_t(i);
t.len=0;
t.val=0;
if(ident0(c)){
    t.k=T_ID;
    while(ident(s[i])){
        i++;
        t.len++;
    }

}

else if(c>='0'&&c<='9'){
    t.k=T_NUM;
    uint64_t v=0;
    while(s[i]>='0'&&s[i]<='9'){
        uint32_t d=s[i++]-'0';
        if(v>(UINT64_MAX-d)/10)return false;
        v=v*10+d;
        t.len++;
    }

t.val=v;
}

else if(c=='"'||c=='\''){
    char q=c;
    i++;
    t.k=(q=='"'?T_STR:T_CHAR);
    uint64_t v=0;
    uint32_t count=0;
    while(s[i]&&s[i]!=q){
        char x=s[i++];
        if(x=='\\'){
            char e=s[i++];
            if(e=='n')x='\n';
            else if(e=='t')x='\t';
            else if(e=='0')x=0;
            else x=e;
        }

    if(count<8)v|=(uint64_t(uint8_t(x))<<(count*8));
    count++;
}

if(s[i]!=q)return false;
i++;
t.len=uint16_t(i-t.pos);
t.val=v;
}

else{
    t.k=T_P;
    static const char*ops[]={
        "<<=",">>=","==","!=","<=",">=","&&","||","<<",">>","++","--","+=","-=","*=","/=","%=","&=","|=","^=","->","::"}
    ;
    bool found=false;
    for(auto op:ops){
        uint32_t z=0;
        while(op[z]&&s[i+z]==op[z])z++;
        if(!op[z]){
            t.len=uint16_t(z);
            i+=z;
            found=true;
            break;
        }

}

if(!found){
    t.len=1;
    i++;
}

}

}

toks[ntok++]={
    T_END,uint16_t(i),0,0}
;
return true;
}

static const char*src;
static uint32_t ti;
static Emit*e;

static bool textis(const Tok&t,const char*s){
    uint32_t n=0;
    while(s[n])n++;
    if(t.len!=n)return false;
    for(uint32_t i=0;i<n;i++)if(src[t.pos+i]!=s[i])return false;
    return true;
}

static bool is(const char*s){
    return textis(toks[ti],s);
}

static bool take(const char*s){
    if(is(s)){
        ti++;
        return true;
    }

return false;
}

static bool need(const char*s){
    return take(s);
}

static Tok next(){
    return toks[ti++];
}

static bool idtok(){
    return toks[ti].k==T_ID;
}

static void emit_mov_rax(uint64_t v){
    e->b(0x48);
    e->b(0xb8);
    e->q(v);
}

static void load(int32_t d){
    e->b(0x48);
    e->b(0x8b);
    e->b(0x85);
    e->d(uint32_t(d));
}

static void store(int32_t d){
    e->b(0x48);
    e->b(0x89);
    e->b(0x85);
    e->d(uint32_t(d));
}
static void adjust_var(int32_t d,bool increment,bool postfix){
    load(d);
    if(postfix)e->b(0x50);
    e->b(0x48); e->b(0x83); e->b(increment?0xc0:0xe8); e->b(1);
    store(d);
    if(postfix)e->b(0x58);
}

static void testrax(){
    e->b(0x48);
    e->b(0x85);
    e->b(0xc0);
}

static void syscall_exit(){
    e->b(0x48);
    e->b(0x89);
    e->b(0xc7);
    e->b(0xb8);
    e->d(0);
    e->b(0xcd);
    e->b(0x80);
    e->b(0x0f);
    e->b(0x0b);
}

struct Var{
    char name[48];
    int32_t disp;
    uint8_t type;
    bool used;
}
;
struct Fn{
    char name[48];
    uint32_t start,end;
    uint8_t argc;
    char args[6][48];
    uint8_t argtype[6];
    uint8_t rettype;
    uint32_t entry;
}
;

static Var vars[256];
static uint32_t nv;
static Fn funcs[128];
static uint32_t nf;
static uint32_t call_at[1024],call_fn[1024],ncalls;

static uint32_t str_patch[256],str_off[256],str_len[256],nstrings;

static uint8_t str_data[8192];
static uint32_t str_used;

static int findvar(const char*n){
    for(int i=int(nv)-1;i>=0;i--)if(vars[i].used&&eq(vars[i].name,n))return i;
    return -1;
}

static int findfn(const char*n){
    for(uint32_t i=0;i<nf;i++)if(eq(funcs[i].name,n))return int(i);
    return -1;
}

static void copyname(char*d,const Tok&t){
    uint32_t n=t.len;
    if(n>47)n=47;
    for(uint32_t i=0;i<n;i++)d[i]=src[t.pos+i];
    d[n]=0;
}

static bool type_start(){
    return is("int")||is("char")||is("bool")||is("void")||is("long")||is("short")||is("unsigned")||is("signed")||is("const")||is("static");
}

static uint8_t parse_type(){
    while(take("const")||take("static")||take("unsigned")||take("signed")){
    }

uint8_t t=1;
if(take("void"))t=0;
else if(take("char"))t=2;
else if(take("bool"))t=3;
else if(take("long")){
    take("int");
    t=1;
}

else if(take("short")){
    take("int");
    t=1;
}

else if(take("int"))t=1;
else return 255;
while(take("*"))t=4;
return t;
}

static bool discover(){
    nf=0;
    ti=0;
    while(toks[ti].k!=T_END){
        uint8_t rt=parse_type();
        if(rt==255)return false;
        if(!idtok())return false;
        Tok name=next();
        if(nf>=128)return false;
        Fn&f=funcs[nf];
        copyname(f.name,name);
        f.rettype=rt;
        f.argc=0;
        if(!need("("))return false;
        if(!take(")")){
            for(;;){
                uint8_t at=parse_type();
                if(at==255||!idtok()||f.argc>=6)return false;
                Tok a=next();
                copyname(f.args[f.argc],a);
                f.argtype[f.argc++]=at;
                if(take(")"))break;
                if(!need(","))return false;
            }

    }

if(!need("{"))return false;
    f.start=ti;
    uint32_t depth=1;
    while(toks[ti].k!=T_END&&depth){
        if(is("{"))depth++;
            else if(is("}"))depth--;
        ti++;
    }

if(depth)return false;
f.end=ti-1;
nf++;
}

return nf>0&&findfn("main")>=0;
}

struct Loop{
    uint32_t br[64],co[64],nb,nc,cont;
}
;
static Loop loops[32];
static uint32_t nl;
static uint32_t stackbytes;
static bool failed;

static bool expr(int minp=1);

static int precedence(){
    if(is("=" )||is("+=" )||is("-=" )||is("*=" )||is("/=" )||is("%="))return 1;
    if(is("||"))return 2;
    if(is("&&"))return 3;
    if(is("|"))return 4;
    if(is("^"))return 5;
    if(is("&"))return 6;
    if(is("==")||is("!="))return 7;
    if(is("<")||is(">")||is("<=")||is(">="))return 8;
    if(is("<<")||is(">>"))return 9;
    if(is("+")||is("-"))return 10;
    if(is("*")||is("/")||is("%"))return 11;
    return 0;
}

static void binop(const char*op){
    if(eq(op,"+")){
        e->b(0x48);
        e->b(0x01);
        e->b(0xc8);
    }

else if(eq(op,"-")){
    e->b(0x48);
    e->b(0x29);
    e->b(0xc8);
}

else if(eq(op,"*")){
    e->b(0x48);
    e->b(0x0f);
    e->b(0xaf);
    e->b(0xc1);
}

else if(eq(op,"/")||eq(op,"%")){
    e->b(0x48);
    e->b(0x99);
    e->b(0x48);
    e->b(0xf7);
    e->b(0xf9);
    if(eq(op,"%")){
        e->b(0x48);
        e->b(0x89);
        e->b(0xd0);
    }

}

else if(eq(op,"==")||eq(op,"!=")||eq(op,"<")||eq(op,">")||eq(op,"<=")||eq(op,">=")){
    e->b(0x48);
    e->b(0x39);
    e->b(0xc8);
    uint8_t cc=eq(op,"==")?0x94:eq(op,"!=")?0x95:eq(op,"<")?0x9c:eq(op,">")?0x9f:eq(op,"<=")?0x9e:0x9d;
    e->b(0x0f);
    e->b(cc);
    e->b(0xc0);
    e->b(0x48);
    e->b(0x0f);
    e->b(0xb6);
    e->b(0xc0);
}

else if(eq(op,"&")||eq(op,"|")||eq(op,"^")||eq(op,"<<")||eq(op,">>")){
    uint8_t opx=eq(op,"&")?0x21:eq(op,"|")?0x09:0x31;
    e->b(0x48);
    if(eq(op,"<<")||eq(op,">>")){
        e->b(0xd3);
        e->b(eq(op,"<<")?0xe0:0xf8);
    }

else{
    e->b(opx);
    e->b(0xc8);
}

}

}

static bool call_expr(const Tok&name){
    char nm[48];
    copyname(nm,name);
    int fi=findfn(nm);
    if(fi<0)return false;
    if(!need("("))return false;
    uint32_t argc=0;
    if(!take(")")){
        for(;;){
            if(argc>=6||!expr(2))return false;
            e->b(0x50);
            argc++;
            if(take(")"))break;
            if(!need(","))return false;
        }

}

if(argc!=funcs[fi].argc)return false;
static const uint8_t pops[]={
    0x5f,0x5e,0x5a,0x59}
;
for(int i=int(argc)-1;i>=0;i--){
    if(i>=4){
        e->b(0x41);
        e->b(i==4?0x58:0x59);
    }

else e->b(pops[i]);
}

uint32_t at=e->n;
e->b(0xe8);
e->d(0);
if(ncalls>=1024)return false;
call_at[ncalls]=at+1;
call_fn[ncalls]=uint32_t(fi);
ncalls++;
return true;
}

static bool primary(){
    if(take("(")){
        if(!expr())return false;
        return need(")");
    }

if(toks[ti].k==T_NUM||toks[ti].k==T_CHAR){
    uint64_t v=next().val;
    emit_mov_rax(v);
    return true;
}

if(toks[ti].k==T_STR){
    return false;
}

if(idtok()){
    Tok n=next();
    if(textis(n,"true")){
        emit_mov_rax(1);
        return true;
    }

if(textis(n,"false")){
    emit_mov_rax(0);
    return true;
}

char nm[48];
copyname(nm,n);
if(is("(")){
    ti--;
    return call_expr(next());
}

int v=findvar(nm);
if(v<0)return false;
load(vars[v].disp);
if(take("++")){e->b(0x50);e->b(0x48);e->b(0x83);e->b(0xc0);e->b(1);store(vars[v].disp);e->b(0x58);}
else if(take("--")){e->b(0x50);e->b(0x48);e->b(0x83);e->b(0xe8);e->b(1);store(vars[v].disp);e->b(0x58);}
return true;
}

return false;
}

static bool unary(){
    if(take("+"))return unary();
    if(take("-")){
        if(!unary())return false;
        e->b(0x48);
        e->b(0xf7);
        e->b(0xd8);
        return true;
    }

if(take("!")){
    if(!unary())return false;
    testrax();
    e->b(0x0f);
    e->b(0x94);
    e->b(0xc0);
    e->b(0x48);
    e->b(0x0f);
    e->b(0xb6);
    e->b(0xc0);
    return true;
}

if(take("~")){
    if(!unary())return false;
    e->b(0x48);
    e->b(0xf7);
    e->b(0xd0);
    return true;
}

if(take("++")||take("--")){
        bool inc=src[toks[ti-1].pos]=='+';
        if(!idtok())return false; Tok n=next(); char nm[48]; copyname(nm,n); int v=findvar(nm); if(v<0)return false; adjust_var(vars[v].disp,inc,false); return true;
    }
return primary();
}

static bool expr(int minp){
    if(!unary())return false;
    for(;;){
        int p=precedence();
        if(p<minp||!p)break;
        Tok op=next();
        char o[4]={
            0}
        ;
        for(uint32_t i=0;i<op.len&&i<3;i++)o[i]=src[op.pos+i];
        if(p==1)return false;
        if(eq(o,"&&")||eq(o,"||")){
            testrax();
            uint32_t skip=e->jcc(eq(o,"&&")?0x84:0x85);
            if(!expr(p+1))return false;
            testrax();
            e->b(0x0f);
            e->b(0x95);
            e->b(0xc0);
            e->b(0x48);
            e->b(0x0f);
            e->b(0xb6);
            e->b(0xc0);
            uint32_t done=e->j32(0xe9);
            e->patch(skip,e->n);
            emit_mov_rax(eq(o,"&&")?0:1);
            e->patch(done,e->n);
            continue;
        }

    e->b(0x50);
    if(!expr(p+1))return false;
    e->b(0x48);
    e->b(0x89);
    e->b(0xc1);
    e->b(0x58);
    e->b(0x48);
    e->b(0x87);
    e->b(0xc8);
    binop(o);
}

return !e->bad;
}

static bool declaration(bool semicolon=true){
    uint8_t ty=parse_type();
    if(ty==255||!idtok()||nv>=256)return false;
    Tok n=next();
    char nm[48];
    copyname(nm,n);
    if(findvar(nm)>=0)return false;
    Var&v=vars[nv++];
    for(int i=0;i<48;i++)v.name[i]=nm[i];
    v.type=ty;
    v.used=true;
    stackbytes+=8;
    v.disp=-int32_t(stackbytes);
    if(take("=")){
        if(!expr())return false;
    }

else emit_mov_rax(0);
store(v.disp);
return !semicolon||need(";");
}

static bool for_clause(){
    if(idtok()){
        Tok n=next();
        char nm[48];
        copyname(nm,n);
        int vi=findvar(nm);
        if(take("++")||take("--")){
            bool inc=src[toks[ti-1].pos]=='+';
            if(vi<0)return false;
            load(vars[vi].disp);
            e->b(0x48);
            e->b(0x83);
            e->b(0xc0);
            e->b(inc?1:0xff);
            store(vars[vi].disp);
            return true;
        }

    if(take("=")){
        if(vi<0||!expr())return false;
        store(vars[vi].disp);
        return true;
    }

if(take("+=" )||take("-=" )||take("*=" )||take("/=")){
    if(vi<0)return false;
    char op=src[toks[ti-1].pos];
    load(vars[vi].disp);
    e->b(0x50);
    if(!expr())return false;
    e->b(0x48);
    e->b(0x89);
    e->b(0xc1);
    e->b(0x58);
    e->b(0x48);
    e->b(0x87);
    e->b(0xc8);
    char o[2]={
        op=='+'?'+':op=='-'?'-':op=='*'?'*':'/',0}
    ;
    binop(o);
    store(vars[vi].disp);
    return true;
}

ti--;
return expr();
}

return expr();
}

static bool statement();

static bool block(){
    if(!need("{"))return false;
        uint32_t base=nv;
        while(!is("}")&&toks[ti].k!=T_END){
        if(!statement())return false;
    }

if(!need("}"))return false;
for(uint32_t i=base;i<nv;i++)vars[i].used=false;
nv=base;
return true;
}

static bool statement(){
    if(take(";"))return true;
    if(is("{"))return block();
        if(take("return")){
            if(!take(";")){
                if(!expr()||!need(";"))return false;
            }

        e->b(0xc9);
        e->b(0xc3);
        return true;
    }

if(take("if")){
    if(!need("(")||!expr()||!need(")"))return false;
    testrax();
    uint32_t jf=e->jcc(0x84);
    if(!statement())return false;
    if(take("else")){
        uint32_t je=e->j32(0xe9);
        e->patch(jf,e->n);
        if(!statement())return false;
        e->patch(je,e->n);
    }

else e->patch(jf,e->n);
return true;
}

if(take("while")){
    if(nl>=32||!need("("))return false;
    uint32_t start=e->n;
    if(!expr()||!need(")"))return false;
    testrax();
    uint32_t je=e->jcc(0x84);
    Loop&l=loops[nl++];
    l.nb=l.nc=0;
    l.cont=start;
    if(!statement())return false;
    e->patch(e->j32(0xe9),start);
    uint32_t end=e->n;
    e->patch(je,end);
    for(uint32_t i=0;i<l.nb;i++)e->patch(l.br[i],end);
    for(uint32_t i=0;i<l.nc;i++)e->patch(l.co[i],start);
    nl--;
    return true;
}

if(take("do")){
    if(nl>=32)return false;
    uint32_t start=e->n;
    Loop&l=loops[nl++];
    l.nb=l.nc=0;
    l.cont=0;
    if(!statement()||!need("while")||!need("(") )return false;
    uint32_t cond=e->n;
    if(!expr()||!need(")")||!need(";"))return false;
    testrax();
    uint32_t back=e->jcc(0x85);
    e->patch(back,start);
    uint32_t end=e->n;
    for(uint32_t i=0;i<l.nb;i++)e->patch(l.br[i],end);
    for(uint32_t i=0;i<l.nc;i++)e->patch(l.co[i],cond);
    nl--;
    return true;
}

if(take("for")){
    if(nl>=32||!need("("))return false;
    if(type_start()){
        if(!declaration())return false;
    }

else if(!take(";")){
    if(!for_clause()||!need(";"))return false;
}

uint32_t cond=e->n;
if(!take(";")){
    if(!expr()||!need(";"))return false;
}

else emit_mov_rax(1);
testrax();
uint32_t exit=e->jcc(0x84);
uint32_t tobody=e->j32(0xe9);
uint32_t inc=e->n;
if(!take(")")){
    if(!for_clause()||!need(")"))return false;
}

e->patch(e->j32(0xe9),cond);
uint32_t body=e->n;
e->patch(tobody,body);
Loop&l=loops[nl++];
l.nb=l.nc=0;
l.cont=inc;
if(!statement())return false;
e->patch(e->j32(0xe9),inc);
uint32_t end=e->n;
e->patch(exit,end);
for(uint32_t i=0;i<l.nb;i++)e->patch(l.br[i],end);
for(uint32_t i=0;i<l.nc;i++)e->patch(l.co[i],inc);
nl--;
return true;
}

if(take("break")){
    if(!nl||!need(";"))return false;
    Loop&l=loops[nl-1];
    if(l.nb>=64)return false;
    l.br[l.nb++]=e->j32(0xe9);
    return true;
}

if(take("continue")){
    if(!nl||!need(";"))return false;
    Loop&l=loops[nl-1];
    if(l.nc>=64)return false;
    l.co[l.nc++]=e->j32(0xe9);
    return true;
}

if(type_start())return declaration();
if(take("cout")){
    while(take("<<")){
        if(toks[ti].k!=T_STR||nstrings>=256)return false;
        Tok st=next();
        uint32_t pos=st.pos+1;
        uint32_t end=st.pos+st.len-1;
        uint32_t off=str_used;
        for(uint32_t k=pos;k<end;k++){
            uint8_t c=uint8_t(src[k]);
            if(c=='\\'&&k+1<end){
                char x=src[++k];
                c=uint8_t(x=='n'?'\n':x=='t'?'\t':x);
            }

        if(str_used>=sizeof(str_data))return false;
        str_data[str_used++]=c;
    }

str_off[nstrings]=off;
str_len[nstrings]=str_used-off;
e->b(0x48);
e->b(0x8d);
e->b(0x3d);
str_patch[nstrings]=e->n;
e->d(0);
e->b(0x48);
e->b(0xc7);
e->b(0xc6);
e->d(str_len[nstrings]);
e->b(0xb8);
e->d(1);
e->b(0xcd);
e->b(0x80);
nstrings++;
}

return need(";");
}

if(take("cin"))return false;
// Input streams are not implemented in this ABI build.
if(idtok()){
    Tok n=next();
    char nm[48];
    copyname(nm,n);
    int vi=findvar(nm);
    if(take("=")){
        if(vi<0||!expr()||!need(";"))return false;
        store(vars[vi].disp);
        return true;
    }
if(take("++")){if(vi<0||!need(";"))return false;adjust_var(vars[vi].disp,true,false);return true;}
if(take("--")){if(vi<0||!need(";"))return false;adjust_var(vars[vi].disp,false,false);return true;}

if(take("+=" )||take("-=" )||take("*=" )||take("/=")){
    if(vi<0)return false;
    char op=src[toks[ti-1].pos];
    load(vars[vi].disp);
    e->b(0x50);
    if(!expr()||!need(";"))return false;
    e->b(0x48);
    e->b(0x89);
    e->b(0xc1);
    e->b(0x58);
    e->b(0x48);
    e->b(0x87);
    e->b(0xc8);
    char o[2]={
        op=='+'?'+':op=='-'?'-':op=='*'?'*':'/',0}
    ;
    binop(o);
    store(vars[vi].disp);
    return true;
}

if(is("(")){
    ti--;
    if(!call_expr(next())||!need(";"))return false;
    return true;
}

return false;
}

return false;
}

static bool compile_fn(uint32_t fi){
    Fn&f=funcs[fi];
    nv=0;
    stackbytes=0;
    ti=f.start;
    uint32_t pro=e->n;
    e->b(0x55);
    e->b(0x48);
    e->b(0x89);
    e->b(0xe5);
    e->b(0x48);
    e->b(0x81);
    e->b(0xec);
    uint32_t stackpatch=e->n;
    e->d(0);
    static const uint8_t stores[]={
        0xbd,0xb5,0x95,0x8d,0x85,0x8d}
    ;
    for(uint32_t i=0;i<f.argc;i++){
        Var&v=vars[nv++];
        for(int j=0;j<48;j++)v.name[j]=f.args[i][j];
        v.type=f.argtype[i];
        v.used=true;
        stackbytes+=8;
        v.disp=-int32_t(stackbytes);
        if(i<4){
            e->b(0x48);
            e->b(0x89);
            e->b(stores[i]);
            e->d(uint32_t(v.disp));
        }

    else{
        e->b(0x4c);
        e->b(0x89);
        e->b(i==4?0x85:0x8d);
        e->d(uint32_t(v.disp));
    }

}

while(ti<f.end){
    if(!statement())return false;
}

e->b(0x31);
e->b(0xc0);
e->b(0xc9);
e->b(0xc3);
uint32_t sz=(stackbytes+15)&~15u;
p32(e->p+stackpatch,sz);
f.entry=pro;
return !e->bad;
}

static bool buildelf(uint64_t*sz){
    src=source_buffer;
    if(!lex(source_buffer)||!discover())return false;
    for(uint32_t i=0;i<nf;i++)funcs[i].entry=0xffffffffu;
    Emit code={
        elf_buffer+0x1000,0,ELF_CAP-0x1000,false}
    ;
    e=&code;
    ncalls=0;
    nstrings=0;
    str_used=0;
    nl=0;
    uint32_t mainidx=uint32_t(findfn("main"));
    e->b(0xe8);
    uint32_t entrycall=e->n;
    e->d(0);
    e->b(0x48);
    e->b(0x89);
    e->b(0xc7);
    e->b(0xb8);
    e->d(0);
    e->b(0xcd);
    e->b(0x80);
    e->b(0x0f);
    e->b(0x0b);
    for(uint32_t i=0;i<nf;i++)if(!compile_fn(i))return false;
    for(uint32_t i=0;i<nstrings;i++){
        uint32_t target=code.n;
        for(uint32_t j=0;j<str_len[i];j++)code.b(str_data[str_off[i]+j]);
        code.patch(str_patch[i],target);
    }

for(uint32_t i=0;i<ncalls;i++){
    uint32_t fi=call_fn[i];
    if(funcs[fi].entry==0xffffffffu)return false;
    int32_t rel=int32_t(funcs[fi].entry)-int32_t(call_at[i]+4);
    p32(code.p+call_at[i],uint32_t(rel));
}

int32_t mr=int32_t(funcs[mainidx].entry)-int32_t(entrycall+4);
p32(code.p+entrycall,uint32_t(mr));
if(code.bad||!code.n)return false;
uint64_t total=0x1000+code.n;
if(total>ELF_CAP)return false;
for(int i=0;i<16;i++)elf_buffer[i]=0;
elf_buffer[0]=0x7f;
elf_buffer[1]='E';
elf_buffer[2]='L';
elf_buffer[3]='F';
elf_buffer[4]=2;
elf_buffer[5]=1;
elf_buffer[6]=1;
p16(elf_buffer+16,2);
p16(elf_buffer+18,62);
p32(elf_buffer+20,1);
p64(elf_buffer+24,USER_BASE);
p64(elf_buffer+32,64);
p16(elf_buffer+52,64);
p16(elf_buffer+54,56);
p16(elf_buffer+56,1);
uint8_t*ph=elf_buffer+64;
p32(ph,1);
p32(ph+4,5);
p64(ph+8,0x1000);
p64(ph+16,USER_BASE);
p64(ph+24,USER_BASE);
p64(ph+32,code.n);
p64(ph+40,code.n);
p64(ph+48,0x1000);
*sz=total;
return true;
}

static bool package(uint64_t es,uint64_t*ps){
    if(es+64>PACKAGE_CAP)return false;
    for(uint64_t i=0;i<es;i++)package_buffer[64+i]=elf_buffer[i];
    for(int i=0;i<64;i++)package_buffer[i]=0;
    package_buffer[0]='A';
    package_buffer[1]='2';
    package_buffer[2]='E';
    package_buffer[3]='X';
    p16(package_buffer+4,1);
    p16(package_buffer+6,0);
    p32(package_buffer+8,64);
    p16(package_buffer+12,2);
    p16(package_buffer+14,1);
    p32(package_buffer+16,0);
    p64(package_buffer+20,64);
    p64(package_buffer+28,es);
    p32(package_buffer+36,crc32c(package_buffer+64,es));
    p32(package_buffer+40,0);
    p32(package_buffer+40,crc32c(package_buffer,64));
    *ps=es+64;
    return true;
}

extern "C" void _start(){
    out("ATL2S A2CC 0.4.3 WORKAROUND\n");
    out("Isolated compiler buffers + source/output integrity checks\n\n");

    char in[256],dest[256];
    out("Source .cpp path: ");
    line(in,sizeof(in));
    out("Output .a2ex path: ");
    line(dest,sizeof(dest));

    if(!in[0]||!dest[0]||eq(in,dest)){
        out("Invalid input/output path.\n");
        quit(1);
    }

    out("\n--- Buffer layout ---\n");
    print_address("Source:          ",source_buffer);
    print_address("ELF:             ",elf_buffer);
    print_address("A2EX package:    ",package_buffer);
    print_address("Source verify:   ",source_verify_buffer);
    print_address("Package verify:  ",package_verify_buffer);

    out("\nReading source...\n");
    uint64_t r=sc3(3,(uint64_t)in,(uint64_t)source_buffer,SOURCE_CAP-1);
    if(int64_t(r)<0){
        out("Source read failed: ");
        number(uint64_t(-int64_t(r)));
        putc('\n');
        quit(2);
    }

    uint64_t source_size=r;
    if(source_size>=SOURCE_CAP){
        out("Source exceeds compiler buffer capacity.\n");
        quit(2);
    }
    source_buffer[source_size]=0;

    const uint32_t source_crc=crc32c(
        reinterpret_cast<const uint8_t*>(source_buffer),source_size);

    out("Source bytes: ");
    number(source_size);
    out("\nSource CRC32C: ");
    number(source_crc);
    out("\n\nCompiling...\n");

    uint64_t es=0,ps=0;
    if(!buildelf(&es)){
        out("Compilation failed: unsupported syntax, invalid declaration, unresolved function, or code limit.\n");
        quit(3);
    }

    // Detect accidental writes into the source buffer during compilation.
    if(crc32c(reinterpret_cast<const uint8_t*>(source_buffer),source_size)!=source_crc){
        out("FATAL: compiler modified its source buffer. Output was not written.\n");
        quit(4);
    }

    if(!package(es,&ps)){
        out("A2EX packaging failed.\n");
        quit(5);
    }

    // Packaging must not mutate the source or produce a malformed package.
    if(crc32c(reinterpret_cast<const uint8_t*>(source_buffer),source_size)!=source_crc){
        out("FATAL: packaging modified its source buffer. Output was not written.\n");
        quit(5);
    }

    if(ps<64||ps>PACKAGE_CAP||package_buffer[0]!='A'||package_buffer[1]!='2'||package_buffer[2]!='E'||package_buffer[3]!='X'){
        out("FATAL: generated A2EX package failed its in-memory sanity check.\n");
        quit(5);
    }

    const uint32_t package_crc=crc32c(package_buffer,ps);
    out("ELF bytes: ");
    number(es);
    out("\nA2EX bytes: ");
    number(ps);
    out("\nPackage CRC32C: ");
    number(package_crc);
    out("\n\nWriting output...\n");

    r=sc3(4,(uint64_t)dest,(uint64_t)package_buffer,ps);
    if(int64_t(r)<0){
        out("Output write failed: ");
        number(uint64_t(-int64_t(r)));
        putc('\n');
        quit(6);
    }

    // Read the output back into a third, independent buffer.
    r=sc3(3,(uint64_t)dest,(uint64_t)package_verify_buffer,PACKAGE_CAP);
    if(int64_t(r)<0){
        out("WARNING: output was written but could not be read back. Status: ");
        number(uint64_t(-int64_t(r)));
        putc('\n');
        quit(7);
    }

    if(r!=ps||!bytes_equal(package_buffer,package_verify_buffer,ps)||
       crc32c(package_verify_buffer,r)!=package_crc){
        out("FATAL: output read-back verification failed. Stored file differs from generated A2EX.\n");
        quit(7);
    }

    out("Output read-back verified.\n");

    // Re-read the original source after writing the output. This catches the
    // exact cross-file overwrite that motivated this workaround.
    r=sc3(3,(uint64_t)in,(uint64_t)source_verify_buffer,SOURCE_CAP-1);
    if(int64_t(r)<0){
        out("WARNING: output is valid, but original source could not be re-read. Status: ");
        number(uint64_t(-int64_t(r)));
        putc('\n');
        quit(8);
    }

    if(r!=source_size||
       crc32c(reinterpret_cast<const uint8_t*>(source_verify_buffer),r)!=source_crc){
        out("FATAL: SOURCE FILE CHANGED ON DISK DURING OUTPUT WRITE.\n");
        out("The A2EX output passed read-back verification, but A2FS altered the input file.\n");
        out("Do not trust this filesystem image until its allocator/write path is fixed.\n");
        quit(8);
    }

    out("Source read-back verified.\n");
    out("\nBuild successful: ");
    out(dest);
    out("\nAll integrity checks passed.\n");
    quit(0);
}
