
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
//   cout << "string" << endl
//
// Output: ELF64 ET_EXEC inside a 64-byte A2EX container.

static constexpr uint64_t SOURCE_CAP = 65536;
static constexpr uint64_t TOKEN_CAP = 16000;
static constexpr uint64_t ELF_CAP = 262144;
static constexpr uint64_t PACKAGE_CAP = ELF_CAP + 64;

static constexpr uint64_t USER_BASE = 0x40000000ULL;
static constexpr uint32_t FRAME_SIZE = 2048;
static constexpr uint32_t MAX_VARIABLES = 256;
static constexpr uint32_t MAX_FUNCTIONS = 128;
static constexpr uint32_t MAX_CALLS = 2048;
static constexpr uint32_t MAX_STRINGS = 512;
static constexpr uint32_t MAX_LOOPS = 32;
static constexpr uint32_t MAX_PATCHES = 128;

alignas(16) static char source_buffer[SOURCE_CAP];
alignas(16) static uint8_t elf_buffer[ELF_CAP];
alignas(16) static uint8_t package_buffer[PACKAGE_CAP];

static uint8_t string_data[16384];
static uint32_t string_used;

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

            uint64_t value = 0;

            while (source_buffer[i] >= '0' &&
                   source_buffer[i] <= '9') {
                uint32_t digit = source_buffer[i++] - '0';

                if (value > (UINT64_MAX - digit) / 10)
                    return false;

                value = value * 10 + digit;
                ++t.length;
            }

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
                    else if (escaped == '0') x = 0;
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
    TYPE_POINTER = 4
};

static bool parse_type(uint8_t& type) {
    while (take("const") ||
           take("static") ||
           take("unsigned") ||
           take("signed")) {
    }

    if (take("void")) type = TYPE_VOID;
    else if (take("char")) type = TYPE_CHARACTER;
    else if (take("bool")) type = TYPE_BOOLEAN;
    else if (take("int")) type = TYPE_INTEGER;
    else if (take("long")) {
        take("int");
        type = TYPE_INTEGER;
    }
    else if (take("short")) {
        take("int");
        type = TYPE_INTEGER;
    }
    else {
        return false;
    }

    if (take("*"))
        type = TYPE_POINTER;

    return true;
}

struct Function {
    char name[64];

    uint32_t body_start;
    uint32_t body_end;
    uint32_t entry;

    uint8_t argument_count;
    uint8_t return_type;

    char arguments[6][64];
    uint8_t argument_types[6];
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

static bool discover_functions() {
    function_count = 0;
    token_index = 0;

    while (tokens[token_index].kind != TOK_END) {
        uint8_t return_type;

        if (!parse_type(return_type))
            return false;

        if (!is_identifier() || function_count >= MAX_FUNCTIONS)
            return false;

        Token name = consume();

        Function& function = functions[function_count];

        token_name(function.name, name);
        function.return_type = return_type;
        function.argument_count = 0;
        function.entry = UINT32_MAX;

        if (!require("("))
            return false;

        if (!take(")")) {
            for (;;) {
                uint8_t argument_type;

                if (!parse_type(argument_type))
                    return false;

                if (!is_identifier() ||
                    function.argument_count >= 6)
                    return false;

                Token argument = consume();

                uint32_t index = function.argument_count++;

                token_name(function.arguments[index], argument);
                function.argument_types[index] = argument_type;

                if (take(")"))
                    break;

                if (!require(","))
                    return false;
            }
        }

        if (!require("{"))
            return false;

        function.body_start = token_index;

        uint32_t depth = 1;

        while (tokens[token_index].kind != TOK_END && depth) {
            if (is("{")) ++depth;
            else if (is("}")) --depth;

            ++token_index;
        }

        if (depth)
            return false;

        function.body_end = token_index - 1;

        ++function_count;
    }

    return function_count > 0 && find_function("main") >= 0;
}

struct Variable {
    char name[64];
    int32_t displacement;
    uint8_t type;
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

static int add_variable(const char* name, uint8_t type) {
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

static uint32_t call_positions[MAX_CALLS];
static uint32_t call_targets[MAX_CALLS];
static uint32_t call_count;

static uint32_t string_positions[MAX_STRINGS];
static uint32_t string_offsets[MAX_STRINGS];
static uint32_t string_lengths[MAX_STRINGS];
static uint32_t string_count;

static uint32_t precedence() {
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

static bool call_expression(const Token& name) {
    char function_name[64];
    token_name(function_name, name);

    int function_index = find_function(function_name);

    if (function_index < 0 || !require("("))
        return false;

    uint32_t argument_count = 0;

    if (!take(")")) {
        for (;;) {
            if (argument_count >= 6 ||
                !expression(1))
                return false;

            emitter->byte(0x50);
            ++argument_count;

            if (take(")"))
                break;

            if (!require(","))
                return false;
        }
    }

    if (argument_count != functions[function_index].argument_count)
        return false;

    // Keep RSP 16-byte aligned at the call instruction.
    bool padding = (argument_count & 1u) != 0;

    if (padding) {
        emitter->byte(0x48);
        emitter->byte(0x83);
        emitter->byte(0xEC);
        emitter->byte(0x08);
    }

    static const uint8_t pop_registers[6][2] = {
        {0x5F, 0x00}, // RDI
        {0x5E, 0x00}, // RSI
        {0x5A, 0x00}, // RDX
        {0x59, 0x00}, // RCX
        {0x41, 0x58}, // R8
        {0x41, 0x59}  // R9
    };

    for (int i = int(argument_count) - 1; i >= 0; --i) {
        emitter->byte(pop_registers[i][0]);

        if (pop_registers[i][1])
            emitter->byte(pop_registers[i][1]);
    }

    if (padding) {
        emitter->byte(0x48);
        emitter->byte(0x83);
        emitter->byte(0xC4);
        emitter->byte(0x08);
    }

    uint32_t position = emitter->size;

    emitter->byte(0xE8);
    emitter->dword(0);

    if (call_count >= MAX_CALLS)
        return false;

    call_positions[call_count] = position + 1;
    call_targets[call_count] = uint32_t(function_index);
    ++call_count;

    return true;
}

static bool primary_expression() {
    if (take("(")) {
        if (!expression() || !require(")"))
            return false;

        return true;
    }

    if (tokens[token_index].kind == TOK_NUMBER ||
        tokens[token_index].kind == TOK_CHARACTER) {
        emit_mov_rax(consume().value);
        return true;
    }

    if (tokens[token_index].kind == TOK_STRING)
        return false;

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

    if (is("("))
        return call_expression(name);

    char variable_name[64];
    token_name(variable_name, name);

    int index = find_variable(variable_name);

    if (index < 0)
        return false;

    emit_load(variables[index].displacement);

    if (take("++") || take("--")) {
        bool increment =
            source_buffer[tokens[token_index - 1].position] == '+';

        emitter->byte(0x50);

        emitter->byte(0x48);
        emitter->byte(0x83);
        emitter->byte(0xC0);
        emitter->byte(increment ? 1 : 0xFF);

        emit_store(variables[index].displacement);

        emitter->byte(0x58);
    }

    return true;
}

static bool unary_expression() {
    if (take("+"))
        return unary_expression();

    if (take("-")) {
        if (!unary_expression())
            return false;

        emitter->byte(0x48);
        emitter->byte(0xF7);
        emitter->byte(0xD8);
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

        return true;
    }

    if (take("~")) {
        if (!unary_expression())
            return false;

        emitter->byte(0x48);
        emitter->byte(0xF7);
        emitter->byte(0xD0);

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

        emit_load(variables[index].displacement);

        emitter->byte(0x48);
        emitter->byte(0x83);
        emitter->byte(0xC0);
        emitter->byte(increment ? 1 : 0xFF);

        emit_store(variables[index].displacement);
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

    ++token_index;

    Token operation = consume();

    if (token_is(operation, "=")) {
        if (!expression(1))
            return false;
    }
    else {
        emit_load(variables[index].displacement);
        emitter->byte(0x50);

        if (!expression(1))
            return false;

        emitter->byte(0x48);
        emitter->byte(0x89);
        emitter->byte(0xC1);

        emitter->byte(0x58);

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
    return true;
}

static bool expression(uint32_t minimum) {
    if (assignment_expression(minimum))
        return true;

    if (!unary_expression())
        return false;

    for (;;) {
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
            continue;
        }

        emitter->byte(0x50);

        if (!expression(p + 1))
            return false;

        emitter->byte(0x48);
        emitter->byte(0x89);
        emitter->byte(0xC1);

        emitter->byte(0x58);

        emit_binary(op);
    }

    return !emitter->failed;
}

static bool declaration(bool semicolon = true) {
    uint8_t type;

    if (!parse_type(type) ||
        type == TYPE_VOID ||
        !is_identifier())
        return false;

    Token name = consume();

    char variable_name[64];
    token_name(variable_name, name);

    int index = add_variable(variable_name, type);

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
            return false;
        }
    }

    return require(";");
}

static bool statement() {
    if (take(";"))
        return true;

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
        else if (tokens[token_index].kind == TOK_IDENTIFIER &&
                 (is("int") || is("char") || is("long") ||
                  is("bool") || is("short"))) {
            if (!declaration())
                return false;
        }
        else if (is("int") || is("char") || is("long") ||
                 is("bool") || is("short")) {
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

    if (is("cin"))
        return false;

    if (is("int") || is("char") || is("long") ||
        is("bool") || is("short") || is("void")) {
        return declaration();
    }

    if (!expression() || !require(";"))
        return false;

    return true;
}

static bool compile_function(uint32_t index) {
    Function& function = functions[index];

    variable_count = 0;
    stack_slots = 0;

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
            function.argument_types[i]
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
    if (!lex_source() || !discover_functions())
        return false;

    Emitter code = {
        elf_buffer + 0x1000,
        0,
        ELF_CAP - 0x1000,
        false
    };

    emitter = &code;

    call_count = 0;
    string_count = 0;
    string_used = 0;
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
        SOURCE_CAP - 1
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
        write_text(
            "Compilation failed.\n"
            "Unsupported syntax, invalid declaration, "
            "unknown identifier, or code limit exceeded.\n"
        );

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
