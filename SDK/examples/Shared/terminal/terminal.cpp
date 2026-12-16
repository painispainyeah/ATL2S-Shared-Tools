#include <stdint.h>
#include <stddef.h>

// HYPER Ring 3 syscall ABI. Arguments are RDI, RSI, RDX, RCX and R8.
static uint64_t call(uint64_t number,
                     uint64_t a = 0, uint64_t b = 0,
                     uint64_t c = 0, uint64_t d = 0,
                     uint64_t e = 0)
{
    register uint64_t rax asm("rax") = number;
    register uint64_t rdi asm("rdi") = a;
    register uint64_t rsi asm("rsi") = b;
    register uint64_t rdx asm("rdx") = c;
    register uint64_t rcx asm("rcx") = d;
    register uint64_t r8  asm("r8")  = e;
    asm volatile("int $0x80"
        : "+a"(rax)
        : "D"(rdi), "S"(rsi), "d"(rdx), "c"(rcx), "r"(r8)
        : "r9", "r10", "r11", "memory");
    return rax;
}

static constexpr uint32_t COLOR_BACKGROUND = 0x101820;
static constexpr uint32_t COLOR_PANEL = 0x202C3A;
static constexpr uint32_t COLOR_TITLE = 0x183A5A;
static constexpr uint32_t COLOR_TEXT = 0xE8EEF5;
static constexpr uint32_t COLOR_MUTED = 0x91A4B8;
static constexpr uint32_t COLOR_ACCENT = 0x55B6E8;
static constexpr unsigned HISTORY_LINES = 96;
static constexpr unsigned LINE_CAPACITY = 96;
static constexpr unsigned DRAW_CAPACITY = 256;

struct DrawCommand
{
    uint32_t type;
    uint32_t x, y, width, height, color;
    char text[96];
};

static DrawCommand draw_commands[DRAW_CAPACITY];
static unsigned draw_count = 0;
static uint32_t screen_width = 1024;
static uint32_t screen_height = 768;
static char history[HISTORY_LINES][LINE_CAPACITY];
static unsigned history_count = 1;
static char command_line[160];
static unsigned command_length = 0;
static bool foreground_running = false;
static bool dirty = true;

static unsigned text_length(const char* value)
{
    unsigned n = 0;
    while (value && value[n]) ++n;
    return n;
}

static void copy_text(char* destination, unsigned capacity, const char* source)
{
    if (!destination || !capacity) return;
    unsigned i = 0;
    while (source && source[i] && i + 1 < capacity)
    {
        destination[i] = source[i];
        ++i;
    }
    destination[i] = 0;
}

static void flush()
{
    if (!draw_count) return;
    call(18, (uint64_t)draw_commands, draw_count);
    draw_count = 0;
}

static DrawCommand& next_command()
{
    if (draw_count == DRAW_CAPACITY) flush();
    DrawCommand& item = draw_commands[draw_count++];
    item.type = 0;
    item.x = item.y = item.width = item.height = item.color = 0;
    item.text[0] = 0;
    return item;
}

static void rectangle(int x, int y, int width, int height, uint32_t color)
{
    if (width <= 0 || height <= 0) return;
    DrawCommand& item = next_command();
    item.type = 1;
    item.x = (uint32_t)x;
    item.y = (uint32_t)y;
    item.width = (uint32_t)width;
    item.height = (uint32_t)height;
    item.color = color;
}

static void draw_text(const char* value, int x, int y, uint32_t color)
{
    if (!value) return;
    DrawCommand& item = next_command();
    item.type = 2;
    item.x = (uint32_t)x;
    item.y = (uint32_t)y;
    item.color = color;
    copy_text(item.text, sizeof(item.text), value);
}

static void new_line()
{
    if (history_count < HISTORY_LINES)
    {
        history[history_count][0] = 0;
        ++history_count;
    }
    else
    {
        for (unsigned i = 1; i < HISTORY_LINES; ++i)
            copy_text(history[i - 1], LINE_CAPACITY, history[i]);
        history[HISTORY_LINES - 1][0] = 0;
    }
    dirty = true;
}

static void clear_history();

static void append_character(char c)
{
    if (c == '\f')
    {
        clear_history();
        return;
    }
    if (c == '\r') return;
    if (c == '\n')
    {
        new_line();
        return;
    }
    if (c == '\b')
    {
        char* line = history[history_count - 1];
        const unsigned n = text_length(line);
        if (n) line[n - 1] = 0;
        dirty = true;
        return;
    }

    char* line = history[history_count - 1];
    unsigned n = text_length(line);
    if (n + 1 >= LINE_CAPACITY)
    {
        new_line();
        line = history[history_count - 1];
        n = 0;
    }
    line[n] = c;
    line[n + 1] = 0;
    dirty = true;
}

static void append_text(const char* value)
{
    if (!value) return;
    while (*value) append_character(*value++);
}

static void prompt()
{
    append_text("ATL2S> ");
}

static void clear_history()
{
    for (unsigned i = 0; i < HISTORY_LINES; ++i)
        history[i][0] = 0;
    history_count = 1;
    dirty = true;
}

static void render()
{
    const int width = (int)screen_width;
    const int height = (int)screen_height;

    rectangle(0, 0, width, height, COLOR_BACKGROUND);
    rectangle(0, 0, width, 42, COLOR_TITLE);
    draw_text("ATL2S TERMINAL", 18, 14, COLOR_TEXT);
    draw_text("CLI SESSION", width - 150, 14, COLOR_ACCENT);
    rectangle(12, 50, width - 24, height - 90, COLOR_PANEL);

    const unsigned visible_rows =
        height > 120 ? (height - 116) / 18 : 1;
    unsigned first = history_count > visible_rows
        ? history_count - visible_rows : 0;

    for (unsigned row = 0; row < visible_rows; ++row)
    {
        const unsigned index = first + row;
        if (index >= history_count) break;
        draw_text(history[index], 24, 62 + (int)row * 18, COLOR_TEXT);
    }

    rectangle(12, height - 30, width - 24, 1, COLOR_MUTED);
    draw_text(foreground_running
        ? "FOREGROUND CLI APPLICATION"
        : "READY", 20, height - 20, COLOR_MUTED);

    // The desktop owns the global pointer overlay; do not hide it here.
    flush();
    call(16);
    dirty = false;
}

static void send_child_input(char value)
{
    call(25, (uint64_t)&value, 1);
}

static void run_command()
{
    command_line[command_length] = 0;
    append_character('\n');

    if (!command_length)
    {
        prompt();
        return;
    }

    if (command_line[0] == 'e' || command_line[0] == 'E')
    {
        if ((command_line[1] == 'x' || command_line[1] == 'X') &&
            (command_line[2] == 'i' || command_line[2] == 'I') &&
            (command_line[3] == 't' || command_line[3] == 'T') &&
            command_line[4] == 0)
        {
            call(0, 0);
            return;
        }
    }

    if ((command_line[0] == 'q' || command_line[0] == 'Q') &&
        (command_line[1] == 'u' || command_line[1] == 'U') &&
        (command_line[2] == 'i' || command_line[2] == 'I') &&
        (command_line[3] == 't' || command_line[3] == 'T') &&
        command_line[4] == 0)
    {
        call(0, 0);
        return;
    }

    if (((command_line[0] == 'c' || command_line[0] == 'C') &&
         (command_line[1] == 'l' || command_line[1] == 'L') &&
         (command_line[2] == 's' || command_line[2] == 'S') &&
         command_line[3] == 0) ||
        ((command_line[0] == 'c' || command_line[0] == 'C') &&
         (command_line[1] == 'l' || command_line[1] == 'L') &&
         (command_line[2] == 'e' || command_line[2] == 'E') &&
         (command_line[3] == 'a' || command_line[3] == 'A') &&
         (command_line[4] == 'r' || command_line[4] == 'R') &&
         command_line[5] == 0))
    {
        clear_history();
        prompt();
        command_length = 0;
        command_line[0] = 0;
        return;
    }

    char output[2048];
    output[0] = 0;
    const uint64_t result = call(
        17,
        (uint64_t)command_line,
        (uint64_t)output,
        sizeof(output)
    );

    if ((int64_t)result < 0)
        append_text("Command failed.\n");
    else
        append_text(output);

    command_length = 0;
    command_line[0] = 0;

    foreground_running = call(26) != 0;
    if (!foreground_running)
        prompt();
}

static void handle_shell_key(uint8_t key)
{
    if (key == 3)
    {
        append_text("^C\n");
        command_length = 0;
        command_line[0] = 0;
        prompt();
        return;
    }

    if (key == '\r' || key == '\n')
    {
        run_command();
        return;
    }

    if (key == '\b' || key == 127)
    {
        if (command_length)
        {
            --command_length;
            command_line[command_length] = 0;
            append_character('\b');
        }
        return;
    }

    if (key >= 32 && key < 127 &&
        command_length + 1 < sizeof(command_line))
    {
        command_line[command_length++] = (char)key;
        command_line[command_length] = 0;
        append_character((char)key);
    }
}

extern "C" [[noreturn]] void _start()
{
    screen_width = (uint32_t)call(13);
    screen_height = (uint32_t)call(14);
    if (screen_width < 640) screen_width = 640;
    if (screen_height < 480) screen_height = 480;

    // Claim a private CLI I/O session. Children launched through syscall 17
    // inherit this terminal as their stdin/stdout destination.
    call(23);

    append_text("ATL2S HYPER TERMINAL 1.0\n");
    append_text("Type HELP for commands. CLI applications run here.\n\n");
    prompt();

    char output[512];
    for (;;)
    {
        const uint64_t available = call(
            24, (uint64_t)output, sizeof(output)
        );
        if (available && available < sizeof(output))
        {
            output[available] = 0;
            append_text(output);
        }
        else if (available >= sizeof(output))
        {
            output[sizeof(output) - 1] = 0;
            append_text(output);
        }

        const bool child_running = call(26) != 0;
        if (foreground_running && !child_running)
        {
            foreground_running = false;
            append_character('\n');
            prompt();
            dirty = true;
        }

        const uint8_t key = (uint8_t)call(12);
        if (key)
        {
            if (child_running)
                send_child_input((char)key);
            else
                handle_shell_key(key);
        }

        if (dirty)
            render();

        asm volatile("pause");
    }
}
