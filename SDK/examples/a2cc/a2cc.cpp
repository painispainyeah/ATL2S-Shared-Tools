#include <stdint.h>
#include <stddef.h>

// ATL2S A2CC 1.0.0
// Freestanding x86-64 C++ subset compiler for HYPER.
// No STL, heap, libc, or external runtime.
//
// Supported:
//   int, long, short, char, bool, void
//   functions, parameters, recursion, local variables
//   + - * / %, comparisons, logical and bitwise operators
//   assignments and compound assignments
//   if/else, while, do/while, for
//   break, continue, return
//   enum constants, scalar casts, sizeof, ternary expressions
//   integer literals in decimal/octal/hex/binary with C suffixes
//   local array initializers, string pointers, object-like #define/#undef
//   #ifdef/#ifndef/#else/#endif and integer cout output
//   cout << "string" << endl
//
// Output: ELF64 ET_EXEC inside a 64-byte A2EX container.

// Static memory budget: the user image is 2 MiB, and the tables below
// total about 1.6 MiB, leaving room for code. Limits were raised from the
// original 1.0.0 values (source 64 KiB, 16000 tokens, 128 functions,
// 2048 calls, 512 strings, 32 loops, 256 variables).
static constexpr uint64_t SOURCE_CAP = 131072;
static constexpr uint64_t TOKEN_CAP = 24000;
// HYPER's current shell loader copies a single PT_LOAD image into a 4 KiB
// user-image buffer. Keep generated code within that real platform limit.
static constexpr uint64_t MAX_LOAD_SEGMENT = 4096;
static constexpr uint64_t ELF_CAP = 0x1000 + MAX_LOAD_SEGMENT;
static constexpr uint64_t PACKAGE_CAP = ELF_CAP + 64;

static constexpr uint64_t USER_BASE = 0x40000000ULL;
static constexpr uint32_t FRAME_SIZE = 2048;
static constexpr uint32_t MAX_VARIABLES = 1024;
static constexpr uint32_t MAX_FUNCTIONS = 256;
static constexpr uint32_t MAX_CALLS = 8192;
static constexpr uint32_t MAX_STRINGS = 2048;
static constexpr uint32_t MAX_LOOPS = 64;
static constexpr uint32_t MAX_PATCHES = 128;

alignas(16) static char source_buffer[SOURCE_CAP];
alignas(16) static uint8_t elf_buffer[ELF_CAP];
alignas(16) static uint8_t package_buffer[PACKAGE_CAP];

static uint8_t string_data[65536];
static uint32_t string_used;

static char preprocessed_buffer[SOURCE_CAP];
static constexpr uint32_t MAX_MACROS = 96;
struct Macro { char name[64]; char value[256]; bool active; };
static Macro macros[MAX_MACROS];
static uint32_t macro_count;

static inline uint64_t syscall3(
    uint64_t number,
    uint64_t a,
    uint64_t b,
    uint64_t c
) {
    register uint64_t rax asm("rax") = number;
    register uint64_t rdi asm("rdi") = a;
    register uint64_t rsi asm("rsi") = b;
    register uint64_t rdx asm("rdx") = c;

    asm volatile(
        "int $0x80"
        : "+a"(rax)
        : "D"(rdi), "S"(rsi), "d"(rdx)
        : "rcx", "r11", "memory"
    );

    return rax;
}

static inline uint64_t syscall1(uint64_t number, uint64_t a) {
    register uint64_t rax asm("rax") = number;
    register uint64_t rdi asm("rdi") = a;

    asm volatile(
        "int $0x80"
        : "+a"(rax)
        : "D"(rdi)
        : "rcx", "r11", "memory"
    );

    return rax;
}

static uint64_t length(const char* s) {
    uint64_t n = 0;
    while (s[n]) ++n;
    return n;
}

static bool equal(const char* a, const char* b) {
    uint64_t i = 0;
    while (a[i] && b[i] && a[i] == b[i]) ++i;
    return a[i] == b[i];
}

static void write_text(const char* s) {
    syscall3(1, (uint64_t)s, length(s), 0);
}

static void write_char(char c) {
    syscall3(1, (uint64_t)&c, 1, 0);
}

static void write_number(uint64_t value) {
    char buffer[24];
    uint32_t n = 0;

    if (!value) {
        write_char('0');
        return;
    }

    while (value && n < sizeof(buffer)) {
        buffer[n++] = char('0' + value % 10);
        value /= 10;
    }

    while (n) write_char(buffer[--n]);
}

static char read_key() {
    return char(syscall1(2, 0));
}

static void read_line(char* buffer, uint64_t capacity) {
    uint64_t n = 0;

    for (;;) {
        char c = read_key();

        if (c == '\r' || c == '\n') {
            write_char('\n');
            break;
        }

        if (c == 8 || c == 127) {
            if (n) {
                --n;
                write_text("\b \b");
            }
            continue;
        }

        if (c >= 32 && c < 127 && n + 1 < capacity) {
            buffer[n++] = c;
            write_char(c);
        }
    }

    buffer[n] = 0;
}

[[noreturn]]
static void exit_program(uint64_t code) {
    syscall1(0, code);

    for (;;) {
        asm volatile("hlt");
    }
}

static void put16(uint8_t* p, uint16_t v) {
    p[0] = uint8_t(v);
    p[1] = uint8_t(v >> 8);
}

static void put32(uint8_t* p, uint32_t v) {
    for (uint32_t i = 0; i < 4; ++i)
        p[i] = uint8_t(v >> (i * 8));
}

static void put64(uint8_t* p, uint64_t v) {
    for (uint32_t i = 0; i < 8; ++i)
        p[i] = uint8_t(v >> (i * 8));
}

static uint32_t crc32c(const uint8_t* p, uint64_t n) {
    uint32_t crc = 0xFFFFFFFFu;

    for (uint64_t i = 0; i < n; ++i) {
        crc ^= p[i];

        for (uint32_t j = 0; j < 8; ++j) {
            uint32_t mask = 0u - (crc & 1u);
            crc = (crc >> 1) ^ (0x82F63B78u & mask);
        }
    }

    return ~crc;
}

enum TokenKind : uint8_t {
    TOK_END,
    TOK_IDENTIFIER,
    TOK_NUMBER,
    TOK_STRING,
    TOK_CHARACTER,
    TOK_OPERATOR
};

struct Token {
    TokenKind kind;
    uint32_t position;
    uint32_t length;
    uint64_t value;
};

static Token tokens[TOKEN_CAP];
static uint32_t token_count;

static bool identifier_start(char c) {
    return (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z') ||
           c == '_';
}

static bool identifier_char(char c) {
    return identifier_start(c) ||
           (c >= '0' && c <= '9');
}

static int find_macro(const char* name) {
    for (uint32_t i = 0; i < macro_count; ++i)
        if (macros[i].active && equal(macros[i].name, name))
            return int(i);
    return -1;
}

static bool append_preprocessed(uint32_t& used, const char* text, uint32_t count) {
    if (uint64_t(used) + count >= SOURCE_CAP)
        return false;
    for (uint32_t i = 0; i < count; ++i)
        preprocessed_buffer[used++] = text[i];
    return true;
}

static bool append_macro_expansion(uint32_t& output, const char* value, uint32_t depth, int parent_macro) {
    if (depth >= 8)
        return append_preprocessed(output, value, uint32_t(length(value)));
    uint32_t i = 0;
    while (value[i]) {
        if (value[i] == '"' || value[i] == '\'') {
            char quote = value[i];
            uint32_t start = i++;
            while (value[i]) {
                if (value[i] == '\\' && value[i + 1]) { i += 2; continue; }
                if (value[i++] == quote) break;
            }
            if (!append_preprocessed(output, value + start, i - start)) return false;
        }
        else if (identifier_start(value[i])) {
            uint32_t start = i++;
            while (identifier_char(value[i])) ++i;
            char name[64];
            uint32_t n = i - start;
            if (n >= sizeof(name)) {
                if (!append_preprocessed(output, value + start, n)) return false;
                continue;
            }
            for (uint32_t j = 0; j < n; ++j) name[j] = value[start + j];
            name[n] = 0;
            int macro = find_macro(name);
            if (macro >= 0 && macro != parent_macro) {
                if (!append_macro_expansion(output, macros[macro].value, depth + 1, macro)) return false;
            }
            else if (!append_preprocessed(output, value + start, n)) return false;
        }
        else {
            if (!append_preprocessed(output, value + i, 1)) return false;
            ++i;
        }
    }
    return true;
}

static bool preprocess_source() {
    macro_count = 0;
    uint32_t output = 0;
    uint32_t input = 0;
    bool block_comment = false;
    bool active = true;
    struct Conditional { bool parent; bool condition; bool had_else; };
    Conditional conditions[16];
    uint32_t conditional_depth = 0;

    while (source_buffer[input]) {
        uint32_t line_start = input;
        while (source_buffer[input] && source_buffer[input] != '\n') ++input;
        uint32_t line_end = input;
        if (source_buffer[input] == '\n') ++input;

        uint32_t first = line_start;
        while (first < line_end && (source_buffer[first] == ' ' || source_buffer[first] == '\t' || source_buffer[first] == '\r')) ++first;

        if (!block_comment && first < line_end && source_buffer[first] == '#') {
            uint32_t p = first + 1;
            while (p < line_end && (source_buffer[p] == ' ' || source_buffer[p] == '\t')) ++p;
            uint32_t word_start = p;
            while (p < line_end && identifier_char(source_buffer[p])) ++p;
            char directive[24];
            uint32_t word_len = p - word_start;
            if (word_len >= sizeof(directive)) return false;
            for (uint32_t i = 0; i < word_len; ++i) directive[i] = source_buffer[word_start + i];
            directive[word_len] = 0;
            while (p < line_end && (source_buffer[p] == ' ' || source_buffer[p] == '\t')) ++p;

            if (equal(directive, "ifdef") || equal(directive, "ifndef")) {
                if (conditional_depth >= 16 || p >= line_end) return false;
                uint32_t start = p;
                while (p < line_end && identifier_char(source_buffer[p])) ++p;
                char name[64];
                uint32_t n = p - start;
                if (!n || n >= sizeof(name)) return false;
                for (uint32_t i = 0; i < n; ++i) name[i] = source_buffer[start + i];
                name[n] = 0;
                bool exists = find_macro(name) >= 0;
                bool condition = equal(directive, "ifdef") ? exists : !exists;
                conditions[conditional_depth++] = {active, condition, false};
                active = active && condition;
            }
            else if (equal(directive, "if")) {
                if (conditional_depth >= 16) return false;
                uint32_t q = p;
                while (q < line_end && (source_buffer[q] == ' ' || source_buffer[q] == '\t')) ++q;
                bool condition = q < line_end && source_buffer[q] != '0';
                conditions[conditional_depth++] = {active, condition, false};
                active = active && condition;
            }
            else if (equal(directive, "else")) {
                if (!conditional_depth || conditions[conditional_depth - 1].had_else) return false;
                Conditional& c = conditions[conditional_depth - 1];
                c.had_else = true;
                active = c.parent && !c.condition;
            }
            else if (equal(directive, "endif")) {
                if (!conditional_depth) return false;
                active = conditions[--conditional_depth].parent;
            }
            else if (equal(directive, "define") && active) {
                uint32_t start = p;
                while (p < line_end && identifier_char(source_buffer[p])) ++p;
                uint32_t n = p - start;
                if (!n || n >= sizeof(macros[0].name) || (p < line_end && source_buffer[p] == '(')) return false;
                char name[64];
                for (uint32_t i = 0; i < n; ++i) name[i] = source_buffer[start + i];
                name[n] = 0;
                int existing = find_macro(name);
                uint32_t index;
                if (existing >= 0) index = uint32_t(existing);
                else {
                    if (macro_count >= MAX_MACROS) return false;
                    index = macro_count++;
                }
                Macro& m = macros[index];
                for (uint32_t i = 0; i <= n; ++i) m.name[i] = name[i];
                while (p < line_end && (source_buffer[p] == ' ' || source_buffer[p] == '\t')) ++p;
                uint32_t value_len = line_end - p;
                if (value_len >= sizeof(m.value)) return false;
                if (!value_len) { m.value[0] = '1'; m.value[1] = 0; }
                else {
                    for (uint32_t i = 0; i < value_len; ++i) m.value[i] = source_buffer[p + i];
                    m.value[value_len] = 0;
                }
                m.active = true;
            }
            else if (equal(directive, "undef") && active) {
                uint32_t start = p;
                while (p < line_end && identifier_char(source_buffer[p])) ++p;
                if (p > start && p - start < 64) {
                    char name[64];
                    uint32_t n = p - start;
                    for (uint32_t i = 0; i < n; ++i) name[i] = source_buffer[start + i];
                    name[n] = 0;
                    int index = find_macro(name);
                    if (index >= 0) macros[index].active = false;
                }
            }
            else if (equal(directive, "pragma") && active) {
                // Pragmas are intentionally ignored by this freestanding subset.
            }
            else if (!equal(directive, "define") && !equal(directive, "undef") &&
                     !equal(directive, "ifdef") && !equal(directive, "ifndef") &&
                     !equal(directive, "if") && !equal(directive, "else") &&
                     !equal(directive, "endif") && !equal(directive, "pragma")) {
                // #include and function-like macros need filesystem/token-paste
                // semantics that this single-file compiler does not yet expose.
                return false;
            }
        }
        else if (active) {
            uint32_t i = line_start;
            while (i < line_end) {
                char c = source_buffer[i];
                if (block_comment) {
                    if (c == '*' && i + 1 < line_end && source_buffer[i + 1] == '/') {
                        if (!append_preprocessed(output, source_buffer + i, 2)) return false;
                        i += 2; block_comment = false; continue;
                    }
                    if (!append_preprocessed(output, source_buffer + i, 1)) return false;
                    ++i; continue;
                }
                if (c == '/' && i + 1 < line_end && source_buffer[i + 1] == '*') {
                    if (!append_preprocessed(output, source_buffer + i, 2)) return false;
                    i += 2; block_comment = true; continue;
                }
                if (c == '/' && i + 1 < line_end && source_buffer[i + 1] == '/') {
                    if (!append_preprocessed(output, source_buffer + i, line_end - i)) return false;
                    i = line_end; continue;
                }
                if (c == '"' || c == '\'') {
                    char quote = c;
                    uint32_t start = i++;
                    while (i < line_end) {
                        if (source_buffer[i] == '\\' && i + 1 < line_end) { i += 2; continue; }
                        if (source_buffer[i++] == quote) break;
                    }
                    if (!append_preprocessed(output, source_buffer + start, i - start)) return false;
                    continue;
                }
                if (identifier_start(c)) {
                    uint32_t start = i++;
                    while (i < line_end && identifier_char(source_buffer[i])) ++i;
                    char name[64];
                    uint32_t n = i - start;
                    if (n < sizeof(name)) {
                        for (uint32_t j = 0; j < n; ++j) name[j] = source_buffer[start + j];
                        name[n] = 0;
                        int macro = find_macro(name);
                        if (macro >= 0) {
                            const char* value = macros[macro].value;
                            if (!append_macro_expansion(output, value, 0, macro)) return false;
                        }
                        else if (!append_preprocessed(output, source_buffer + start, n)) return false;
                    }
                    else if (!append_preprocessed(output, source_buffer + start, n)) return false;
                    continue;
                }
                if (!append_preprocessed(output, source_buffer + i, 1)) return false;
                ++i;
            }
        }

        if (active && !append_preprocessed(output, "\n", 1)) return false;
    }

    if (conditional_depth)
        return false;
    preprocessed_buffer[output] = 0;
    for (uint32_t i = 0; i <= output; ++i)
        source_buffer[i] = preprocessed_buffer[i];
    return true;
}

static bool lex_source() {
    token_count = 0;

    uint32_t i = 0;

    while (source_buffer[i]) {
        char c = source_buffer[i];

        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++i;
            continue;
        }

        if (c == '/' && source_buffer[i + 1] == '/') {
            while (source_buffer[i] && source_buffer[i] != '\n')
                ++i;
            continue;
        }

        if (c == '/' && source_buffer[i + 1] == '*') {
            i += 2;

            while (source_buffer[i] &&
                   !(source_buffer[i] == '*' &&
                     source_buffer[i + 1] == '/'))
                ++i;

            if (!source_buffer[i])
                return false;

            i += 2;
            continue;
        }

        if (token_count + 1 >= TOKEN_CAP)
            return false;

        Token& t = tokens[token_count++];

        t.position = i;
        t.length = 0;
        t.value = 0;

        if (identifier_start(c)) {
            t.kind = TOK_IDENTIFIER;

            while (identifier_char(source_buffer[i])) {
                ++i;
                ++t.length;
            }

            continue;
        }

        if (c >= '0' && c <= '9') {
            t.kind = TOK_NUMBER;

            uint32_t base = 10;
            if (source_buffer[i] == '0' &&
                (source_buffer[i + 1] == 'x' || source_buffer[i + 1] == 'X')) {
                base = 16;
                i += 2;
            }
            else if (source_buffer[i] == '0' &&
                     (source_buffer[i + 1] == 'b' || source_buffer[i + 1] == 'B')) {
                base = 2;
                i += 2;
            }
            else if (source_buffer[i] == '0' &&
                     source_buffer[i + 1] >= '0' && source_buffer[i + 1] <= '9') {
                base = 8;
            }

            uint32_t digits = 0;
            uint64_t value = 0;
            for (;;) {
                char d = source_buffer[i];
                uint32_t digit;
                if (d >= '0' && d <= '9') digit = uint32_t(d - '0');
                else if (d >= 'a' && d <= 'f') digit = uint32_t(d - 'a' + 10);
                else if (d >= 'A' && d <= 'F') digit = uint32_t(d - 'A' + 10);
                else break;
                if (digit >= base) break;
                if (value > (UINT64_MAX - digit) / base) return false;
                value = value * base + digit;
                ++i;
                ++digits;
            }
            if (!digits) return false;

            // C integer suffixes do not change the emitted 64-bit value.
            while (source_buffer[i] == 'u' || source_buffer[i] == 'U' ||
                   source_buffer[i] == 'l' || source_buffer[i] == 'L')
                ++i;

            t.length = i - t.position;
            t.value = value;
            continue;
        }

        if (c == '"' || c == '\'') {
            char quote = c;
            ++i;

            t.kind = quote == '"' ? TOK_STRING : TOK_CHARACTER;

            uint64_t value = 0;
            uint32_t character_count = 0;

            while (source_buffer[i] &&
                   source_buffer[i] != quote) {
                char x = source_buffer[i++];

                if (x == '\\') {
                    char escaped = source_buffer[i++];

                    if (!escaped)
                        return false;

                    if (escaped == 'n') x = '\n';
                    else if (escaped == 'r') x = '\r';
                    else if (escaped == 't') x = '\t';
                    else if (escaped == 'v') x = '\v';
                    else if (escaped == 'b') x = '\b';
                    else if (escaped == 'f') x = '\f';
                    else if (escaped == 'a') x = '\a';
                    else if (escaped == '\n') continue;
                    else if (escaped == 'x') {
                        uint32_t hex = 0, count = 0;
                        while (count < 2) {
                            char h = source_buffer[i];
                            uint32_t digit;
                            if (h >= '0' && h <= '9') digit = uint32_t(h - '0');
                            else if (h >= 'a' && h <= 'f') digit = uint32_t(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') digit = uint32_t(h - 'A' + 10);
                            else break;
                            hex = hex * 16 + digit;
                            ++i; ++count;
                        }
                        if (!count) return false;
                        x = char(hex);
                    }
                    else if (escaped >= '0' && escaped <= '7') {
                        uint32_t oct = uint32_t(escaped - '0');
                        for (uint32_t count = 1; count < 3 && source_buffer[i] >= '0' && source_buffer[i] <= '7'; ++count)
                            oct = oct * 8 + uint32_t(source_buffer[i++] - '0');
                        x = char(oct);
                    }
                    else x = escaped;
                }

                if (character_count < 8)
                    value |= uint64_t(uint8_t(x)) <<
                             (character_count * 8);

                ++character_count;
            }

            if (source_buffer[i] != quote)
                return false;

            ++i;

            t.length = i - t.position;
            t.value = value;
            continue;
        }

        t.kind = TOK_OPERATOR;

        static const char* operators[] = {
            "<<=", ">>=",
            "==", "!=", "<=", ">=",
            "&&", "||", "<<", ">>",
            "++", "--",
            "+=", "-=", "*=", "/=", "%=",
            "&=", "|=", "^=",
            "->", "::"
        };

        bool matched = false;

        for (const char* op : operators) {
            uint32_t n = 0;

            while (op[n] &&
                   source_buffer[i + n] == op[n])
                ++n;

            if (op[n] == 0) {
                t.length = n;
                i += n;
                matched = true;
                break;
            }
        }

        if (!matched) {
            t.length = 1;
            ++i;
        }
    }

    tokens[token_count++] = {
        TOK_END, i, 0, 0
    };

    return true;
}

static uint32_t token_index;

static bool token_is(const Token& t, const char* text) {
    uint32_t n = 0;
    while (text[n]) ++n;

    if (t.length != n)
        return false;

    for (uint32_t i = 0; i < n; ++i) {
        if (source_buffer[t.position + i] != text[i])
            return false;
    }

    return true;
}

static bool is(const char* text) {
    return token_is(tokens[token_index], text);
}

static bool take(const char* text) {
    if (!is(text))
        return false;

    ++token_index;
    return true;
}

static bool require(const char* text) {
    return take(text);
}

static Token consume() {
    // Never step past the end-of-input token.
    if (tokens[token_index].kind == TOK_END)
        return tokens[token_index];

    return tokens[token_index++];
}

static bool is_identifier() {
    return tokens[token_index].kind == TOK_IDENTIFIER;
}

static void token_name(char* destination, const Token& t) {
    uint32_t n = t.length;

    if (n > 63)
        n = 63;

    for (uint32_t i = 0; i < n; ++i)
        destination[i] = source_buffer[t.position + i];

    destination[n] = 0;
}

struct Emitter {
    uint8_t* data;
    uint32_t size;
    uint32_t capacity;
    bool failed;

    void byte(uint8_t value) {
        if (size >= capacity) {
            failed = true;
            return;
        }

        data[size++] = value;
    }

    void dword(uint32_t value) {
        for (uint32_t i = 0; i < 4; ++i)
            byte(uint8_t(value >> (i * 8)));
    }

    void qword(uint64_t value) {
        for (uint32_t i = 0; i < 8; ++i)
            byte(uint8_t(value >> (i * 8)));
    }

    uint32_t jump(uint8_t opcode) {
        byte(opcode);
        uint32_t position = size;
        dword(0);
        return position;
    }

    uint32_t conditional_jump(uint8_t condition) {
        byte(0x0F);
        byte(condition);

        uint32_t position = size;
        dword(0);

        return position;
    }

    void patch(uint32_t position, uint32_t target) {
        if (position + 4 > size) {
            failed = true;
            return;
        }

        int64_t relative =
            int64_t(target) - int64_t(position + 4);

        if (relative < INT32_MIN || relative > INT32_MAX) {
            failed = true;
            return;
        }

        put32(data + position, uint32_t(int32_t(relative)));
    }
};

enum ValueType : uint8_t {
    TYPE_INVALID = 255,
    TYPE_VOID = 0,
    TYPE_INTEGER = 1,
    TYPE_CHARACTER = 2,
    TYPE_BOOLEAN = 3,
    TYPE_POINTER = 4,
    TYPE_LONG = 5,
    TYPE_SHORT = 6,
    TYPE_ARRAY = 7,
    TYPE_STRUCT = 8
};

static constexpr uint8_t NO_STRUCT = 255;
static constexpr uint32_t MAX_STRUCTS = 32;
static constexpr uint32_t MAX_FIELDS = 32;

struct Field {
    char name[64];
    uint32_t offset;
    uint32_t count;
    uint8_t type;        // TYPE_ARRAY for array fields
    uint8_t element;     // item type for arrays, pointee type for pointers
    uint8_t struct_id;   // struct of the pointee or item, when it is a struct
};

struct StructInfo {
    char name[64];
    uint32_t size;
    uint32_t field_count;
    Field fields[MAX_FIELDS];
};

static StructInfo structs[MAX_STRUCTS];
static uint32_t struct_count;

static constexpr uint32_t MAX_ENUM_VALUES = 256;
struct EnumValue { char name[64]; int64_t value; };
static EnumValue enum_values[MAX_ENUM_VALUES];
static uint32_t enum_value_count;

static int find_enum_value(const char* name) {
    for (uint32_t i = 0; i < enum_value_count; ++i)
        if (equal(enum_values[i].name, name))
            return int(i);
    return -1;
}

static int find_struct(const char* name) {
    for (uint32_t i = 0; i < struct_count; ++i)
        if (equal(structs[i].name, name))
            return int(i);

    return -1;
}

// "Struct.method": the name a member function is registered under.
static void make_method_name(char* out, uint8_t struct_id, const char* method) {
    uint32_t n = 0;
    const char* s = structs[struct_id].name;

    for (uint32_t i = 0; s[i] && n < 62; ++i)
        out[n++] = s[i];

    if (n < 62)
        out[n++] = '.';

    for (uint32_t i = 0; method[i] && n < 62; ++i)
        out[n++] = method[i];

    out[n] = 0;
}

static uint32_t element_size(uint8_t type) {
    switch (type) {
    case TYPE_CHARACTER:
    case TYPE_BOOLEAN:
    case TYPE_VOID:
        return 1;
    case TYPE_SHORT:
        return 2;
    case TYPE_INTEGER:
        return 4;
    default:
        return 8;
    }
}

// Size of one item of the given element type (struct-aware).
static uint32_t pointee_size(uint8_t element, uint8_t struct_id) {
    return element == TYPE_STRUCT ? structs[struct_id].size : element_size(element);
}

static bool parse_type(uint8_t& type, uint8_t& element, uint8_t& struct_id) {
    element = TYPE_VOID;
    struct_id = NO_STRUCT;

    while (take("const") ||
           take("static") ||
           take("unsigned") ||
           take("signed")) {
    }

    if (!take("struct"))
        take("class");

    if (take("enum")) {
        if (is_identifier()) consume(); // optional enum tag
        type = TYPE_INTEGER;
        return true;
    }

    if (take("void")) type = TYPE_VOID;
    else if (take("char")) type = TYPE_CHARACTER;
    else if (take("bool")) type = TYPE_BOOLEAN;
    else if (take("int")) type = TYPE_INTEGER;
    else if (take("long")) {
        take("int");
        type = TYPE_LONG;
    }
    else if (take("short")) {
        take("int");
        type = TYPE_SHORT;
    }
    else if (is_identifier()) {
        char name[64];
        token_name(name, tokens[token_index]);

        int found = find_struct(name);

        if (found < 0)
            return false;

        consume();
        type = TYPE_STRUCT;
        struct_id = uint8_t(found);
    }
    else {
        return false;
    }

    if (take("*")) {
        if (type == TYPE_STRUCT) {
            element = TYPE_STRUCT;     // pointer to struct keeps struct_id
        }
        else {
            element = type;
            struct_id = NO_STRUCT;
        }
        type = TYPE_POINTER;
    }

    return true;
}

struct Function {
    char name[64];

    uint32_t body_start;
    uint32_t body_end;
    uint32_t entry;

    uint8_t argument_count;
    uint8_t return_type;
    uint8_t return_element;
    uint8_t return_struct;
    uint8_t struct_id;

    char arguments[6][64];
    uint8_t argument_types[6];
    uint8_t argument_elements[6];
    uint8_t argument_structs[6];
};

static Function functions[MAX_FUNCTIONS];
static uint32_t function_count;

static int find_function(const char* name) {
    for (uint32_t i = 0; i < function_count; ++i) {
        if (equal(functions[i].name, name))
            return int(i);
    }

    return -1;
}

// Parses "(params)" for a function. The "(" is already consumed.
static bool parse_parameters(Function& fn) {
    if (take(")"))
        return true;

    if (take("void") && take(")"))
        return true;

    for (;;) {
        uint8_t type;
        uint8_t element;
        uint8_t struct_id;

        if (!parse_type(type, element, struct_id) ||
            type == TYPE_VOID ||
            type == TYPE_STRUCT ||
            !is_identifier() ||
            fn.argument_count >= 6)
            return false;

        Token argument = consume();

        uint32_t index = fn.argument_count++;

        token_name(fn.arguments[index], argument);
        fn.argument_types[index] = type;
        fn.argument_elements[index] = element;
        fn.argument_structs[index] = struct_id;

        if (take(")"))
            return true;

        if (!require(","))
            return false;
    }
}

// Records the token range of a function body. The "{" is required.
static bool skip_body(Function& fn) {
    if (!require("{"))
        return false;

    fn.body_start = token_index;

    uint32_t depth = 1;

    while (tokens[token_index].kind != TOK_END && depth) {
        if (is("{")) ++depth;
        else if (is("}")) --depth;

        ++token_index;
    }

    if (depth)
        return false;

    fn.body_end = token_index - 1;
    return true;
}

// A member function: "Struct.method", with this as its first argument.
static bool parse_method(uint32_t struct_id, uint8_t return_type, uint8_t return_element, uint8_t return_struct, const Token& member) {
    if (function_count >= MAX_FUNCTIONS || return_type == TYPE_STRUCT)
        return false;

    Function& fn = functions[function_count];

    char method[64];
    token_name(method, member);
    make_method_name(fn.name, uint8_t(struct_id), method);

    fn.return_type = return_type;
    fn.return_element = return_element;
    fn.return_struct = return_struct;
    fn.struct_id = uint8_t(struct_id);
    fn.entry = UINT32_MAX;

    const char* this_name = "this";
    for (uint32_t i = 0; this_name[i]; ++i)
        fn.arguments[0][i] = this_name[i];
    fn.arguments[0][4] = 0;
    fn.argument_types[0] = TYPE_POINTER;
    fn.argument_elements[0] = TYPE_STRUCT;
    fn.argument_structs[0] = uint8_t(struct_id);
    fn.argument_count = 1;

    if (!require("(") || !parse_parameters(fn) || !skip_body(fn))
        return false;

    ++function_count;
    return true;
}

// "struct Name { members; methods(); };" (class uses the same form).
static bool parse_struct_definition() {
    if (!is_identifier() || struct_count >= MAX_STRUCTS)
        return false;

    Token name = consume();

    char struct_name[64];
    token_name(struct_name, name);

    if (find_struct(struct_name) >= 0)
        return false;

    uint32_t id = struct_count++;
    StructInfo& s = structs[id];

    uint32_t i = 0;

    while (struct_name[i] && i < 63) {
        s.name[i] = struct_name[i];
        ++i;
    }

    s.name[i] = 0;
    s.size = 0;
    s.field_count = 0;

    if (!require("{"))
        return false;

    uint32_t offset = 0;

    while (!take("}")) {
        if (take("public") || take("private") || take("protected")) {
            if (!require(":"))
                return false;

            continue;
        }

        uint8_t type;
        uint8_t element;
        uint8_t struct_id;

        if (!parse_type(type, element, struct_id))
            return false;

        if (!is_identifier())
            return false;

        Token member = consume();

        if (is("(")) {
            if (!parse_method(id, type, element, struct_id, member))
                return false;

            continue;
        }

        // Only methods may be void; fields need a real type.
        if (type == TYPE_VOID || type == TYPE_STRUCT || s.field_count >= MAX_FIELDS)
            return false;

        Field& f = s.fields[s.field_count];
        token_name(f.name, member);

        uint32_t unit = element_size(type);
        uint32_t count = 1;

        if (take("[")) {
            if (type == TYPE_POINTER ||
                tokens[token_index].kind != TOK_NUMBER)
                return false;

            uint64_t n = consume().value;

            if (!require("]") || n == 0 || n > 65536)
                return false;

            f.type = TYPE_ARRAY;
            f.element = type;
            f.struct_id = NO_STRUCT;
            count = uint32_t(n);
        }
        else {
            f.type = type;
            f.element = element;
            f.struct_id = struct_id;
        }

        if (!require(";"))
            return false;

        offset = (offset + unit - 1) / unit * unit;
        f.offset = offset;
        f.count = count;
        offset += unit * count;
        ++s.field_count;
    }

    s.size = (offset + 7) / 8 * 8;
    return require(";");
}

static bool parse_enum_definition() {
    if (is_identifier())
        consume(); // optional tag
    if (!require("{"))
        return false;

    int64_t next_value = 0;
    while (!take("}")) {
        if (!is_identifier() || enum_value_count >= MAX_ENUM_VALUES)
            return false;
        Token name = consume();
        EnumValue& value = enum_values[enum_value_count++];
        token_name(value.name, name);
        if (take("=")) {
            bool negative = take("-");
            if (tokens[token_index].kind != TOK_NUMBER)
                return false;
            uint64_t raw = consume().value;
            value.value = negative ? -int64_t(raw) : int64_t(raw);
            next_value = value.value + 1;
        }
        else {
            value.value = next_value++;
        }
        if (take("}"))
            break;
        if (!require(","))
            return false;
        if (take("}"))
            break;
    }
    return require(";");
}

static bool discover_functions() {
    function_count = 0;
    struct_count = 0;
    enum_value_count = 0;
    token_index = 0;

    while (tokens[token_index].kind != TOK_END) {
        if (take("enum")) {
            if (!parse_enum_definition())
                return false;
            continue;
        }

        if (take("struct") || take("class")) {
            if (!parse_struct_definition())
                return false;

            continue;
        }

        uint8_t return_type;
        uint8_t return_element;
        uint8_t return_struct;

        if (!parse_type(return_type, return_element, return_struct) ||
            return_type == TYPE_STRUCT)
            return false;

        if (!is_identifier() || function_count >= MAX_FUNCTIONS)
            return false;

        Token name = consume();

        Function& function = functions[function_count];

        token_name(function.name, name);
        function.return_type = return_type;
        function.return_element = return_element;
        function.return_struct = return_struct;
        function.struct_id = NO_STRUCT;
        function.argument_count = 0;
        function.entry = UINT32_MAX;

        if (!require("(") ||
            !parse_parameters(function) ||
            !skip_body(function))
            return false;

        ++function_count;
    }

    return function_count > 0 && find_function("main") >= 0;
}

struct Variable {
    char name[64];
    int32_t displacement;
    uint8_t type;
    uint8_t element;
    uint8_t struct_id;
    uint32_t count;
    bool active;
};

static Variable variables[MAX_VARIABLES];
static uint32_t variable_count;
static uint32_t stack_slots;

static int find_variable(const char* name) {
    for (int i = int(variable_count) - 1; i >= 0; --i) {
        if (variables[i].active &&
            equal(variables[i].name, name))
            return i;
    }

    return -1;
}

static int add_variable(const char* name, uint8_t type, uint8_t element = TYPE_VOID, uint8_t struct_id = NO_STRUCT) {
    if (variable_count >= MAX_VARIABLES)
        return -1;

    if (stack_slots >= FRAME_SIZE / 8)
        return -1;

    uint32_t index = variable_count++;

    Variable& v = variables[index];

    uint32_t i = 0;

    while (name[i] && i < 63) {
        v.name[i] = name[i];
        ++i;
    }

    v.name[i] = 0;

    v.type = type;
    v.element = element;
    v.struct_id = struct_id;
    v.count = 1;
    v.active = true;

    ++stack_slots;
    v.displacement = -int32_t(stack_slots * 8);

    return int(index);
}

static Emitter* emitter;

static void emit_mov_rax(uint64_t value) {
    emitter->byte(0x48);
    emitter->byte(0xB8);
    emitter->qword(value);
}

static void emit_load(int32_t displacement) {
    emitter->byte(0x48);
    emitter->byte(0x8B);
    emitter->byte(0x85);
    emitter->dword(uint32_t(displacement));
}

static void emit_store(int32_t displacement) {
    emitter->byte(0x48);
    emitter->byte(0x89);
    emitter->byte(0x85);
    emitter->dword(uint32_t(displacement));
}

static void emit_test_rax() {
    emitter->byte(0x48);
    emitter->byte(0x85);
    emitter->byte(0xC0);
}

static void emit_binary(const char* op) {
    if (equal(op, "+")) {
        emitter->byte(0x48);
        emitter->byte(0x01);
        emitter->byte(0xC8);
    }
    else if (equal(op, "-")) {
        emitter->byte(0x48);
        emitter->byte(0x29);
        emitter->byte(0xC8);
    }
    else if (equal(op, "*")) {
        emitter->byte(0x48);
        emitter->byte(0x0F);
        emitter->byte(0xAF);
        emitter->byte(0xC1);
    }
    else if (equal(op, "/") || equal(op, "%")) {
        emitter->byte(0x48);
        emitter->byte(0x99);
        emitter->byte(0x48);
        emitter->byte(0xF7);
        emitter->byte(0xF9);

        if (equal(op, "%")) {
            emitter->byte(0x48);
            emitter->byte(0x89);
            emitter->byte(0xD0);
        }
    }
    else if (equal(op, "&") ||
             equal(op, "|") ||
             equal(op, "^")) {
        emitter->byte(0x48);

        if (equal(op, "&")) emitter->byte(0x21);
        else if (equal(op, "|")) emitter->byte(0x09);
        else emitter->byte(0x31);

        emitter->byte(0xC8);
    }
    else if (equal(op, "<<") || equal(op, ">>")) {
        emitter->byte(0x48);
        emitter->byte(0xD3);
        emitter->byte(equal(op, "<<") ? 0xE0 : 0xE8);
    }
    else {
        emitter->byte(0x48);
        emitter->byte(0x39);
        emitter->byte(0xC8);

        uint8_t condition =
            equal(op, "==") ? 0x94 :
            equal(op, "!=") ? 0x95 :
            equal(op, "<")  ? 0x9C :
            equal(op, ">")  ? 0x9F :
            equal(op, "<=") ? 0x9E :
                              0x9D;

        emitter->byte(0x0F);
        emitter->byte(condition);
        emitter->byte(0xC0);

        emitter->byte(0x48);
        emitter->byte(0x0F);
        emitter->byte(0xB6);
        emitter->byte(0xC0);
    }
}

// ---- Typed values: element sizes, typed loads and stores, pointer helpers ----

static uint8_t expr_type = TYPE_VOID;
static uint8_t expr_element = TYPE_VOID;
static uint8_t expr_struct = NO_STRUCT;
static uint8_t current_struct = NO_STRUCT;

static uint32_t step_size(uint8_t type, uint8_t element, uint8_t struct_id) {
    return type == TYPE_POINTER ? pointee_size(element, struct_id) : 1;
}

// rax = variable at index, read with the width of its declared type.
static void emit_load_variable(uint32_t index) {
    const Variable& v = variables[index];
    uint32_t d = uint32_t(v.displacement);

    switch (v.type) {
    case TYPE_CHARACTER:    // movsx rax, byte [rbp+d]
        emitter->byte(0x48);
        emitter->byte(0x0F);
        emitter->byte(0xBE);
        emitter->byte(0x85);
        emitter->dword(d);
        break;
    case TYPE_BOOLEAN:      // movzx rax, byte [rbp+d]
        emitter->byte(0x48);
        emitter->byte(0x0F);
        emitter->byte(0xB6);
        emitter->byte(0x85);
        emitter->dword(d);
        break;
    case TYPE_SHORT:        // movsx rax, word [rbp+d]
        emitter->byte(0x48);
        emitter->byte(0x0F);
        emitter->byte(0xBF);
        emitter->byte(0x85);
        emitter->dword(d);
        break;
    case TYPE_INTEGER:      // movsxd rax, dword [rbp+d]
        emitter->byte(0x48);
        emitter->byte(0x63);
        emitter->byte(0x85);
        emitter->dword(d);
        break;
    default:
        emit_load(v.displacement);
        break;
    }
}

// rax = *rax, read with the width of type.
static void load_through_rax(uint8_t type) {
    switch (type) {
    case TYPE_CHARACTER:    // movsx rax, byte [rax]
        emitter->byte(0x48); emitter->byte(0x0F); emitter->byte(0xBE); emitter->byte(0x00);
        break;
    case TYPE_BOOLEAN:      // movzx rax, byte [rax]
        emitter->byte(0x48); emitter->byte(0x0F); emitter->byte(0xB6); emitter->byte(0x00);
        break;
    case TYPE_SHORT:        // movsx rax, word [rax]
        emitter->byte(0x48); emitter->byte(0x0F); emitter->byte(0xBF); emitter->byte(0x00);
        break;
    case TYPE_INTEGER:      // movsxd rax, dword [rax]
        emitter->byte(0x48); emitter->byte(0x63); emitter->byte(0x00);
        break;
    default:                // mov rax, [rax]
        emitter->byte(0x48); emitter->byte(0x8B); emitter->byte(0x00);
        break;
    }
}

// [rdx] = the low bits of rax, written with the width of type.
static void store_through_rdx(uint8_t type) {
    switch (type) {
    case TYPE_CHARACTER:
    case TYPE_BOOLEAN:
    case TYPE_VOID:         // mov [rdx], al
        emitter->byte(0x88); emitter->byte(0x02);
        break;
    case TYPE_SHORT:        // mov [rdx], ax
        emitter->byte(0x66); emitter->byte(0x89); emitter->byte(0x02);
        break;
    case TYPE_INTEGER:      // mov [rdx], eax
        emitter->byte(0x89); emitter->byte(0x02);
        break;
    default:                // mov [rdx], rax
        emitter->byte(0x48); emitter->byte(0x89); emitter->byte(0x02);
        break;
    }
}

// rax = rbp + displacement (address of a local).
static void emit_lea_rax(int32_t displacement) {
    emitter->byte(0x48);
    emitter->byte(0x8D);
    emitter->byte(0x85);
    emitter->dword(uint32_t(displacement));
}

// rax += value (uses the short form when it fits).
static void emit_add_rax_step(int32_t value) {
    if (value >= -128 && value <= 127) {
        emitter->byte(0x48);
        emitter->byte(0x83);
        emitter->byte(0xC0);
        emitter->byte(uint8_t(int8_t(value)));
    }
    else {
        emitter->byte(0x48);
        emitter->byte(0x05);
        emitter->dword(uint32_t(value));
    }
}

// rax *= size
static void emit_scale_rax(uint32_t size) {
    if (size == 1) return;
    emitter->byte(0x48);
    emitter->byte(0x69);
    emitter->byte(0xC0);
    emitter->dword(size);
}

// rcx *= size
static void emit_scale_rcx(uint32_t size) {
    if (size == 1) return;
    emitter->byte(0x48);
    emitter->byte(0x69);
    emitter->byte(0xC9);
    emitter->dword(size);
}

// rax /= size (signed), used for pointer differences.
static void emit_divide_rax_by(uint32_t size) {
    if (size == 1) return;
    emitter->byte(0x48);    // mov rcx, size
    emitter->byte(0xC7);
    emitter->byte(0xC1);
    emitter->dword(size);
    emitter->byte(0x48);    // cqo
    emitter->byte(0x99);
    emitter->byte(0x48);    // idiv rcx
    emitter->byte(0xF7);
    emitter->byte(0xF9);
}

// ---- Stack depth and call-frame helpers ----

// Qwords pushed by the expression code that is currently being emitted.
// Frames are 16-byte aligned, so this decides the padding at each call.
static int32_t stack_depth = 0;

static void emit_push_rax() {
    emitter->byte(0x50);
    ++stack_depth;
}

static void emit_pop_rax() {
    emitter->byte(0x58);
    --stack_depth;
}

static void emit_pop_rdx() {
    emitter->byte(0x5A);
    --stack_depth;
}

// rsp -= bytes
static void emit_sub_rsp(uint32_t bytes) {
    emitter->byte(0x48);
    emitter->byte(0x81);
    emitter->byte(0xEC);
    emitter->dword(bytes);
}

// rsp += bytes
static void emit_add_rsp(uint32_t bytes) {
    emitter->byte(0x48);
    emitter->byte(0x81);
    emitter->byte(0xC4);
    emitter->dword(bytes);
}

// reg = [rsp + offset] for the four register arguments (rdi, rsi, rdx, rcx).
static void emit_load_argument_register(uint32_t index, uint32_t offset) {
    static const uint8_t modrm[4] = {0xBC, 0xB4, 0x94, 0x8C};  // rdi, rsi, rdx, rcx
    emitter->byte(0x48);
    emitter->byte(0x8B);
    emitter->byte(modrm[index]);
    emitter->byte(0x24);
    emitter->dword(offset);
}

// [rsp + offset] = rax
static void emit_store_rsp_slot(uint32_t offset) {
    emitter->byte(0x48);
    emitter->byte(0x89);
    emitter->byte(0x84);
    emitter->byte(0x24);
    emitter->dword(offset);
}

// rax = [rsp + offset]
static void emit_load_rsp_slot(uint32_t offset) {
    emitter->byte(0x48);
    emitter->byte(0x8B);
    emitter->byte(0x84);
    emitter->byte(0x24);
    emitter->dword(offset);
}

// ---- Arrays, lvalues, and indexing ----

static bool expression(uint32_t minimum);

static bool lvalue_valid = false;
static uint32_t lvalue_start = 0;
static uint32_t lvalue_end = 0;
static uint8_t lvalue_type = TYPE_VOID;

static void emit_pop_rcx() {
    emitter->byte(0x59);
    --stack_depth;
}

// Remember the load just emitted at [start, size) as an assignable location.
static void set_lvalue(uint32_t start, uint8_t type) {
    lvalue_valid = true;
    lvalue_start = start;
    lvalue_end = emitter->size;
    lvalue_type = type;
}

static bool at_assignment_operator() {
    return token_is(tokens[token_index], "=") ||
           token_is(tokens[token_index], "+=") ||
           token_is(tokens[token_index], "-=") ||
           token_is(tokens[token_index], "*=") ||
           token_is(tokens[token_index], "/=") ||
           token_is(tokens[token_index], "%=") ||
           token_is(tokens[token_index], "&=") ||
           token_is(tokens[token_index], "|=") ||
           token_is(tokens[token_index], "^=");
}

static bool at_postfix_operator() {
    return token_is(tokens[token_index], "++") ||
           token_is(tokens[token_index], "--");
}

// Reserves an array in the frame. Its first byte is at displacement.
// Reserves frame space for a scalar, an array, or a struct object.
static int reserve_storage(const char* name, uint8_t type, uint8_t element, uint8_t struct_id, uint32_t count) {
    if (variable_count >= MAX_VARIABLES)
        return -1;

    uint32_t unit = type == TYPE_STRUCT
        ? structs[struct_id].size
        : pointee_size(element, struct_id);
    uint32_t slots = (unit * count + 7) / 8;

    if (stack_slots + slots > FRAME_SIZE / 8)
        return -1;

    uint32_t index = variable_count++;
    Variable& v = variables[index];

    uint32_t i = 0;

    while (name[i] && i < 63) {
        v.name[i] = name[i];
        ++i;
    }

    v.name[i] = 0;

    v.type = type;
    v.element = element;
    v.struct_id = struct_id;
    v.count = count;
    v.active = true;

    stack_slots += slots;
    v.displacement = -int32_t(stack_slots * 8);

    return int(index);
}

// Arrays start zeroed, so reads before writes are deterministic.
// Storage starts zeroed, so reads before writes are deterministic.
static void zero_storage(uint32_t index) {
    const Variable& v = variables[index];
    uint32_t unit = v.type == TYPE_STRUCT
        ? structs[v.struct_id].size
        : pointee_size(v.element, v.struct_id);
    uint32_t slots = (unit * v.count + 7) / 8;

    for (uint32_t j = 0; j < slots; ++j) {
        uint32_t d = uint32_t(v.displacement) + 8 * j;
        emitter->byte(0x48);    // mov qword [rbp+d], 0
        emitter->byte(0xC7);
        emitter->byte(0x85);
        emitter->dword(d);
        emitter->dword(0);
    }
}

// Handles name[index] for arrays and pointers. token_index is at "[".

// Stores to the lvalue whose address is in rax. The load that produced it is
// removed first, so the store path takes over from the address.
static bool store_to_lvalue() {
    uint8_t element = lvalue_type;

    emitter->size = lvalue_start;
    lvalue_valid = false;

    emit_push_rax();   // address stays on the stack until the store

    Token operation = consume();

    if (token_is(operation, "++") || token_is(operation, "--")) {
        // Postfix: store the new value, return the old one.
        // ++ and -- move an integer element by 1. Pointer elements would need
        // the pointee size, which lvalues do not track yet.
        int32_t step = 1;
        if (token_is(operation, "--"))
            step = -step;

        emitter->byte(0x48);    // mov rdx, [rsp]
        emitter->byte(0x8B);
        emitter->byte(0x14);
        emitter->byte(0x24);
        emitter->byte(0x48);    // mov rax, rdx
        emitter->byte(0x89);
        emitter->byte(0xD0);
        load_through_rax(element);

        emitter->byte(0x48);    // mov rcx, rax (old value)
        emitter->byte(0x89);
        emitter->byte(0xC1);
        emitter->byte(0x48);    // add rcx, step
        emitter->byte(0x81);
        emitter->byte(0xC1);
        emitter->dword(uint32_t(step));

        emitter->byte(0x48);    // mov rdx, [rsp]
        emitter->byte(0x8B);
        emitter->byte(0x14);
        emitter->byte(0x24);
        emitter->byte(0x48);    // mov rax, rcx (new value)
        emitter->byte(0x89);
        emitter->byte(0xC8);
        store_through_rdx(element);

        emit_add_rax_step(-step);   // rax = new - step = old value

        emit_pop_rdx();
        expr_type = element;
        expr_element = TYPE_VOID;
        return !emitter->failed;
    }

    if (!expression(1))
        return false;

    if (token_is(operation, "=")) {
        emit_pop_rdx();                // rdx = address
        store_through_rdx(element);
    }
    else {
        // rcx = rhs; rdx = address; rax = current value
        emitter->byte(0x48);
        emitter->byte(0x89);
        emitter->byte(0xC1);           // mov rcx, rax
        emitter->byte(0x48);
        emitter->byte(0x8B);
        emitter->byte(0x14);
        emitter->byte(0x24);           // mov rdx, [rsp]
        emitter->byte(0x48);
        emitter->byte(0x89);
        emitter->byte(0xD0);           // mov rax, rdx
        load_through_rax(element);

        char op[2] = {source_buffer[operation.position], 0};
        emit_binary(op);

        emit_pop_rdx();                // rdx = address
        store_through_rdx(element);
    }

    expr_type = element;
    expr_element = TYPE_VOID;
    return !emitter->failed;
}

static uint32_t call_positions[MAX_CALLS];
static uint32_t call_targets[MAX_CALLS];
static uint32_t call_count;

static uint32_t string_positions[MAX_STRINGS];
static uint32_t string_offsets[MAX_STRINGS];
static uint32_t string_lengths[MAX_STRINGS];
static uint32_t string_count;
static bool output_expression_mode;

static uint32_t precedence() {
    if (output_expression_mode && is("<<")) return 0;
    if (is("||")) return 2;
    if (is("&&")) return 3;
    if (is("|")) return 4;
    if (is("^")) return 5;
    if (is("&")) return 6;
    if (is("==") || is("!=")) return 7;
    if (is("<") || is(">") || is("<=") || is(">=")) return 8;
    if (is("<<") || is(">>")) return 9;
    if (is("+") || is("-")) return 10;
    if (is("*") || is("/") || is("%")) return 11;

    return 0;
}

static bool expression(uint32_t minimum = 1);
static bool unary_expression();
static bool statement();


// Pushes the argument list (after "(") and emits the call. `leading` values
// (the object for methods) are already on the stack.
static bool finish_call(uint32_t function_index, uint32_t leading) {
    uint32_t args = 0;

    if (!take(")")) {
        for (;;) {
            if (args + leading >= 6 ||
                !expression(1))
                return false;

            emit_push_rax();
            ++args;

            if (take(")"))
                break;

            if (!require(","))
                return false;
        }
    }

    uint32_t n = args + leading;

    if (n != functions[function_index].argument_count)
        return false;

    // SysV layout: the first four arguments go in rdi, rsi, rdx, rcx; the
    // fifth and sixth sit on the stack at [rsp] and above at the call.
    uint32_t k = n > 4 ? n - 4 : 0;

    // Frames are 16-byte aligned, so the pushed qwords plus the stack
    // arguments must be even at the call instruction.
    uint32_t pad = (uint32_t(stack_depth) + k) & 1u;

    if (pad)
        emit_sub_rsp(8);

    if (k)
        emit_sub_rsp(8 * k);

    // Argument i is pushed in order, so it now sits at this offset from rsp.
    uint32_t shift = 8 * (pad + k);

    for (uint32_t j = 0; j < k; ++j) {
        uint32_t i = 4 + j;
        emit_load_rsp_slot(shift + 8 * (n - 1 - i));
        emit_store_rsp_slot(8 * j);
    }

    for (uint32_t i = 0; i < n && i < 4; ++i)
        emit_load_argument_register(i, shift + 8 * (n - 1 - i));

    uint32_t position = emitter->size;

    emitter->byte(0xE8);
    emitter->dword(0);

    if (call_count >= MAX_CALLS)
        return false;

    call_positions[call_count] = position + 1;
    call_targets[call_count] = function_index;
    ++call_count;

    // Drop the stack arguments, padding, and the argument pushes.
    emit_add_rsp(8 * (pad + k + n));
    stack_depth -= int32_t(n);

    expr_type = functions[function_index].return_type;
    expr_element = functions[function_index].return_element;
    expr_struct = functions[function_index].return_struct;

    return true;
}

static bool call_expression(const Token& name) {
    char function_name[64];
    token_name(function_name, name);

    int function_index = find_function(function_name);

    if (function_index >= 0)
        return require("(") && finish_call(uint32_t(function_index), 0);

    // A bare call inside a member function calls a method on this.
    if (current_struct == NO_STRUCT)
        return false;

    char method[128];
    make_method_name(method, current_struct, function_name);
    function_index = find_function(method);

    int this_index = find_variable("this");

    if (function_index < 0 || this_index < 0 || !require("("))
        return false;

    emit_load_variable(uint32_t(this_index));
    emit_push_rax();
    return finish_call(uint32_t(function_index), 1);
}

static int find_field(uint8_t struct_id, const char* name) {
    const StructInfo& s = structs[struct_id];

    for (uint32_t i = 0; i < s.field_count; ++i)
        if (equal(s.fields[i].name, name))
            return int(i);

    return -1;
}

// rax = object address. Calls the method and leaves the result in rax.
static bool method_call(uint8_t struct_id, const char* method) {
    char full[128];
    make_method_name(full, struct_id, method);

    int function_index = find_function(full);

    if (function_index < 0)
        return false;

    emit_push_rax();    // this

    if (!require("("))
        return false;

    return finish_call(uint32_t(function_index), 1);
}

// rax = base address of an array or pointer, token at "[".
static bool index_on_rax(uint8_t element, uint8_t struct_id) {
    emit_push_rax();

    if (!require("[") || !expression(1) || !require("]"))
        return false;

    emit_scale_rax(pointee_size(element, struct_id));
    emit_pop_rcx();

    emitter->byte(0x48);    // add rax, rcx
    emitter->byte(0x01);
    emitter->byte(0xC8);

    if (element == TYPE_STRUCT) {
        expr_type = TYPE_STRUCT;
        expr_element = TYPE_VOID;
        expr_struct = struct_id;
        return true;
    }

    uint32_t start = emitter->size;
    load_through_rax(element);
    set_lvalue(start, element);

    expr_type = element;
    expr_element = TYPE_VOID;
    expr_struct = NO_STRUCT;
    return true;
}

// rax = object address. Applies a field name to it.
static bool member_access(uint8_t struct_id, const char* name) {
    int field_index = find_field(struct_id, name);

    if (field_index < 0)
        return false;

    const Field& f = structs[struct_id].fields[field_index];

    if (f.offset)
        emit_add_rax_step(int32_t(f.offset));

    if (f.type == TYPE_ARRAY) {
        expr_type = TYPE_POINTER;
        expr_element = f.element;
        expr_struct = f.struct_id;
        return true;
    }

    if (f.type == TYPE_STRUCT)
        return false;   // nested struct members are not supported

    uint32_t start = emitter->size;
    load_through_rax(f.type);
    set_lvalue(start, f.type);

    expr_type = f.type;
    expr_element = f.element;
    expr_struct = f.struct_id;
    return true;
}

// Indexing, "." and "->" after a primary. rax holds the value so far.
static bool postfix_loop() {
    for (;;) {
        if (is("[")) {
            if (expr_type != TYPE_POINTER)
                return false;

            uint8_t element = expr_element;
            uint8_t struct_id = expr_struct;

            if (!index_on_rax(element, struct_id))
                return false;

            continue;
        }

        if (is(".") || is("->")) {
            bool arrow = is("->");
            uint8_t struct_id = expr_struct;

            if (arrow) {
                if (expr_type != TYPE_POINTER ||
                    expr_element != TYPE_STRUCT)
                    return false;
            }
            else if (expr_type != TYPE_STRUCT) {
                return false;
            }

            consume();

            if (!is_identifier())
                return false;

            Token member = consume();
            char member_name[64];
            token_name(member_name, member);

            if (is("("))
                return method_call(struct_id, member_name);

            return member_access(struct_id, member_name);
        }

        return true;
    }
}

// A bare name inside a member function that is a field of this.
static bool implicit_member(const char* name) {
    if (current_struct == NO_STRUCT)
        return false;

    int this_index = find_variable("this");

    if (this_index < 0 || find_field(current_struct, name) < 0)
        return false;

    emit_load_variable(uint32_t(this_index));
    expr_type = TYPE_POINTER;
    expr_element = TYPE_STRUCT;
    expr_struct = current_struct;

    return member_access(current_struct, name) && postfix_loop();
}

static bool emit_string_expression(const Token& token) {
    if (string_count >= MAX_STRINGS)
        return false;

    uint32_t begin = token.position + 1;
    uint32_t end = token.position + token.length - 1;
    uint32_t offset = string_used;

    for (uint32_t i = begin; i < end; ++i) {
        uint8_t c = uint8_t(source_buffer[i]);
        if (c == '\\' && i + 1 < end) {
            char escaped = source_buffer[++i];
            if (escaped == 'n') c = '\n';
            else if (escaped == 'r') c = '\r';
            else if (escaped == 't') c = '\t';
            else if (escaped == '0') c = 0;
            else if (escaped == 'v') c = '\v';
            else if (escaped == 'b') c = '\b';
            else if (escaped == 'f') c = '\f';
            else if (escaped == 'a') c = '\a';
            else c = uint8_t(escaped);
        }
        if (string_used + 1 >= sizeof(string_data))
            return false;
        string_data[string_used++] = c;
    }

    if (string_used >= sizeof(string_data))
        return false;
    string_data[string_used++] = 0;

    uint32_t index = string_count++;
    string_offsets[index] = offset;
    string_lengths[index] = string_used - offset;

    // lea rax, [rip + string]
    emitter->byte(0x48);
    emitter->byte(0x8D);
    emitter->byte(0x05);
    string_positions[index] = emitter->size;
    emitter->dword(0);

    expr_type = TYPE_POINTER;
    expr_element = TYPE_CHARACTER;
    expr_struct = NO_STRUCT;
    return !emitter->failed;
}

static bool primary_expression() {
    expr_type = TYPE_INTEGER;
    expr_element = TYPE_VOID;
    expr_struct = NO_STRUCT;

    if (take("(")) {
        if (!expression() || !require(")"))
            return false;

        return postfix_loop();
    }

    if (tokens[token_index].kind == TOK_NUMBER ||
        tokens[token_index].kind == TOK_CHARACTER) {
        emit_mov_rax(consume().value);
        return true;
    }

    if (tokens[token_index].kind == TOK_STRING) {
        Token string = consume();
        return emit_string_expression(string);
    }

    if (!is_identifier())
        return false;

    Token name = consume();

    if (token_is(name, "true")) {
        emit_mov_rax(1);
        return true;
    }

    if (token_is(name, "false")) {
        emit_mov_rax(0);
        return true;
    }

    char constant_name[64];
    token_name(constant_name, name);
    int enum_index = find_enum_value(constant_name);
    if (enum_index >= 0) {
        emit_mov_rax(uint64_t(enum_values[enum_index].value));
        expr_type = TYPE_INTEGER;
        return true;
    }

    if (is("("))
        return call_expression(name);

    char variable_name[64];
    token_name(variable_name, name);

    int index = find_variable(variable_name);

    if (index < 0)
        return implicit_member(variable_name);

    const Variable& v = variables[index];

    if (v.type == TYPE_ARRAY) {
        emit_lea_rax(v.displacement);
        expr_type = TYPE_POINTER;
        expr_element = v.element;
        expr_struct = v.struct_id;
        return postfix_loop();
    }

    if (v.type == TYPE_STRUCT) {
        emit_lea_rax(v.displacement);
        expr_type = TYPE_STRUCT;
        expr_element = TYPE_VOID;
        expr_struct = v.struct_id;
        return postfix_loop();
    }

    emit_load_variable(uint32_t(index));
    expr_type = v.type;
    expr_element = v.element;
    expr_struct = v.struct_id;

    if (take("++") || take("--")) {
        bool increment =
            source_buffer[tokens[token_index - 1].position] == '+';
        int32_t step = int32_t(
            step_size(v.type, v.element, v.struct_id)
        );

        emit_push_rax();
        emit_add_rax_step(increment ? step : -step);
        emit_store(v.displacement);
        emit_pop_rax();
        return true;
    }

    return postfix_loop();
}

static bool unary_expression() {
    if (take("sizeof")) {
        if (take("(")) {
            bool looks_like_type = is("const") || is("unsigned") || is("signed") ||
                is("char") || is("short") || is("int") || is("long") ||
                is("bool") || is("void") || is("struct") || is("class");
            if (!looks_like_type && is_identifier()) {
                char candidate[64];
                token_name(candidate, tokens[token_index]);
                looks_like_type = find_struct(candidate) >= 0;
            }

            uint32_t size = 0;
            if (looks_like_type) {
                uint8_t type, element, struct_id;
                if (!parse_type(type, element, struct_id))
                    return false;
                size = type == TYPE_POINTER ? 8 :
                    type == TYPE_STRUCT ? structs[struct_id].size : element_size(type);
            }
            else if (is_identifier()) {
                char name[64];
                token_name(name, tokens[token_index]);
                int index = find_variable(name);
                if (index < 0) return false;
                consume();
                const Variable& v = variables[index];
                size = v.type == TYPE_ARRAY
                    ? pointee_size(v.element, v.struct_id) * v.count
                    : v.type == TYPE_STRUCT ? structs[v.struct_id].size
                    : element_size(v.type);
            }
            else {
                return false;
            }
            if (!require(")")) return false;
            emit_mov_rax(size);
            expr_type = TYPE_LONG;
            expr_element = TYPE_VOID;
            expr_struct = NO_STRUCT;
            return true;
        }

        if (!is_identifier())
            return false;
        char name[64];
        token_name(name, tokens[token_index]);
        int index = find_variable(name);
        if (index < 0)
            return false;
        consume();
        const Variable& v = variables[index];
        uint32_t size = v.type == TYPE_ARRAY
            ? pointee_size(v.element, v.struct_id) * v.count
            : v.type == TYPE_STRUCT ? structs[v.struct_id].size
            : element_size(v.type);
        emit_mov_rax(size);
        expr_type = TYPE_LONG;
        expr_element = TYPE_VOID;
        expr_struct = NO_STRUCT;
        return true;
    }

    // Scalar C-style casts, e.g. (char)x and (int*)p.
    if (is("(") && token_index + 1 < token_count) {
        const Token& next = tokens[token_index + 1];
        bool type_start = token_is(next, "const") || token_is(next, "unsigned") ||
            token_is(next, "signed") || token_is(next, "char") ||
            token_is(next, "short") || token_is(next, "int") ||
            token_is(next, "long") || token_is(next, "bool") ||
            token_is(next, "void") || token_is(next, "struct") ||
            token_is(next, "class");
        if (!type_start && next.kind == TOK_IDENTIFIER) {
            char candidate[64];
            token_name(candidate, next);
            type_start = find_struct(candidate) >= 0;
        }
        if (type_start) {
            ++token_index;
            uint8_t cast_type, cast_element, cast_struct;
            if (!parse_type(cast_type, cast_element, cast_struct) ||
                !require(")") || !unary_expression())
                return false;
            if (cast_type == TYPE_CHARACTER) {
                emitter->byte(0x48); emitter->byte(0x0F); emitter->byte(0xBE); emitter->byte(0xC0);
            }
            else if (cast_type == TYPE_SHORT) {
                emitter->byte(0x48); emitter->byte(0x0F); emitter->byte(0xBF); emitter->byte(0xC0);
            }
            else if (cast_type == TYPE_INTEGER) {
                emitter->byte(0x48); emitter->byte(0x63); emitter->byte(0xC0);
            }
            else if (cast_type == TYPE_BOOLEAN) {
                emit_test_rax();
                emitter->byte(0x0F); emitter->byte(0x95); emitter->byte(0xC0);
                emitter->byte(0x48); emitter->byte(0x0F); emitter->byte(0xB6); emitter->byte(0xC0);
            }
            else if (cast_type == TYPE_STRUCT || cast_type == TYPE_VOID) {
                return false;
            }
            expr_type = cast_type;
            expr_element = cast_element;
            expr_struct = cast_struct;
            return !emitter->failed;
        }
    }

    if (take("+"))
        return unary_expression();

    if (take("-")) {
        if (!unary_expression())
            return false;

        emitter->byte(0x48);
        emitter->byte(0xF7);
        emitter->byte(0xD8);
        expr_type = TYPE_INTEGER;
        expr_element = TYPE_VOID;
        expr_struct = NO_STRUCT;
        return true;
    }

    if (take("!")) {
        if (!unary_expression())
            return false;

        emit_test_rax();

        emitter->byte(0x0F);
        emitter->byte(0x94);
        emitter->byte(0xC0);

        emitter->byte(0x48);
        emitter->byte(0x0F);
        emitter->byte(0xB6);
        emitter->byte(0xC0);

        expr_type = TYPE_INTEGER;
        expr_element = TYPE_VOID;
        expr_struct = NO_STRUCT;
        return true;
    }

    if (take("~")) {
        if (!unary_expression())
            return false;

        emitter->byte(0x48);
        emitter->byte(0xF7);
        emitter->byte(0xD0);

        expr_type = TYPE_INTEGER;
        expr_element = TYPE_VOID;
        expr_struct = NO_STRUCT;
        return true;
    }

    if (take("++") || take("--")) {
        bool increment =
            source_buffer[tokens[token_index - 1].position] == '+';

        if (!is_identifier())
            return false;

        Token name = consume();
        char variable_name[64];
        token_name(variable_name, name);

        int index = find_variable(variable_name);

        if (index < 0)
            return false;

        const Variable& v = variables[index];

        if (v.type == TYPE_ARRAY || v.type == TYPE_STRUCT)
            return false;

        emit_load_variable(uint32_t(index));

        int32_t step = int32_t(step_size(v.type, v.element, v.struct_id));
        emit_add_rax_step(increment ? step : -step);

        emit_store(v.displacement);
        expr_type = v.type;
        expr_element = v.element;
        expr_struct = v.struct_id;
        return true;
    }

    if (take("&")) {
        if (is_identifier() &&
            !token_is(tokens[token_index + 1], "[") &&
            !token_is(tokens[token_index + 1], ".") &&
            !token_is(tokens[token_index + 1], "->")) {
            char variable_name[64];
            token_name(variable_name, tokens[token_index]);

            int index = find_variable(variable_name);

            if (index >= 0) {
                consume();

                const Variable& v = variables[index];

                if (v.type == TYPE_ARRAY)
                    return false;

                emit_lea_rax(v.displacement);
                expr_type = TYPE_POINTER;
                expr_element = v.type;
                expr_struct = v.type == TYPE_STRUCT ? v.struct_id : NO_STRUCT;
                return true;
            }
        }

        if (!unary_expression())
            return false;

        if (lvalue_valid && lvalue_end == emitter->size) {
            uint8_t element = lvalue_type;
            emitter->size = lvalue_start;   // drop the load: rax is the address
            lvalue_valid = false;
            expr_type = TYPE_POINTER;
            expr_element = element;
            expr_struct = NO_STRUCT;
            return true;
        }

        if (expr_type == TYPE_STRUCT) {     // address of a struct object or element
            expr_type = TYPE_POINTER;
            expr_element = TYPE_STRUCT;
            return true;
        }

        return false;
    }

    if (take("*")) {
        if (!unary_expression() || expr_type != TYPE_POINTER)
            return false;

        uint8_t element = expr_element;
        uint8_t struct_id = expr_struct;

        if (element == TYPE_STRUCT) {       // *p is the object itself
            expr_type = TYPE_STRUCT;
            expr_element = TYPE_VOID;
            expr_struct = struct_id;
            return true;
        }

        uint32_t start = emitter->size;
        load_through_rax(element);
        set_lvalue(start, element);
        expr_type = element;
        expr_element = TYPE_VOID;
        expr_struct = NO_STRUCT;
        return true;
    }

    return primary_expression();
}

static bool assignment_expression(uint32_t minimum) {
    if (minimum > 1 || !is_identifier())
        return false;

    Token name = tokens[token_index];

    uint32_t op_index = token_index + 1;

    bool assignment =
        token_is(tokens[op_index], "=") ||
        token_is(tokens[op_index], "+=") ||
        token_is(tokens[op_index], "-=") ||
        token_is(tokens[op_index], "*=") ||
        token_is(tokens[op_index], "/=") ||
        token_is(tokens[op_index], "%=") ||
        token_is(tokens[op_index], "&=") ||
        token_is(tokens[op_index], "|=") ||
        token_is(tokens[op_index], "^=");

    if (!assignment)
        return false;

    char variable_name[64];
    token_name(variable_name, name);

    int index = find_variable(variable_name);

    if (index < 0)
        return false;

    if (variables[index].type == TYPE_ARRAY)
        return false;

    ++token_index;

    Token operation = consume();

    if (token_is(operation, "=")) {
        if (!expression(1))
            return false;
    }
    else {
        emit_load_variable(uint32_t(index));
        emit_push_rax();

        if (!expression(1))
            return false;

        emitter->byte(0x48);
        emitter->byte(0x89);
        emitter->byte(0xC1);

        emit_pop_rax();

        if (variables[index].type == TYPE_POINTER &&
            (token_is(operation, "+=") || token_is(operation, "-=")))
            emit_scale_rcx(pointee_size(variables[index].element, variables[index].struct_id));

        char op[2] = {source_buffer[operation.position], 0};

        if (equal(op, "&") ||
            equal(op, "|") ||
            equal(op, "^")) {
            emit_binary(op);
        }
        else {
            emit_binary(op);
        }
    }

    emit_store(variables[index].displacement);
    expr_type = variables[index].type;
    expr_element = variables[index].element;
    return true;
}

static bool expression(uint32_t minimum) {
    if (assignment_expression(minimum))
        return true;

    if (!unary_expression())
        return false;

    for (;;) {
        if (minimum <= 1 &&
            lvalue_valid &&
            lvalue_end == emitter->size &&
            (at_assignment_operator() || at_postfix_operator()))
            return store_to_lvalue();

        uint32_t p = precedence();

        if (!p || p < minimum)
            break;

        Token operation = consume();

        char op[4] = {0};

        for (uint32_t i = 0; i < operation.length && i < 3; ++i)
            op[i] = source_buffer[operation.position + i];

        if (equal(op, "&&") || equal(op, "||")) {
            emit_test_rax();

            uint32_t skip = emitter->conditional_jump(
                equal(op, "&&") ? 0x84 : 0x85
            );

            if (!expression(p + 1))
                return false;

            emit_test_rax();

            emitter->byte(0x0F);
            emitter->byte(0x95);
            emitter->byte(0xC0);

            emitter->byte(0x48);
            emitter->byte(0x0F);
            emitter->byte(0xB6);
            emitter->byte(0xC0);

            uint32_t done = emitter->jump(0xE9);

            emitter->patch(skip, emitter->size);

            emit_mov_rax(equal(op, "&&") ? 0 : 1);

            emitter->patch(done, emitter->size);
            expr_type = TYPE_INTEGER;
            expr_element = TYPE_VOID;
            continue;
        }

        uint8_t left_type = expr_type;
        uint8_t left_element = expr_element;
        uint8_t left_struct = expr_struct;

        emit_push_rax();

        if (!expression(p + 1))
            return false;

        uint8_t right_type = expr_type;
        uint8_t right_element = expr_element;
        uint8_t right_struct = expr_struct;

        emitter->byte(0x48);
        emitter->byte(0x89);
        emitter->byte(0xC1);

        emit_pop_rax();

        bool left_pointer = left_type == TYPE_POINTER;
        bool right_pointer = right_type == TYPE_POINTER;

        if (equal(op, "-") && left_pointer && right_pointer) {
            // Pointer difference, measured in elements.
            emit_binary(op);
            emit_divide_rax_by(pointee_size(left_element, left_struct));
            expr_type = TYPE_INTEGER;
            expr_element = TYPE_VOID;
        }
        else if ((equal(op, "+") || equal(op, "-")) &&
                 left_pointer && !right_pointer) {
            emit_scale_rcx(pointee_size(left_element, left_struct));
            emit_binary(op);
            expr_type = TYPE_POINTER;
            expr_element = left_element;
            expr_struct = left_struct;
        }
        else if (equal(op, "+") && right_pointer && !left_pointer) {
            emit_scale_rax(pointee_size(right_element, right_struct));
            emit_binary(op);
            expr_type = TYPE_POINTER;
            expr_element = right_element;
            expr_struct = right_struct;
        }
        else {
            emit_binary(op);
            expr_type = TYPE_INTEGER;
            expr_element = TYPE_VOID;
        }
    }

    if (minimum <= 1 && take("?")) {
        emit_test_rax();
        uint32_t otherwise = emitter->conditional_jump(0x84);
        if (!expression(1) || !require(":"))
            return false;
        uint8_t true_type = expr_type;
        uint8_t true_element = expr_element;
        uint8_t true_struct = expr_struct;
        uint32_t done = emitter->jump(0xE9);
        emitter->patch(otherwise, emitter->size);
        if (!expression(1))
            return false;
        emitter->patch(done, emitter->size);
        if (expr_type != true_type || expr_element != true_element || expr_struct != true_struct) {
            expr_type = TYPE_INTEGER;
            expr_element = TYPE_VOID;
            expr_struct = NO_STRUCT;
        }
    }

    return !emitter->failed;
}

static bool declaration(bool semicolon = true) {
    uint8_t type;
    uint8_t element;
    uint8_t struct_id;

    if (!parse_type(type, element, struct_id) ||
        type == TYPE_VOID ||
        !is_identifier())
        return false;

    Token name = consume();

    char variable_name[64];
    token_name(variable_name, name);

    if (take("[")) {
        if (type == TYPE_POINTER ||
            tokens[token_index].kind != TOK_NUMBER)
            return false;

        uint64_t count = consume().value;

        if (!require("]") || count == 0 || count > 65536)
            return false;

        int array = reserve_storage(variable_name, TYPE_ARRAY, type, struct_id, uint32_t(count));

        if (array < 0)
            return false;

        zero_storage(uint32_t(array));

        if (take("=")) {
            const Variable& v = variables[array];
            uint32_t unit = pointee_size(type, struct_id);
            uint32_t initialized = 0;

            if (tokens[token_index].kind == TOK_STRING) {
                if (type != TYPE_CHARACTER)
                    return false;
                Token literal = consume();
                uint32_t begin = literal.position + 1;
                uint32_t end = literal.position + literal.length - 1;
                for (uint32_t i = begin; i < end; ++i) {
                    uint8_t value = uint8_t(source_buffer[i]);
                    if (value == '\\' && i + 1 < end) {
                        char escaped = source_buffer[++i];
                        if (escaped == 'n') value = '\n';
                        else if (escaped == 'r') value = '\r';
                        else if (escaped == 't') value = '\t';
                        else if (escaped == '0') value = 0;
                        else value = uint8_t(escaped);
                    }
                    if (initialized >= count)
                        return false;
                    emitter->byte(0xC6); emitter->byte(0x85);
                    emitter->dword(uint32_t(v.displacement) + initialized * unit);
                    emitter->byte(value);
                    ++initialized;
                }
                if (initialized < count) {
                    emitter->byte(0xC6); emitter->byte(0x85);
                    emitter->dword(uint32_t(v.displacement) + initialized * unit);
                    emitter->byte(0);
                }
            }
            else if (take("{")) {
                if (!take("}")) {
                    for (;;) {
                        if (initialized >= count || !expression())
                            return false;
                        emitter->byte(0x48); emitter->byte(0x8D); emitter->byte(0x95);
                        emitter->dword(uint32_t(v.displacement) + initialized * unit);
                        store_through_rdx(type);
                        ++initialized;
                        if (take("}")) break;
                        if (!require(",")) return false;
                        if (take("}")) break;
                    }
                }
            }
            else {
                return false;
            }
        }

        return !semicolon || require(";");
    }

    if (type == TYPE_STRUCT) {
        int object = reserve_storage(variable_name, TYPE_STRUCT, TYPE_VOID, struct_id, 1);

        if (object < 0)
            return false;

        zero_storage(uint32_t(object));
        return !semicolon || require(";");
    }

    int index = add_variable(variable_name, type, element, struct_id);

    if (index < 0)
        return false;

    if (take("=")) {
        if (!expression())
            return false;
    }
    else {
        emit_mov_rax(0);
    }

    emit_store(variables[index].displacement);

    return !semicolon || require(";");
}

struct Loop {
    uint32_t breaks[MAX_PATCHES];
    uint32_t continues[MAX_PATCHES];

    uint32_t break_count;
    uint32_t continue_count;

    uint32_t continue_target;
};

static Loop loops[MAX_LOOPS];
static uint32_t loop_count;

static bool block() {
    if (!require("{"))
        return false;

    uint32_t old_variables = variable_count;

    while (!is("}") && tokens[token_index].kind != TOK_END) {
        if (!statement())
            return false;
    }

    if (!require("}"))
        return false;

    for (uint32_t i = old_variables; i < variable_count; ++i)
        variables[i].active = false;

    variable_count = old_variables;

    return true;
}

static void emit_print_string() {
    // rax is a NUL-terminated char pointer. Compute its length, then write it.
    emitter->byte(0x48); emitter->byte(0x89); emitter->byte(0xC7); // mov rdi,rax
    emitter->byte(0x48); emitter->byte(0x89); emitter->byte(0xFE); // mov rsi,rdi
    uint32_t loop = emitter->size;
    emitter->byte(0x80); emitter->byte(0x3E); emitter->byte(0x00); // cmp byte [rsi],0
    uint32_t done = emitter->conditional_jump(0x84);
    emitter->byte(0x48); emitter->byte(0xFF); emitter->byte(0xC6); // inc rsi
    emitter->patch(emitter->jump(0xE9), loop);
    emitter->patch(done, emitter->size);
    emitter->byte(0x48); emitter->byte(0x29); emitter->byte(0xFE); // sub rsi,rdi
    emitter->byte(0xB8); emitter->dword(1); // write
    emitter->byte(0xCD); emitter->byte(0x80);
}

static void emit_print_integer() {
    // Signed decimal printer. Uses a 32-byte scratch area below rsp and
    // volatile registers only, preserving the surrounding function frame.
    emit_sub_rsp(32);
    emitter->byte(0x48); emitter->byte(0x8D); emitter->byte(0x7C); emitter->byte(0x24); emitter->byte(0x1F); // lea rdi,[rsp+31]
    emitter->byte(0xC6); emitter->byte(0x07); emitter->byte(0x00); // terminator
    emitter->byte(0x45); emitter->byte(0x31); emitter->byte(0xDB); // xor r11d,r11d
    emit_test_rax();
    uint32_t nonnegative = emitter->conditional_jump(0x89); // jns
    emitter->byte(0x41); emitter->byte(0xBB); emitter->dword(1); // mov r11d,1
    emitter->byte(0x48); emitter->byte(0xF7); emitter->byte(0xD8); // neg rax
    emitter->patch(nonnegative, emitter->size);
    emitter->byte(0x41); emitter->byte(0xBA); emitter->dword(10); // mov r10d,10
    uint32_t loop = emitter->size;
    emitter->byte(0x48); emitter->byte(0x31); emitter->byte(0xD2); // xor rdx,rdx
    emitter->byte(0x49); emitter->byte(0xF7); emitter->byte(0xF2); // div r10
    emitter->byte(0x80); emitter->byte(0xC2); emitter->byte('0'); // add dl,'0'
    emitter->byte(0x48); emitter->byte(0xFF); emitter->byte(0xCF); // dec rdi
    emitter->byte(0x88); emitter->byte(0x17); // mov [rdi],dl
    emit_test_rax();
    uint32_t repeat = emitter->conditional_jump(0x85); // jnz
    emitter->patch(repeat, loop);
    emitter->byte(0x45); emitter->byte(0x85); emitter->byte(0xDB); // test r11d,r11d
    uint32_t no_sign = emitter->conditional_jump(0x84); // jz
    emitter->byte(0x48); emitter->byte(0xFF); emitter->byte(0xCF); // dec rdi
    emitter->byte(0xC6); emitter->byte(0x07); emitter->byte('-'); // mov byte [rdi],'-'
    emitter->patch(no_sign, emitter->size);
    emitter->byte(0x48); emitter->byte(0x8D); emitter->byte(0x74); emitter->byte(0x24); emitter->byte(0x1F); // lea rsi,[rsp+31]
    emitter->byte(0x48); emitter->byte(0x29); emitter->byte(0xFE); // sub rsi,rdi
    emitter->byte(0xB8); emitter->dword(1); // write
    emitter->byte(0xCD); emitter->byte(0x80);
    emit_add_rsp(32);
}

static bool output_statement() {
    if (!require("cout"))
        return false;

    while (take("<<")) {
        if (tokens[token_index].kind == TOK_STRING) {
            Token string = consume();

            if (string_count >= MAX_STRINGS)
                return false;

            uint32_t begin = string.position + 1;
            uint32_t end = string.position + string.length - 1;

            uint32_t offset = string_used;

            for (uint32_t i = begin; i < end; ++i) {
                uint8_t c = uint8_t(source_buffer[i]);

                if (c == '\\' && i + 1 < end) {
                    char escaped = source_buffer[++i];

                    if (escaped == 'n') c = '\n';
                    else if (escaped == 'r') c = '\r';
                    else if (escaped == 't') c = '\t';
                    else if (escaped == '0') c = 0;
                    else c = uint8_t(escaped);
                }

                if (string_used >= sizeof(string_data))
                    return false;

                string_data[string_used++] = c;
            }

            uint32_t index = string_count++;

            string_offsets[index] = offset;
            string_lengths[index] = string_used - offset;

            // lea rdi, [rip + displacement]
            emitter->byte(0x48);
            emitter->byte(0x8D);
            emitter->byte(0x3D);

            string_positions[index] = emitter->size;
            emitter->dword(0);

            // mov rsi, string length
            emitter->byte(0x48);
            emitter->byte(0xBE);
            emitter->qword(string_lengths[index]);

            // mov eax, 1 ; syscall 1 = terminal write
            emitter->byte(0xB8);
            emitter->dword(1);

            emitter->byte(0xCD);
            emitter->byte(0x80);
        }
        else if (take("endl")) {
            static const char newline[] = "\n";

            if (string_count >= MAX_STRINGS)
                return false;

            uint32_t index = string_count++;

            string_offsets[index] = string_used;
            string_lengths[index] = 1;
            string_data[string_used++] = newline[0];

            emitter->byte(0x48);
            emitter->byte(0x8D);
            emitter->byte(0x3D);

            string_positions[index] = emitter->size;
            emitter->dword(0);

            emitter->byte(0x48);
            emitter->byte(0xBE);
            emitter->qword(1);

            emitter->byte(0xB8);
            emitter->dword(1);

            emitter->byte(0xCD);
            emitter->byte(0x80);
        }
        else {
            // The expression parser stops before the next stream operator.
            // This supports integers, characters, booleans, and string pointers
            // (the latter are printed as numeric addresses for now).
            output_expression_mode = true;
            bool parsed = expression(1);
            output_expression_mode = false;
            if (!parsed)
                return false;
            if (expr_type == TYPE_POINTER && expr_element == TYPE_CHARACTER)
                emit_print_string();
            else
                emit_print_integer();
        }
    }

    return require(";");
}

// True when the statement starts with "*name" followed by an assignment.
static bool deref_assignment_ahead() {
    if (!is("*") || token_index + 2 >= token_count)
        return false;

    const Token& target = tokens[token_index + 1];
    const Token& operation = tokens[token_index + 2];

    if (target.kind != TOK_IDENTIFIER)
        return false;

    return token_is(operation, "=") ||
           token_is(operation, "+=") ||
           token_is(operation, "-=") ||
           token_is(operation, "*=") ||
           token_is(operation, "/=") ||
           token_is(operation, "%=") ||
           token_is(operation, "&=") ||
           token_is(operation, "|=") ||
           token_is(operation, "^=");
}

// Handles "*p = value;" and "*p op= value;" at statement level.
static bool deref_assignment() {
    ++token_index;  // '*'

    Token name = consume();
    char variable_name[64];
    token_name(variable_name, name);

    int index = find_variable(variable_name);

    if (index < 0 || variables[index].type != TYPE_POINTER)
        return false;

    uint8_t element = variables[index].element;

    emit_load_variable(uint32_t(index));  // rax = pointer
    emit_push_rax();                  // push address

    Token operation = consume();

    if (!expression(1))
        return false;

    if (token_is(operation, "=")) {
        emit_pop_rdx();              // pop rdx = address
        store_through_rdx(element);
    }
    else {
        // rcx = rhs; rdx = address (kept on the stack); rax = current value
        emitter->byte(0x48);
        emitter->byte(0x89);
        emitter->byte(0xC1);              // mov rcx, rax
        emitter->byte(0x48);
        emitter->byte(0x8B);
        emitter->byte(0x14);
        emitter->byte(0x24);              // mov rdx, [rsp]
        emitter->byte(0x48);
        emitter->byte(0x89);
        emitter->byte(0xD0);              // mov rax, rdx
        load_through_rax(element);

        char op[2] = {source_buffer[operation.position], 0};
        emit_binary(op);

        emit_pop_rdx();              // pop rdx = address
        store_through_rdx(element);
    }

    return require(";");
}

// True when the current token begins a declaration: a built-in type keyword,
// struct/class, or an identifier naming a known struct.
static bool starts_declaration() {
    if (is("int") || is("char") || is("long") || is("bool") ||
        is("short") || is("void") || is("struct") || is("class") || is("enum"))
        return true;

    if (!is_identifier())
        return false;

    char name[64];
    token_name(name, tokens[token_index]);
    return find_struct(name) >= 0;
}

static bool statement() {
    if (take(";"))
        return true;

    if (deref_assignment_ahead())
        return deref_assignment();

    if (is("{"))
        return block();

    if (take("return")) {
        if (!take(";")) {
            if (!expression() || !require(";"))
                return false;
        }
        else {
            emit_mov_rax(0);
        }

        emitter->byte(0xC9);
        emitter->byte(0xC3);

        return true;
    }

    if (take("if")) {
        if (!require("(") ||
            !expression() ||
            !require(")"))
            return false;

        emit_test_rax();

        uint32_t otherwise =
            emitter->conditional_jump(0x84);

        if (!statement())
            return false;

        if (take("else")) {
            uint32_t done = emitter->jump(0xE9);

            emitter->patch(otherwise, emitter->size);

            if (!statement())
                return false;

            emitter->patch(done, emitter->size);
        }
        else {
            emitter->patch(otherwise, emitter->size);
        }

        return true;
    }

    if (take("while")) {
        if (loop_count >= MAX_LOOPS ||
            !require("("))
            return false;

        uint32_t condition = emitter->size;

        if (!expression() || !require(")"))
            return false;

        emit_test_rax();

        uint32_t exit =
            emitter->conditional_jump(0x84);

        Loop& loop = loops[loop_count++];

        loop.break_count = 0;
        loop.continue_count = 0;
        loop.continue_target = condition;

        if (!statement())
            return false;

        emitter->patch(
            emitter->jump(0xE9),
            condition
        );

        uint32_t end = emitter->size;

        emitter->patch(exit, end);

        for (uint32_t i = 0; i < loop.break_count; ++i)
            emitter->patch(loop.breaks[i], end);

        for (uint32_t i = 0; i < loop.continue_count; ++i)
            emitter->patch(loop.continues[i], condition);

        --loop_count;
        return true;
    }

    if (take("do")) {
        if (loop_count >= MAX_LOOPS)
            return false;

        uint32_t start = emitter->size;

        Loop& loop = loops[loop_count++];

        loop.break_count = 0;
        loop.continue_count = 0;

        if (!statement() ||
            !require("while") ||
            !require("("))
            return false;

        uint32_t condition = emitter->size;
        loop.continue_target = condition;

        if (!expression() ||
            !require(")") ||
            !require(";"))
            return false;

        emit_test_rax();

        uint32_t back =
            emitter->conditional_jump(0x85);

        emitter->patch(back, start);

        uint32_t end = emitter->size;

        for (uint32_t i = 0; i < loop.break_count; ++i)
            emitter->patch(loop.breaks[i], end);

        for (uint32_t i = 0; i < loop.continue_count; ++i)
            emitter->patch(loop.continues[i], condition);

        --loop_count;
        return true;
    }

    if (take("for")) {
        if (loop_count >= MAX_LOOPS ||
            !require("("))
            return false;

        uint32_t old_variables = variable_count;

        if (take(";")) {
        }
        else if (starts_declaration()) {
            if (!declaration())
                return false;
        }
        else {
            if (!expression() || !require(";"))
                return false;
        }

        uint32_t condition = emitter->size;

        if (take(";")) {
            emit_mov_rax(1);
        }
        else {
            if (!expression() || !require(";"))
                return false;
        }

        emit_test_rax();

        uint32_t exit =
            emitter->conditional_jump(0x84);

        uint32_t to_body = emitter->jump(0xE9);

        uint32_t increment = emitter->size;

        if (!take(")")) {
            if (!expression() || !require(")"))
                return false;
        }

        emitter->patch(
            emitter->jump(0xE9),
            condition
        );

        uint32_t body = emitter->size;
        emitter->patch(to_body, body);

        Loop& loop = loops[loop_count++];

        loop.break_count = 0;
        loop.continue_count = 0;
        loop.continue_target = increment;

        if (!statement())
            return false;

        emitter->patch(
            emitter->jump(0xE9),
            increment
        );

        uint32_t end = emitter->size;

        emitter->patch(exit, end);

        for (uint32_t i = 0; i < loop.break_count; ++i)
            emitter->patch(loop.breaks[i], end);

        for (uint32_t i = 0; i < loop.continue_count; ++i)
            emitter->patch(loop.continues[i], increment);

        --loop_count;

        for (uint32_t i = old_variables; i < variable_count; ++i)
            variables[i].active = false;

        variable_count = old_variables;

        return true;
    }

    if (take("break")) {
        if (!loop_count || !require(";"))
            return false;

        Loop& loop = loops[loop_count - 1];

        if (loop.break_count >= MAX_PATCHES)
            return false;

        loop.breaks[loop.break_count++] =
            emitter->jump(0xE9);

        return true;
    }

    if (take("continue")) {
        if (!loop_count || !require(";"))
            return false;

        Loop& loop = loops[loop_count - 1];

        if (loop.continue_count >= MAX_PATCHES)
            return false;

        loop.continues[loop.continue_count++] =
            emitter->jump(0xE9);

        return true;
    }

    if (is("cout"))
        return output_statement();

    if (take("cin")) {
        if (!require(">>") || !is_identifier())
            return false;
        Token target = consume();
        char name[64];
        token_name(name, target);
        int index = find_variable(name);
        if (index < 0 || !require(";"))
            return false;
        const Variable& v = variables[index];
        if (v.type == TYPE_ARRAY || v.type == TYPE_STRUCT || v.type == TYPE_POINTER || v.type == TYPE_VOID)
            return false;

        if (v.type == TYPE_CHARACTER || v.type == TYPE_BOOLEAN) {
            // Read one key and store its low byte.
            emitter->byte(0xB8); emitter->dword(2);
            emitter->byte(0x31); emitter->byte(0xFF);
            emitter->byte(0xCD); emitter->byte(0x80);
        }
        else {
            // Read a signed decimal integer until Enter. The HYPER key-read
            // syscall returns one character in rax, matching read_key().
            emitter->byte(0x45); emitter->byte(0x31); emitter->byte(0xC0); // xor r8d,r8d
            emitter->byte(0x45); emitter->byte(0x31); emitter->byte(0xC9); // xor r9d,r9d
            uint32_t read_loop = emitter->size;
            emitter->byte(0xB8); emitter->dword(2);
            emitter->byte(0x31); emitter->byte(0xFF);
            emitter->byte(0xCD); emitter->byte(0x80);
            emitter->byte(0x3C); emitter->byte(10);
            uint32_t newline = emitter->conditional_jump(0x84);
            emitter->byte(0x3C); emitter->byte(13);
            uint32_t carriage = emitter->conditional_jump(0x84);
            emitter->byte(0x3C); emitter->byte('-');
            uint32_t not_minus = emitter->conditional_jump(0x85);
            emitter->byte(0x41); emitter->byte(0xB9); emitter->dword(1); // mov r9d,1
            uint32_t next_char = emitter->jump(0xE9);
            emitter->patch(not_minus, emitter->size);
            emitter->byte(0x3C); emitter->byte(' ');
            uint32_t not_space = emitter->conditional_jump(0x85);
            emitter->patch(emitter->jump(0xE9), read_loop);
            emitter->patch(not_space, emitter->size);
            emitter->byte(0x3C); emitter->byte('0');
            uint32_t below_digit = emitter->conditional_jump(0x82);
            emitter->byte(0x3C); emitter->byte('9');
            uint32_t above_digit = emitter->conditional_jump(0x87);
            emitter->byte(0x2C); emitter->byte('0');
            emitter->byte(0x48); emitter->byte(0x0F); emitter->byte(0xB6); emitter->byte(0xC0);
            emitter->byte(0x4D); emitter->byte(0x6B); emitter->byte(0xC0); emitter->byte(10); // imul r8,r8,10
            emitter->byte(0x49); emitter->byte(0x01); emitter->byte(0xC0); // add r8,rax
            emitter->patch(emitter->jump(0xE9), read_loop);
            uint32_t finish = emitter->size;
            emitter->patch(newline, finish);
            emitter->patch(carriage, finish);
            emitter->patch(below_digit, finish);
            emitter->patch(above_digit, finish);
            emitter->patch(next_char, read_loop);
            emitter->byte(0x45); emitter->byte(0x85); emitter->byte(0xC9); // test r9d,r9d
            uint32_t positive = emitter->conditional_jump(0x84);
            emitter->byte(0x49); emitter->byte(0xF7); emitter->byte(0xD8); // neg r8
            emitter->patch(positive, emitter->size);
            emitter->byte(0x4C); emitter->byte(0x89); emitter->byte(0xC0); // mov rax,r8
        }
        emit_store(v.displacement);
        return !emitter->failed;
    }

    if (starts_declaration())
        return declaration();

    if (!expression() || !require(";"))
        return false;

    return true;
}

static bool compile_function(uint32_t index) {
    Function& function = functions[index];

    variable_count = 0;
    stack_slots = 0;
    stack_depth = 0;
    current_struct = function.struct_id;

    token_index = function.body_start;

    // push rbp
    emitter->byte(0x55);

    // mov rbp, rsp
    emitter->byte(0x48);
    emitter->byte(0x89);
    emitter->byte(0xE5);

    // sub rsp, FRAME_SIZE
    emitter->byte(0x48);
    emitter->byte(0x81);
    emitter->byte(0xEC);
    emitter->dword(FRAME_SIZE);

    static const uint8_t argument_registers[6][2] = {
        {0x48, 0x89}, // RDI
        {0x48, 0x89}, // RSI
        {0x48, 0x89}, // RDX
        {0x48, 0x89}, // RCX
        {0x4C, 0x89}, // R8
        {0x4C, 0x89}  // R9
    };

    static const uint8_t argument_modrm[6] = {
        0xBD, // [rbp - disp32], rdi
        0xB5, // [rbp - disp32], rsi
        0x95, // [rbp - disp32], rdx
        0x8D, // [rbp - disp32], rcx
        0x85, // [rbp - disp32], r8
        0x8D  // [rbp - disp32], r9
    };

    for (uint32_t i = 0; i < function.argument_count; ++i) {
        int variable = add_variable(
            function.arguments[i],
            function.argument_types[i],
            function.argument_elements[i],
            function.argument_structs[i]
        );

        if (variable < 0)
            return false;

        if (i < 4) {
            emitter->byte(argument_registers[i][0]);
            emitter->byte(argument_registers[i][1]);
            emitter->byte(argument_modrm[i]);
            emitter->dword(
                uint32_t(variables[variable].displacement)
            );
        }
        else {
            // Fifth and sixth SysV arguments are on the stack.
            // mov rax, [rbp + 16/24]
            emitter->byte(0x48);
            emitter->byte(0x8B);
            emitter->byte(0x85);
            emitter->dword(16 + (i - 4) * 8);

            emit_store(variables[variable].displacement);
        }
    }

    while (token_index < function.body_end) {
        if (!statement())
            return false;
    }

    // Default return value.
    emitter->byte(0x31);
    emitter->byte(0xC0);

    emitter->byte(0xC9);
    emitter->byte(0xC3);

    function.entry = emitter->size;

    // Correct entry is set before emitting the function body.
    // The caller resets it below through the saved start position.
    return !emitter->failed;
}

static bool build_elf(uint64_t* output_size) {
    token_index = 0;
    if (!preprocess_source() || !lex_source() || !discover_functions())
        return false;

    Emitter code = {
        elf_buffer + 0x1000,
        0,
        MAX_LOAD_SEGMENT,
        false
    };

    emitter = &code;

    call_count = 0;
    string_count = 0;
    string_used = 0;
    output_expression_mode = false;
    loop_count = 0;

    // Entry stub: call main, then exit(main_result).
    uint32_t main_index = uint32_t(find_function("main"));

    code.byte(0xE8);
    uint32_t entry_call = code.size;
    code.dword(0);

    code.byte(0x48);
    code.byte(0x89);
    code.byte(0xC7);

    code.byte(0xB8);
    code.dword(0);

    code.byte(0xCD);
    code.byte(0x80);

    code.byte(0x0F);
    code.byte(0x0B);

    // Compile every function and retain its actual start offset.
    for (uint32_t i = 0; i < function_count; ++i) {
        uint32_t start = code.size;

        if (!compile_function(i))
            return false;

        functions[i].entry = start;
    }

    // Append string data to the executable segment.
    for (uint32_t i = 0; i < string_count; ++i) {
        uint32_t target = code.size;

        for (uint32_t j = 0; j < string_lengths[i]; ++j)
            code.byte(string_data[string_offsets[i] + j]);

        code.patch(string_positions[i], target);
    }

    // Resolve function calls.
    for (uint32_t i = 0; i < call_count; ++i) {
        uint32_t target_function = call_targets[i];

        if (target_function >= function_count ||
            functions[target_function].entry == UINT32_MAX)
            return false;

        code.patch(
            call_positions[i],
            functions[target_function].entry
        );
    }

    code.patch(entry_call, functions[main_index].entry);

    if (code.failed || !code.size)
        return false;

    uint64_t total_size = 0x1000 + code.size;

    if (total_size > ELF_CAP)
        return false;

    // ELF64 header.
    for (uint32_t i = 0; i < 0x1000; ++i)
        elf_buffer[i] = 0;

    elf_buffer[0] = 0x7F;
    elf_buffer[1] = 'E';
    elf_buffer[2] = 'L';
    elf_buffer[3] = 'F';

    elf_buffer[4] = 2; // ELFCLASS64
    elf_buffer[5] = 1; // little endian
    elf_buffer[6] = 1; // ELF version

    put16(elf_buffer + 16, 2); // ET_EXEC
    put16(elf_buffer + 18, 62); // EM_X86_64
    put32(elf_buffer + 20, 1);

    put64(elf_buffer + 24, USER_BASE);
    put64(elf_buffer + 32, 64);

    put16(elf_buffer + 52, 64);
    put16(elf_buffer + 54, 56);
    put16(elf_buffer + 56, 1);

    // One loadable segment.
    uint8_t* ph = elf_buffer + 64;

    put32(ph + 0, 1);       // PT_LOAD
    put32(ph + 4, 5);       // PF_R | PF_X
    put64(ph + 8, 0x1000);
    put64(ph + 16, USER_BASE);
    put64(ph + 24, USER_BASE);
    put64(ph + 32, code.size);
    put64(ph + 40, code.size);
    put64(ph + 48, 0x1000);

    *output_size = total_size;
    return true;
}

static void write_compile_error_location() {
    if (!token_count || token_index >= token_count) {
        write_text("\nLocation unavailable (lexer or token-table error).\n");
        return;
    }

    uint32_t position = tokens[token_index].position;
    uint32_t line = 1;
    uint32_t column = 1;
    for (uint32_t i = 0; i < position && source_buffer[i]; ++i) {
        if (source_buffer[i] == '\n') { ++line; column = 1; }
        else ++column;
    }

    write_text("\nAt line ");
    write_number(line);
    write_text(", column ");
    write_number(column);
    write_text(" near '");
    if (tokens[token_index].kind == TOK_END) {
        write_text("end of file");
    }
    else {
        char name[64];
        token_name(name, tokens[token_index]);
        write_text(name);
    }
    write_text("'.\n");
}

static bool build_package(uint64_t elf_size, uint64_t* package_size) {
    if (elf_size + 64 > PACKAGE_CAP)
        return false;

    for (uint64_t i = 0; i < elf_size; ++i)
        package_buffer[64 + i] = elf_buffer[i];

    for (uint32_t i = 0; i < 64; ++i)
        package_buffer[i] = 0;

    package_buffer[0] = 'A';
    package_buffer[1] = '2';
    package_buffer[2] = 'E';
    package_buffer[3] = 'X';

    put16(package_buffer + 4, 1);
    put16(package_buffer + 6, 0);

    put32(package_buffer + 8, 64);

    put16(package_buffer + 12, 2); // x86-64
    put16(package_buffer + 14, 1); // ABI 1

    put32(package_buffer + 16, 0);

    put64(package_buffer + 20, 64);
    put64(package_buffer + 28, elf_size);

    put32(
        package_buffer + 36,
        crc32c(package_buffer + 64, elf_size)
    );

    put32(package_buffer + 40, 0);

    put32(
        package_buffer + 40,
        crc32c(package_buffer, 64)
    );

    *package_size = elf_size + 64;
    return true;
}

extern "C"
[[noreturn]]
void _start() {
    write_text("ATL2S A2CC 1.0.0\n");
    write_text("HYPER native compiler\n\n");

    char source_path[256];
    char output_path[256];

    write_text("Source .cpp path: ");
    read_line(source_path, sizeof(source_path));

    write_text("Output .a2ex path: ");
    read_line(output_path, sizeof(output_path));

    if (!source_path[0] ||
        !output_path[0] ||
        equal(source_path, output_path)) {
        write_text("Invalid input/output path.\n");
        exit_program(1);
    }

    write_text("Reading source...\n");

    uint64_t bytes = syscall3(
        3,
        (uint64_t)source_path,
        (uint64_t)source_buffer,
        SOURCE_CAP
    );

    if (int64_t(bytes) < 0) {
        write_text("Source read failed: ");
        write_number(uint64_t(-int64_t(bytes)));
        write_char('\n');
        exit_program(2);
    }

    if (bytes >= SOURCE_CAP) {
        write_text("Source file exceeds compiler limit.\n");
        exit_program(2);
    }

    source_buffer[bytes] = 0;

    write_text("Compiling...\n");

    uint64_t elf_size = 0;

    if (!build_elf(&elf_size)) {
        write_text("Compilation failed: unsupported syntax, invalid declaration, unknown identifier, or code limit exceeded.");
        write_compile_error_location();
        exit_program(3);
    }

    uint64_t package_size = 0;

    if (!build_package(elf_size, &package_size)) {
        write_text("A2EX packaging failed.\n");
        exit_program(4);
    }

    write_text("Writing executable...\n");

    uint64_t result = syscall3(
        4,
        (uint64_t)output_path,
        (uint64_t)package_buffer,
        package_size
    );

    // A2FS status 0 is success. Nonzero is an error.
    if (result != 0) {
        write_text("A2FS write failed, status: ");
        write_number(result);
        write_char('\n');
        exit_program(5);
    }

    write_text("Build successful.\n");
    write_text("Output: ");
    write_text(output_path);
    write_text("\nA2EX size: ");
    write_number(package_size);
    write_char('\n');

    exit_program(0);
}