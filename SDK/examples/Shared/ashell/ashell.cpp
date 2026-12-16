#include <stdint.h>
#include <stddef.h>

#include "platform.hpp"

// A-Shell is deliberately only a desktop shell. Applications are independent
// A2EX processes installed using /src/NAME/NAME.a2ex.
static constexpr uint32_t COLOR_DESKTOP = 0x008080;
static constexpr uint32_t COLOR_TASKBAR = 0xC0C0C0;
static constexpr uint32_t COLOR_FACE = 0xC0C0C0;
static constexpr uint32_t COLOR_WHITE = 0xFFFFFF;
static constexpr uint32_t COLOR_BLACK = 0x000000;
static constexpr uint32_t COLOR_NAVY = 0x000080;
static constexpr uint32_t COLOR_SELECT = 0x0A246A;
static constexpr uint32_t COLOR_SHADOW = 0x404040;

static constexpr uint32_t TASKBAR_HEIGHT = 38;
static constexpr uint32_t START_BUTTON_X = 5;
static constexpr uint32_t START_BUTTON_WIDTH = 86;
static constexpr uint32_t START_BUTTON_HEIGHT = 28;
static constexpr uint32_t MENU_WIDTH = 330;
static constexpr uint32_t MENU_MAX_HEIGHT = 440;
static constexpr unsigned MAX_APPS = 128;
static constexpr unsigned APP_NAME_CAPACITY = 52;
static constexpr unsigned ROOT_LIST_CAPACITY = 4096;
static constexpr unsigned DIRECTORY_LIST_CAPACITY = 4096;
static constexpr unsigned DRAW_COMMAND_CAPACITY = 1024;

static uint32_t screen_width = 1024;
static uint32_t screen_height = 768;
static int mouse_x = 200;
static int mouse_y = 160;
static uint8_t mouse_buttons = 0;
static bool previous_left = false;
static bool start_open = false;
static bool dirty = true;
static bool cursor_dirty = false;
static int selected_app = 0;
static int scroll_offset = 0;

static char app_names[MAX_APPS][APP_NAME_CAPACITY];
static unsigned app_count = 0;
static char root_listing[ROOT_LIST_CAPACITY];
static char directory_listing[DIRECTORY_LIST_CAPACITY];
static char app_directory[256];
static char expected_filename[APP_NAME_CAPACITY + 8];
static char launch_output[256];
static char launch_status[96];

struct DrawCommand
{
    uint32_t type;
    uint32_t x, y, width, height, color;
    char text[96];
};

// Keep these layouts identical to HYPER's ProcessInfo and WindowConfig ABI.
struct ProcessInfo
{
    uint64_t pid;
    uint32_t state;
    char name[24];
    uint32_t reserved;
};

struct WindowConfig
{
    uint32_t x, y, width, height;
    uint32_t frame_x, frame_y, frame_width, frame_height;
    uint32_t z, visible;
    char title[24];
};

static unsigned window_placement = 0;
static DrawCommand draw_commands[DRAW_COMMAND_CAPACITY];
static unsigned draw_command_count = 0;

static unsigned string_length(const char* value)
{
    unsigned length = 0;
    if (value) while (value[length]) ++length;
    return length;
}

static void string_copy(char* destination, unsigned capacity, const char* source)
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

static bool string_equal(const char* a, const char* b)
{
    if (!a || !b) return false;
    unsigned i = 0;
    while (a[i] && b[i])
    {
        if (a[i] != b[i]) return false;
        ++i;
    }
    return a[i] == 0 && b[i] == 0;
}

static void flush_draw_commands()
{
    if (!draw_command_count) return;
    a2_call(18, (uint64_t)draw_commands, draw_command_count);
    draw_command_count = 0;
}

static DrawCommand& next_draw_command()
{
    if (draw_command_count == DRAW_COMMAND_CAPACITY)
        flush_draw_commands();

    DrawCommand& command = draw_commands[draw_command_count++];
    command.type = 0;
    command.x = command.y = 0;
    command.width = command.height = 0;
    command.color = 0;
    command.text[0] = 0;
    return command;
}

static void rect(int x, int y, int width, int height, uint32_t color)
{
    if (width <= 0 || height <= 0) return;
    DrawCommand& command = next_draw_command();
    command.type = 1;
    command.x = (uint32_t)x;
    command.y = (uint32_t)y;
    command.width = (uint32_t)width;
    command.height = (uint32_t)height;
    command.color = color;
}

static void draw_text(const char* value, int x, int y, uint32_t color = COLOR_BLACK)
{
    if (!value) return;
    DrawCommand& command = next_draw_command();
    command.type = 2;
    command.x = (uint32_t)x;
    command.y = (uint32_t)y;
    command.color = color;

    unsigned i = 0;
    while (value[i] && i + 1 < sizeof(command.text))
    {
        command.text[i] = value[i];
        ++i;
    }
    command.text[i] = 0;
}

static void bevel(int x, int y, int width, int height, bool raised)
{
    const uint32_t top = raised ? COLOR_WHITE : COLOR_SHADOW;
    const uint32_t bottom = raised ? COLOR_SHADOW : COLOR_WHITE;
    rect(x, y, width, 2, top);
    rect(x, y, 2, height, top);
    rect(x, y + height - 2, width, 2, bottom);
    rect(x + width - 2, y, 2, height, bottom);
}

static void draw_button(int x, int y, int width, int height,
                        const char* label, bool pressed)
{
    rect(x, y, width, height, COLOR_FACE);
    bevel(x, y, width, height, !pressed);
    draw_text(label, x + 9, y + (height - 14) / 2, COLOR_BLACK);
}

static bool valid_app_name(const char* name)
{
    if (!name || !*name) return false;
    unsigned length = 0;
    while (name[length])
    {
        const char c = name[length];
        const bool valid =
            (c >= 'a' && c <= 'z') ||
            (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') ||
            c == '_' || c == '-';
        if (!valid) return false;
        if (++length > 50) return false;
    }
    return true;
}

static bool directory_contains_app(const char* app_name)
{
    string_copy(app_directory, sizeof(app_directory), "/src/");
    unsigned length = string_length(app_directory);
    for (unsigned i = 0; app_name[i] && length + 1 < sizeof(app_directory); ++i)
        app_directory[length++] = app_name[i];
    app_directory[length] = 0;

    string_copy(expected_filename, sizeof(expected_filename), app_name);
    length = string_length(expected_filename);
    const char suffix[] = ".a2ex";
    for (unsigned i = 0; i < sizeof(suffix); ++i)
        expected_filename[length + i] = suffix[i];

    for (unsigned i = 0; i < sizeof(directory_listing); ++i)
        directory_listing[i] = 0;

    const uint64_t result = a2_call(
        15,
        (uint64_t)app_directory,
        (uint64_t)directory_listing,
        sizeof(directory_listing)
    );
    if (static_cast<int64_t>(result) < 0) return false;

    const char* cursor = directory_listing;
    while (*cursor)
    {
        char entry[APP_NAME_CAPACITY + 8];
        unsigned n = 0;
        while (*cursor && *cursor != '\n')
        {
            if (n + 1 < sizeof(entry)) entry[n++] = *cursor;
            ++cursor;
        }
        if (*cursor == '\n') ++cursor;
        entry[n] = 0;
        if (string_equal(entry, expected_filename)) return true;
    }
    return false;
}

// Enumerate /src/<program>/<program>.a2ex. Directory names are never treated
// as executable by themselves: the matching A2EX file must actually exist.
static void refresh_apps()
{
    app_count = 0;
    selected_app = 0;
    scroll_offset = 0;
    for (unsigned i = 0; i < MAX_APPS; ++i) app_names[i][0] = 0;

    // The Start menu is populated exclusively from installed A2EX packages.
    // No application is pinned: even system apps must exist under /src.
    launch_status[0] = 0;
    for (unsigned i = 0; i < sizeof(root_listing); ++i) root_listing[i] = 0;

    const uint64_t result = a2_call(
        15,
        (uint64_t)"/src",
        (uint64_t)root_listing,
        sizeof(root_listing)
    );
    if (static_cast<int64_t>(result) < 0) return;

    const char* cursor = root_listing;
    while (*cursor && app_count < MAX_APPS)
    {
        char entry[APP_NAME_CAPACITY + 2];
        unsigned n = 0;
        while (*cursor && *cursor != '\n')
        {
            if (n + 1 < sizeof(entry)) entry[n++] = *cursor;
            ++cursor;
        }
        if (*cursor == '\n') ++cursor;
        entry[n] = 0;

        const unsigned entry_length = string_length(entry);
        if (entry_length < 2 || entry[entry_length - 1] != '/') continue;
        entry[entry_length - 1] = 0;
        if (!valid_app_name(entry)) continue;
        if (string_equal(entry, "terminal")) continue;
        if (!directory_contains_app(entry)) continue;

        string_copy(app_names[app_count], APP_NAME_CAPACITY, entry);
        ++app_count;
    }
}

static int menu_height()
{
    int available = (int)screen_height - (int)TASKBAR_HEIGHT - 16;
    if (available > (int)MENU_MAX_HEIGHT) available = (int)MENU_MAX_HEIGHT;
    if (available < 180) available = 180;
    return available;
}

static int menu_top()
{
    return (int)screen_height - (int)TASKBAR_HEIGHT - menu_height();
}

static int visible_app_rows()
{
    int rows = (menu_height() - 96) / 30;
    return rows > 0 ? rows : 1;
}

static void keep_selection_visible()
{
    if (selected_app < 0) selected_app = 0;
    if (app_count && (unsigned)selected_app >= app_count)
        selected_app = (int)app_count - 1;
    if (!app_count) selected_app = 0;

    const int rows = visible_app_rows();
    if (selected_app < scroll_offset) scroll_offset = selected_app;
    if (selected_app >= scroll_offset + rows)
        scroll_offset = selected_app - rows + 1;
    if (scroll_offset < 0) scroll_offset = 0;
}

static bool process_was_running(
    uint64_t pid,
    const ProcessInfo* processes,
    uint64_t count
)
{
    for (uint64_t i = 0; i < count; ++i)
        if (processes[i].pid == pid) return true;
    return false;
}

static bool configure_launched_window(const char* app_name,
                                       const ProcessInfo* before,
                                       uint64_t before_count)
{
    ProcessInfo after[16] = {};
    const uint64_t after_count = a2_call(
        20, (uint64_t)after, 16
    );

    uint64_t new_pid = 0;
    for (uint64_t i = 0; i < after_count && i < 16; ++i)
    {
        if (after[i].pid &&
            !process_was_running(after[i].pid, before, before_count))
        {
            new_pid = after[i].pid;
            break;
        }
    }

    if (!new_pid) return false;

    // Leave room for the compositor's title bar and borders. The client
    // surface is deliberately smaller than the physical display.
    uint32_t client_width = screen_width > 760 ? 720 : screen_width - 60;
    uint32_t client_height = screen_height > 600 ? 460 : screen_height - 120;
    if (client_width < 480) client_width = 480;
    if (client_height < 300) client_height = 300;

    const uint32_t frame_width = client_width + 6;
    const uint32_t frame_height = client_height + 28;
    const uint32_t cascade = (window_placement++ % 8) * 28;

    uint32_t frame_x = screen_width > frame_width
        ? (screen_width - frame_width) / 2 + cascade : 0;
    uint32_t frame_y = screen_height > frame_height
        ? (screen_height - frame_height) / 2 + cascade : 0;

    if (frame_x + frame_width > screen_width)
        frame_x = screen_width - frame_width;
    if (frame_y + frame_height > screen_height)
        frame_y = screen_height - frame_height;

    WindowConfig config{};
    config.x = frame_x + 3;
    config.y = frame_y + 25;
    config.width = client_width;
    config.height = client_height;
    config.frame_x = frame_x;
    config.frame_y = frame_y;
    config.frame_width = frame_width;
    config.frame_height = frame_height;
    config.z = 0;
    config.visible = 1;

    const char* title = string_equal(app_name, "terminal")
        ? "Terminal" : app_name;
    unsigned i = 0;
    while (title[i] && i + 1 < sizeof(config.title))
    {
        config.title[i] = title[i];
        ++i;
    }
    config.title[i] = 0;

    // Syscall 32 is restricted to the registered desktop process. It
    // allocates/resizes the new process's private surface and assigns its
    // window frame. Syscall 35 transfers keyboard focus to that process.
    if (a2_call(32, new_pid, (uint64_t)&config) != 0)
        return false;

    return a2_call(35, new_pid) == 0;
}

static void launch_selected_app()
{
    if (selected_app < 0 || (unsigned)selected_app >= app_count) return;

    ProcessInfo before[16] = {};
    const uint64_t before_count = a2_call(
        20, (uint64_t)before, 16
    );

    launch_output[0] = 0;
    launch_output[sizeof(launch_output) - 1] = 0;

    // Syscall 17 resolves /src/NAME/NAME.a2ex, validates the A2EX package,
    // and creates the process. Keep its captured diagnostics instead of
    // silently closing the menu when the package is missing or invalid.
    const uint64_t output_length = a2_call(
        17,
        (uint64_t)app_names[selected_app],
        (uint64_t)launch_output,
        sizeof(launch_output)
    );
    (void)output_length;
    launch_output[sizeof(launch_output) - 1] = 0;

    if (!configure_launched_window(
            app_names[selected_app], before, before_count))
    {
        if (launch_output[0])
            string_copy(launch_status, sizeof(launch_status), launch_output);
        else
            string_copy(launch_status, sizeof(launch_status),
                        "Launch failed: no process/window was created.");
        start_open = true;
        dirty = true;
        return;
    }

    launch_status[0] = 0;
    start_open = false;
    dirty = true;
}

static void draw_desktop()
{
    rect(0, 0, (int)screen_width, (int)screen_height, COLOR_DESKTOP);
}

static void draw_taskbar()
{
    const int y = (int)screen_height - (int)TASKBAR_HEIGHT;
    rect(0, y, (int)screen_width, (int)TASKBAR_HEIGHT, COLOR_TASKBAR);
    bevel(0, y, (int)screen_width, (int)TASKBAR_HEIGHT, true);

    draw_button(
        START_BUTTON_X,
        y + 5,
        START_BUTTON_WIDTH,
        START_BUTTON_HEIGHT,
        "START",
        start_open
    );

    const int tray_width = 92;
    const int tray_x = (int)screen_width - tray_width - 8;
    rect(tray_x, y + 6, tray_width, 25, COLOR_TASKBAR);
    bevel(tray_x, y + 6, tray_width, 25, false);
    draw_text("HYPER", tray_x + 25, y + 12, COLOR_BLACK);
}

static void draw_start_menu()
{
    if (!start_open) return;

    keep_selection_visible();
    const int top = menu_top();
    const int height = menu_height();
    const int width = (int)MENU_WIDTH;
    const int x = 4;

    rect(x, top, width, height, COLOR_FACE);
    bevel(x, top, width, height, true);

    rect(x + 5, top + 5, 48, height - 10, COLOR_NAVY);
    draw_text("A", x + 22, top + 22, COLOR_WHITE);
    draw_text("T", x + 22, top + 44, COLOR_WHITE);
    draw_text("L", x + 22, top + 66, COLOR_WHITE);
    draw_text("2", x + 22, top + 88, COLOR_WHITE);
    draw_text("S", x + 22, top + 110, COLOR_WHITE);
    draw_text("HYPER", x + 10, top + height - 35, COLOR_WHITE);

    draw_text("APPLICATIONS", x + 66, top + 15, COLOR_BLACK);
    draw_text("System + /src apps", x + 66, top + 34, COLOR_SHADOW);
    rect(x + 62, top + 55, width - 70, 1, COLOR_SHADOW);

    const int rows = visible_app_rows();
    const int row_top = top + 64;
    if (!app_count)
    {
        draw_text("No applications found.", x + 76, row_top + 8, COLOR_BLACK);
        draw_text("Expected NAME/NAME.a2ex", x + 76, row_top + 30, COLOR_SHADOW);
    }
    else
    {
        for (int row = 0; row < rows; ++row)
        {
            const unsigned index = (unsigned)(scroll_offset + row);
            if (index >= app_count) break;
            const int item_y = row_top + row * 30;
            const bool selected = (int)index == selected_app;
            if (selected)
                rect(x + 64, item_y, width - 74, 27, COLOR_SELECT);

            rect(x + 73, item_y + 6, 14, 14, COLOR_WHITE);
            bevel(x + 73, item_y + 6, 14, 14, true);
            draw_text(".A", x + 75, item_y + 8, COLOR_NAVY);
            draw_text(
                string_equal(app_names[index], "terminal") ? "Terminal" : app_names[index],
                x + 96, item_y + 8,
                selected ? COLOR_WHITE : COLOR_BLACK
            );
        }
    }

    if (launch_status[0])
        draw_text(launch_status, x + 72, top + height - 46, COLOR_BLACK);

    rect(x + 62, top + height - 28, width - 70, 1, COLOR_SHADOW);
    draw_text("UP/DOWN scroll   ENTER launch", x + 72, top + height - 20, COLOR_SHADOW);
}

static void draw_cursor()
{
    a2_call(22, (uint32_t)mouse_x, (uint32_t)mouse_y, 1, 1);
}

static void render()
{
    draw_desktop();
    draw_taskbar();
    draw_start_menu();
    draw_cursor();
    flush_draw_commands();
    a2_call(16);
    dirty = false;
    cursor_dirty = false;
}

static void render_cursor_update()
{
    draw_cursor();
    a2_call(16);
    cursor_dirty = false;
}

static void open_start_menu()
{
    if (!start_open)
    {
        refresh_apps();
        start_open = true;
    }
    else
    {
        start_open = false;
    }
    dirty = true;
}

static void mouse_down()
{
    const int taskbar_y = (int)screen_height - (int)TASKBAR_HEIGHT;
    if (mouse_y >= taskbar_y &&
        mouse_x >= (int)START_BUTTON_X &&
        mouse_x < (int)(START_BUTTON_X + START_BUTTON_WIDTH))
    {
        open_start_menu();
        return;
    }

    if (!start_open) return;

    const int top = menu_top();
    const int x = 4;
    const int row_top = top + 64;
    const int rows = visible_app_rows();
    const int menu_right = x + (int)MENU_WIDTH;

    if (mouse_x >= x + 64 && mouse_x < menu_right - 6 &&
        mouse_y >= row_top && mouse_y < row_top + rows * 30)
    {
        const int row = (mouse_y - row_top) / 30;
        const int index = scroll_offset + row;
        if (index >= 0 && (unsigned)index < app_count)
        {
            selected_app = index;
            launch_selected_app();
            return;
        }
    }

    start_open = false;
    dirty = true;
}

static void handle_key(uint8_t key)
{
    if (!key) return;

    if (key == 27)
    {
        if (start_open) start_open = false;
        dirty = true;
        return;
    }

    if (!start_open) return;

    if (key == 0x80)
    {
        if (selected_app > 0) --selected_app;
        keep_selection_visible();
        dirty = true;
    }
    else if (key == 0x81)
    {
        if ((unsigned)(selected_app + 1) < app_count) ++selected_app;
        keep_selection_visible();
        dirty = true;
    }
    else if (key == 13 || key == 10)
    {
        launch_selected_app();
    }
    else if (key == 'r' || key == 'R')
    {
        refresh_apps();
        dirty = true;
    }
}

static void mouse_move(int dx, int dy)
{
    mouse_x += dx;
    mouse_y += dy;
    if (mouse_x < 0) mouse_x = 0;
    if (mouse_y < 0) mouse_y = 0;
    if (mouse_x >= (int)screen_width) mouse_x = (int)screen_width - 1;
    if (mouse_y >= (int)screen_height) mouse_y = (int)screen_height - 1;

    if (start_open) dirty = true;
    else cursor_dirty = true;
}

extern "C" [[noreturn]] void _start()
{
    // Register A-Shell as the kernel compositor/desktop owner before any
    // graphical surface is allocated or any other app can be launched.
    a2_call(31);
    screen_width = (uint32_t)a2_call(13);
    screen_height = (uint32_t)a2_call(14);
    if (screen_width < 640) screen_width = 640;
    if (screen_height < 480) screen_height = 480;

    mouse_x = (int)screen_width / 2;
    mouse_y = (int)screen_height / 2;
    refresh_apps();

    for (;;)
    {
        const uint64_t mouse = a2_call(11);
        if (mouse & 1)
        {
            const int dx = (int16_t)((mouse >> 16) & 0xFFFF);
            const int dy = (int16_t)((mouse >> 32) & 0xFFFF);
            mouse_buttons = (uint8_t)((mouse >> 8) & 0xFF);
            mouse_move(dx, dy);

            const bool left = (mouse_buttons & 1) != 0;
            if (left && !previous_left) mouse_down();
            previous_left = left;
        }

        // A-Shell remains the physical keyboard poller. Syscall 12 routes
        // keys to the focused application and returns zero when it has done so.
        // Stopping this poll while a terminal exists would deadlock input:
        // the terminal reads its private queue, which only this poller fills.
        const uint8_t key = (uint8_t)a2_call(12);
        if (key) handle_key(key);

        if (dirty) render();
        else if (cursor_dirty) render_cursor_update();

        asm volatile("pause");
    }
}
