#include <stdint.h>
#include <stddef.h>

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

static constexpr uint32_t C_DESKTOP = 0xD6DCE5;
static constexpr uint32_t C_PANEL = 0xF0F0F0;
static constexpr uint32_t C_DARK = 0x26374A;
static constexpr uint32_t C_TEXT = 0x18212B;
static constexpr uint32_t C_MUTED = 0x667789;
static constexpr uint32_t C_SELECT = 0x2D6FB7;
static constexpr uint32_t C_WHITE = 0xFFFFFF;
static constexpr uint32_t C_BORDER = 0xAAB4BF;
static constexpr unsigned MAX_ENTRIES = 128;
static constexpr unsigned NAME_SIZE = 64;
static constexpr unsigned LIST_SIZE = 4096;
static constexpr unsigned FILE_SIZE = 2048;
static constexpr unsigned DRAW_CAPACITY = 512;

struct DrawCommand {
    uint32_t type;
    uint32_t x, y, width, height, color;
    char text[96];
};

static DrawCommand draws[DRAW_CAPACITY];
static unsigned draw_count = 0;
static uint32_t screen_width = 720;
static uint32_t screen_height = 460;
static char current_path[256] = "/";
static char listing[LIST_SIZE];
static char entries[MAX_ENTRIES][NAME_SIZE];
static bool entry_is_directory[MAX_ENTRIES];
static unsigned entry_count = 0;
static int selected = 0;
static int scroll_offset = 0;
static bool preview_open = false;
static char preview_name[NAME_SIZE];
static char preview_data[FILE_SIZE + 1];
static unsigned preview_size = 0;
static bool naming_folder = false;
static char new_folder_name[NAME_SIZE];
static unsigned new_folder_length = 0;
static char status_text[96] = "Ready";
static int mouse_x = 40, mouse_y = 70;
static bool previous_left = false;
static bool dirty = true;

static unsigned length(const char* s) {
    unsigned n = 0;
    while (s && s[n]) ++n;
    return n;
}

static void copy(char* dst, unsigned cap, const char* src) {
    if (!dst || !cap) return;
    unsigned i = 0;
    while (src && src[i] && i + 1 < cap) { dst[i] = src[i]; ++i; }
    dst[i] = 0;
}

static bool equal(const char* a, const char* b) {
    unsigned i = 0;
    while (a && b && a[i] && b[i]) {
        if (a[i] != b[i]) return false;
        ++i;
    }
    return a && b && a[i] == b[i];
}

static void add_rect(int x, int y, int w, int h, uint32_t color) {
    if (w <= 0 || h <= 0) return;
    if (draw_count == DRAW_CAPACITY) return;
    DrawCommand& d = draws[draw_count++];
    d.type = 1; d.x = x; d.y = y; d.width = w; d.height = h; d.color = color;
    d.text[0] = 0;
}

static void add_text(const char* text, int x, int y, uint32_t color = C_TEXT) {
    if (!text || draw_count == DRAW_CAPACITY) return;
    DrawCommand& d = draws[draw_count++];
    d.type = 2; d.x = x; d.y = y; d.width = d.height = 0; d.color = color;
    copy(d.text, sizeof(d.text), text);
}

static void flush() {
    if (!draw_count) return;
    call(18, (uint64_t)draws, draw_count);
    draw_count = 0;
}

static void join_path(char* out, unsigned cap, const char* name) {
    copy(out, cap, current_path);
    unsigned n = length(out);
    if (n && out[n - 1] != '/' && n + 1 < cap) out[n++] = '/';
    for (unsigned i = 0; name && name[i] && n + 1 < cap; ++i)
        out[n++] = name[i];
    out[n] = 0;
}

static void parent_directory() {
    if (equal(current_path, "/")) return;
    unsigned n = length(current_path);
    while (n > 1 && current_path[n - 1] == '/') current_path[--n] = 0;
    while (n > 1 && current_path[n - 1] != '/') current_path[--n] = 0;
    if (!n) copy(current_path, sizeof(current_path), "/");
    preview_open = false;
    selected = scroll_offset = 0;
}

static void refresh() {
    for (unsigned i = 0; i < sizeof(listing); ++i) listing[i] = 0;
    const uint64_t result = call(15, (uint64_t)current_path,
                                 (uint64_t)listing, sizeof(listing) - 1);
    if ((int64_t)result < 0) {
        copy(status_text, sizeof(status_text), "Could not read directory");
        entry_count = 0;
        dirty = true;
        return;
    }
    unsigned bytes = result < sizeof(listing) - 1 ? (unsigned)result : sizeof(listing) - 1;
    listing[bytes] = 0;
    entry_count = 0;
    const char* p = listing;
    while (*p && entry_count < MAX_ENTRIES) {
        char* name = entries[entry_count];
        unsigned n = 0;
        while (*p && *p != '\n') {
            if (n + 1 < NAME_SIZE) name[n++] = *p;
            ++p;
        }
        if (*p == '\n') ++p;
        name[n] = 0;
        if (!n || equal(name, ".") || equal(name, "../")) continue;
        const unsigned name_len = length(name);
        entry_is_directory[entry_count] = name_len && name[name_len - 1] == '/';
        if (entry_is_directory[entry_count]) name[name_len - 1] = 0;
        ++entry_count;
    }
    if (selected >= (int)entry_count) selected = entry_count ? (int)entry_count - 1 : 0;
    if (selected < 0) selected = 0;
    copy(status_text, sizeof(status_text), "Ready");
    dirty = true;
}

static void open_selected() {
    if (selected < 0 || (unsigned)selected >= entry_count) return;
    if (entry_is_directory[selected]) {
        char next[256];
        join_path(next, sizeof(next), entries[selected]);
        unsigned n = length(next);
        if (n + 1 < sizeof(next)) { next[n] = '/'; next[n + 1] = 0; }
        copy(current_path, sizeof(current_path), next);
        preview_open = false;
        selected = scroll_offset = 0;
        refresh();
        return;
    }

    char path[320];
    join_path(path, sizeof(path), entries[selected]);
    for (unsigned i = 0; i < sizeof(preview_data); ++i) preview_data[i] = 0;
    const uint64_t result = call(3, (uint64_t)path,
                                 (uint64_t)preview_data, FILE_SIZE);
    if ((int64_t)result < 0) {
        copy(status_text, sizeof(status_text), "Unable to open file");
        preview_open = false;
    } else {
        preview_size = result < FILE_SIZE ? (unsigned)result : FILE_SIZE;
        preview_data[preview_size] = 0;
        copy(preview_name, sizeof(preview_name), entries[selected]);
        preview_open = true;
        copy(status_text, sizeof(status_text), "Text preview");
    }
    dirty = true;
}

static void run_fs_command(const char* verb, const char* name) {
    char command[384];
    unsigned n = 0;
    while (verb[n] && n + 1 < sizeof(command)) { command[n] = verb[n]; ++n; }
    if (n + 1 < sizeof(command)) command[n++] = ' ';
    char path[320];
    join_path(path, sizeof(path), name);
    for (unsigned i = 0; path[i] && n + 1 < sizeof(command); ++i)
        command[n++] = path[i];
    command[n] = 0;
    char output[256] = {};
    call(17, (uint64_t)command, (uint64_t)output, sizeof(output));
    copy(status_text, sizeof(status_text), output[0] ? output : "Filesystem command sent");
    refresh();
}

static void create_folder() {
    if (!new_folder_length) {
        naming_folder = false;
        copy(status_text, sizeof(status_text), "Folder creation cancelled");
        dirty = true;
        return;
    }
    new_folder_name[new_folder_length] = 0;
    run_fs_command("mkdir", new_folder_name);
    naming_folder = false;
    new_folder_length = 0;
    new_folder_name[0] = 0;
}

static void delete_selected() {
    if (selected < 0 || (unsigned)selected >= entry_count) return;
    if (entry_is_directory[selected]) {
        copy(status_text, sizeof(status_text), "Delete files only; folders are protected");
        dirty = true;
        return;
    }
    char name[NAME_SIZE];
    copy(name, sizeof(name), entries[selected]);
    run_fs_command("rmfil", name);
    preview_open = false;
}

static void render() {
    const int w = (int)screen_width, h = (int)screen_height;
    add_rect(0, 0, w, h, C_DESKTOP);
    add_rect(0, 0, w, 30, C_DARK);
    add_text("FILE MANAGER", 12, 10, C_WHITE);
    add_text("ATL2S", w - 64, 10, 0xB9D8F2);

    add_rect(0, 30, w, 36, C_PANEL);
    add_rect(8, 36, 44, 24, C_PANEL);
    add_text("UP", 20, 43);
    add_text("NEW FOLDER", 68, 43);
    add_text("DELETE", 178, 43);
    add_text("REFRESH", 258, 43);
    add_rect(8, 70, w - 16, 25, C_WHITE);
    add_text(current_path, 16, 77, C_DARK);

    const int bottom = h - 28;
    const int list_width = preview_open ? w * 43 / 100 : w - 16;
    add_rect(8, 100, list_width, bottom - 108, C_PANEL);
    add_text("NAME", 16, 108, C_MUTED);

    const int row_top = 130;
    const int visible_rows = (bottom - row_top - 8) / 22;
    if (selected < scroll_offset) scroll_offset = selected;
    if (selected >= scroll_offset + visible_rows)
        scroll_offset = selected - visible_rows + 1;
    if (scroll_offset < 0) scroll_offset = 0;

    for (int row = 0; row < visible_rows; ++row) {
        const unsigned index = (unsigned)(scroll_offset + row);
        if (index >= entry_count) break;
        const int y = row_top + row * 22;
        const bool active = (int)index == selected;
        if (active) add_rect(10, y - 2, list_width - 4, 21, C_SELECT);
        add_text(entry_is_directory[index] ? "[DIR]" : "FILE",
                 16, y + 2, active ? C_WHITE : C_MUTED);
        add_text(entries[index], 66, y + 2, active ? C_WHITE : C_TEXT);
    }

    if (preview_open) {
        const int x = list_width + 16;
        const int pw = w - x - 8;
        add_rect(x, 100, pw, bottom - 108, C_PANEL);
        add_text(preview_name, x + 8, 108, C_DARK);
        add_rect(x + 6, 124, pw - 12, 1, C_BORDER);
        unsigned line = 0;
        unsigned col = 0;
        char line_buffer[80];
        for (unsigned i = 0; i <= preview_size && line < 15; ++i) {
            const char ch = i == preview_size ? '\n' : preview_data[i];
            if (ch == '\n' || ch == '\r' || col + 1 >= sizeof(line_buffer)) {
                line_buffer[col] = 0;
                add_text(line_buffer, x + 8, 136 + (int)line * 18, C_TEXT);
                ++line; col = 0;
                if (ch == '\n' && i + 1 < preview_size && preview_data[i + 1] == '\r') ++i;
            } else if ((unsigned char)ch >= 32 && (unsigned char)ch < 127) {
                line_buffer[col++] = ch;
            } else if (ch == 0) {
                line_buffer[col++] = ' ';
            }
        }
        if (preview_size == FILE_SIZE)
            add_text("Preview truncated at 2 KB", x + 8, bottom - 24, C_MUTED);
    }

    add_rect(0, h - 26, w, 26, C_PANEL);
    add_text(status_text, 10, h - 18, C_MUTED);
    if (naming_folder) {
        add_rect(70, h / 2 - 36, w - 140, 76, C_WHITE);
        add_text("NEW FOLDER NAME:", 82, h / 2 - 24, C_DARK);
        add_text(new_folder_name, 82, h / 2 + 2, C_SELECT);
        add_text("ENTER CREATE   ESC CANCEL", 82, h / 2 + 22, C_MUTED);
    }
    flush();
    call(16);
    dirty = false;
}

static void handle_key(uint8_t key) {
    if (!key) return;
    if (naming_folder) {
        if (key == 27) {
            naming_folder = false;
            new_folder_length = 0;
            new_folder_name[0] = 0;
        } else if (key == 13 || key == 10) {
            create_folder();
        } else if (key == 8 || key == 127) {
            if (new_folder_length) new_folder_name[--new_folder_length] = 0;
        } else if (((key >= 'a' && key <= 'z') || (key >= 'A' && key <= 'Z') ||
                    (key >= '0' && key <= '9') || key == '_' || key == '-') &&
                   new_folder_length + 1 < NAME_SIZE) {
            new_folder_name[new_folder_length++] = (char)key;
            new_folder_name[new_folder_length] = 0;
        }
        dirty = true;
        return;
    }

    if (key == 27 && preview_open) {
        preview_open = false; dirty = true; return;
    }
    if (key == 8 || key == 127) { parent_directory(); refresh(); return; }
    if (key == 0x80) { if (selected > 0) --selected; dirty = true; return; }
    if (key == 0x81) { if ((unsigned)(selected + 1) < entry_count) ++selected; dirty = true; return; }
    if (key == 13 || key == 10) { open_selected(); return; }
    if (key == 'r' || key == 'R') { refresh(); return; }
    if (key == 'n' || key == 'N') {
        naming_folder = true; new_folder_length = 0; new_folder_name[0] = 0;
        dirty = true; return;
    }
    if (key == 'd' || key == 'D') { delete_selected(); return; }
    if (key == 'u' || key == 'U') { parent_directory(); refresh(); return; }
}

static void mouse_click() {
    if (mouse_y >= 30 && mouse_y < 66) {
        if (mouse_x < 58) { parent_directory(); refresh(); }
        else if (mouse_x < 170) {
            naming_folder = true; new_folder_length = 0; new_folder_name[0] = 0; dirty = true;
        } else if (mouse_x < 250) delete_selected();
        else refresh();
        return;
    }
    if (mouse_y >= 130 && mouse_x >= 8) {
        const int row = (mouse_y - 130) / 22;
        const int index = scroll_offset + row;
        if (index >= 0 && (unsigned)index < entry_count) {
            selected = index;
            open_selected();
        }
    }
}

extern "C" [[noreturn]] void _start() {
    // The first dimension query creates this process's default compositor
    // window. The desktop can subsequently reposition it through syscall 32.
    screen_width = (uint32_t)call(13);
    screen_height = (uint32_t)call(14);
    if (screen_width < 360) screen_width = 360;
    if (screen_height < 280) screen_height = 280;
    refresh();

    for (;;) {
        const uint64_t mouse = call(11);
        if (mouse & 1) {
            const int dx = (int16_t)((mouse >> 16) & 0xFFFF);
            const int dy = (int16_t)((mouse >> 32) & 0xFFFF);
            const uint8_t buttons = (uint8_t)((mouse >> 8) & 0xFF);
            mouse_x += dx; mouse_y += dy;
            if (mouse_x < 0) mouse_x = 0;
            if (mouse_y < 0) mouse_y = 0;
            if (mouse_x >= (int)screen_width) mouse_x = (int)screen_width - 1;
            if (mouse_y >= (int)screen_height) mouse_y = (int)screen_height - 1;
            const bool left = (buttons & 1) != 0;
            if (left && !previous_left) mouse_click();
            previous_left = left;
        }
        const uint8_t key = (uint8_t)call(12);
        if (key) handle_key(key);
        if (dirty) render();
        asm volatile("pause");
    }
}
