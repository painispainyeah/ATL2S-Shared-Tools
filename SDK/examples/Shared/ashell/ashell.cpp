#include <stdint.h>
#include <stddef.h>
#include "platform.hpp"

static constexpr uint32_t DESKTOP = 0x008080;
static constexpr uint32_t TASKBAR = 0xC0C0C0;
static constexpr uint32_t FACE = 0xC0C0C0;
static constexpr uint32_t WHITE = 0xFFFFFF;
static constexpr uint32_t BLACK = 0x000000;
static constexpr uint32_t NAVY = 0x000080;
static constexpr uint32_t ACTIVE = 0x0A246A;
static constexpr uint32_t INACTIVE = 0x808080;
static constexpr uint32_t SHADOW = 0x404040;
static constexpr uint32_t HILITE = 0xFFFFFF;
static constexpr uint32_t SELECT = 0x000080;
static constexpr uint32_t SELECT_TEXT = 0xFFFFFF;

static uint32_t screen_width = 1024;
static uint32_t screen_height = 768;
static int mouse_x = 200;
static int mouse_y = 160;
static uint8_t mouse_buttons = 0;
static bool previous_left = false;
static bool start_open = false;
static bool dirty = true;
static bool cursor_dirty = false;
static uint64_t desktop_pid = 0;

static constexpr unsigned MAX_APPS = 32;
static constexpr unsigned MAX_WINDOWS = 15;
static constexpr unsigned MAX_PROCESSES = 16;
static constexpr unsigned DRAW_CAPACITY = 2048;
static constexpr unsigned MENU_ROW_HEIGHT = 25;

struct DrawCommand
{
    uint32_t type;
    uint32_t x, y, width, height, color;
    char text[96];
};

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

struct App
{
    char name[32];
};

struct AppWindow
{
    uint64_t pid;
    char title[24];
    int x, y, width, height;
    uint32_t z;
    bool open;
    bool minimized;
    bool maximized;
    int restore_x, restore_y, restore_width, restore_height;
};

static DrawCommand draw_commands[DRAW_CAPACITY];
static unsigned draw_count = 0;
static App apps[MAX_APPS];
static unsigned app_count = 0;
static AppWindow windows[MAX_WINDOWS];
static unsigned window_count = 0;
static ProcessInfo process_snapshot[MAX_PROCESSES];
static char directory_buffer[4096];
static char probe_path[128];
static uint8_t probe_data[8];
static char launch_output[512];
static uint32_t z_counter = 1;
static int active_window = -1;
static int selected_app = 0;
static int menu_scroll = 0;
static int drag_window = -1;
static bool resizing = false;
static int drag_dx = 0;
static int drag_dy = 0;

static unsigned length(const char* value)
{
    unsigned n = 0;
    while (value && value[n]) ++n;
    return n;
}

static void copy_text(char* destination, unsigned capacity, const char* source)
{
    if (!capacity) return;
    unsigned i = 0;
    while (source && source[i] && i + 1 < capacity)
    {
        destination[i] = source[i];
        ++i;
    }
    destination[i] = 0;
}

static bool equal_text(const char* a, const char* b)
{
    unsigned i = 0;
    while (a && b && a[i] && b[i])
    {
        char ca = a[i], cb = b[i];
        if (ca >= 'a' && ca <= 'z') ca -= 32;
        if (cb >= 'a' && cb <= 'z') cb -= 32;
        if (ca != cb) return false;
        ++i;
    }
    return a && b && a[i] == 0 && b[i] == 0;
}

static void flush_draw()
{
    if (!draw_count) return;
    a2_call(18, (uint64_t)draw_commands, draw_count);
    draw_count = 0;
}

static DrawCommand& next_draw()
{
    if (draw_count == DRAW_CAPACITY) flush_draw();
    DrawCommand& command = draw_commands[draw_count++];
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
    DrawCommand& command = next_draw();
    command.type = 1;
    command.x = (uint32_t)x;
    command.y = (uint32_t)y;
    command.width = (uint32_t)width;
    command.height = (uint32_t)height;
    command.color = color;
}

static void text(const char* value, int x, int y, uint32_t color = BLACK)
{
    if (!value) return;
    DrawCommand& command = next_draw();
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
    const uint32_t top = raised ? HILITE : SHADOW;
    const uint32_t bottom = raised ? SHADOW : HILITE;
    rect(x, y, width, 2, top);
    rect(x, y, 2, height, top);
    rect(x, y + height - 2, width, 2, bottom);
    rect(x + width - 2, y, 2, height, bottom);
}

static void button(int x, int y, int width, int height,
                   const char* label, bool pressed = false)
{
    rect(x, y, width, height, FACE);
    bevel(x, y, width, height, !pressed);
    text(label, x + 7, y + (height - 14) / 2, BLACK);
}

static int snapshot_processes()
{
    return (int)a2_call(20, (uint64_t)process_snapshot, MAX_PROCESSES);
}

static bool process_exists(uint64_t pid)
{
    const int count = snapshot_processes();
    for (int i = 0; i < count; ++i)
        if (process_snapshot[i].pid == pid) return true;
    return false;
}

static int find_window(uint64_t pid)
{
    for (unsigned i = 0; i < window_count; ++i)
        if (windows[i].open && windows[i].pid == pid)
            return (int)i;
    return -1;
}

static void set_focus(uint64_t pid)
{
    if (!pid) pid = desktop_pid;
    a2_call(27, pid);
}

static void bring_front(int index)
{
    if (index < 0 || index >= (int)window_count) return;
    windows[index].z = ++z_counter;
    windows[index].minimized = false;
    active_window = index;
    set_focus(windows[index].pid);
    dirty = true;
}

static void refresh_apps()
{
    app_count = 0;
    for (unsigned i = 0; i < sizeof(directory_buffer); ++i)
        directory_buffer[i] = 0;

    const int64_t bytes = (int64_t)a2_call(
        15, (uint64_t)"/src", (uint64_t)directory_buffer,
        sizeof(directory_buffer));

    if (bytes < 0) return;

    unsigned cursor = 0;
    while (cursor < (unsigned)bytes && app_count < MAX_APPS)
    {
        char name[32];
        unsigned n = 0;
        while (cursor < (unsigned)bytes &&
               directory_buffer[cursor] != '\n' &&
               n + 1 < sizeof(name))
            name[n++] = directory_buffer[cursor++];

        while (cursor < (unsigned)bytes &&
               directory_buffer[cursor] != '\n')
            ++cursor;
        if (cursor < (unsigned)bytes) ++cursor;
        name[n] = 0;

        if (n && name[n - 1] == '/') name[--n] = 0;
        if (!n || equal_text(name, ".") || equal_text(name, ".."))
            continue;

        copy_text(probe_path, sizeof(probe_path), "/src/");
        unsigned at = length(probe_path);
        for (unsigned i = 0; name[i] && at + 1 < sizeof(probe_path); ++i)
            probe_path[at++] = name[i];
        probe_path[at] = 0;
        const unsigned base = at;
        const char suffix[] = "/";
        for (unsigned i = 0; suffix[i] && at + 1 < sizeof(probe_path); ++i)
            probe_path[at++] = suffix[i];
        for (unsigned i = 0; name[i] && at + 1 < sizeof(probe_path); ++i)
            probe_path[at++] = name[i];
        const char extension[] = ".a2ex";
        for (unsigned i = 0; extension[i] && at + 1 < sizeof(probe_path); ++i)
            probe_path[at++] = extension[i];
        probe_path[at] = 0;
        (void)base;

        const uint64_t probe = a2_call(
            3, (uint64_t)probe_path, (uint64_t)probe_data,
            sizeof(probe_data));
        if ((int64_t)probe > 0)
            copy_text(apps[app_count++].name,
                      sizeof(apps[0].name), name);
    }

    if (selected_app >= (int)app_count)
        selected_app = app_count ? (int)app_count - 1 : 0;
    if (selected_app < 0) selected_app = 0;
    if (menu_scroll > selected_app) menu_scroll = selected_app;
}

static void configure_window(AppWindow& window)
{
    if (!window.open || window.width < 80 || window.height < 60) return;
    WindowConfig config{};
    config.x = (uint32_t)(window.x + 4);
    config.y = (uint32_t)(window.y + 28);
    config.width = (uint32_t)(window.width - 8);
    config.height = (uint32_t)(window.height - 32);
    config.frame_x = (uint32_t)window.x;
    config.frame_y = (uint32_t)window.y;
    config.frame_width = (uint32_t)window.width;
    config.frame_height = (uint32_t)window.height;
    config.z = window.z;
    config.visible = window.minimized ? 0u : 1u;
    copy_text(config.title, sizeof(config.title), window.title);
    a2_call(23, window.pid, (uint64_t)&config);
}

static void sync_windows()
{
    const int count = snapshot_processes();
    bool changed = false;

    for (unsigned i = 0; i < window_count; ++i)
    {
        if (windows[i].open)
        {
            bool found = false;
            for (int p = 0; p < count; ++p)
                if (process_snapshot[p].pid == windows[i].pid)
                    found = true;
            if (!found)
            {
                windows[i].open = false;
                changed = true;
                if (active_window == (int)i) active_window = -1;
            }
        }
    }

    if (changed)
    {
        for (int i = (int)window_count - 1; i >= 0; --i)
            if (!windows[i].open)
            {
                for (unsigned j = (unsigned)i; j + 1 < window_count; ++j)
                    windows[j] = windows[j + 1];
                --window_count;
                if (active_window > i) --active_window;
            }
        if (active_window >= (int)window_count)
            active_window = window_count ? (int)window_count - 1 : -1;
        if (active_window >= 0) set_focus(windows[active_window].pid);
        else set_focus(desktop_pid);
        dirty = true;
    }
}

static void add_window(uint64_t pid, const char* title)
{
    if (!pid || pid == desktop_pid || find_window(pid) >= 0 ||
        window_count >= MAX_WINDOWS)
        return;

    AppWindow& window = windows[window_count];
    window = {};
    window.pid = pid;
    copy_text(window.title, sizeof(window.title), title);
    window.width = (int)screen_width - 80;
    window.height = (int)screen_height - 100;
    if (window.width > 760) window.width = 760;
    if (window.height > 520) window.height = 520;
    if (window.width < 300) window.width = (int)screen_width - 20;
    if (window.height < 180) window.height = (int)screen_height - 50;
    const int cascade = (int)(window_count % 8) * 26;
    window.x = 50 + cascade;
    window.y = 38 + cascade;
    if (window.x + window.width > (int)screen_width)
        window.x = (int)screen_width - window.width - 4;
    if (window.y + window.height > (int)screen_height - 34)
        window.y = (int)screen_height - 34 - window.height;
    window.restore_x = window.x;
    window.restore_y = window.y;
    window.restore_width = window.width;
    window.restore_height = window.height;
    window.open = true;
    window.z = ++z_counter;
    active_window = (int)window_count;
    ++window_count;
    set_focus(pid);
    dirty = true;
}

static void launch_app(const char* name)
{
    if (!name || !*name) return;

    const int before_count = snapshot_processes();
    uint64_t before[MAX_PROCESSES];
    for (int i = 0; i < before_count; ++i)
        before[i] = process_snapshot[i].pid;

    copy_text(launch_output, sizeof(launch_output), "");
    a2_call(17, (uint64_t)name, (uint64_t)launch_output,
            sizeof(launch_output));

    const int after_count = snapshot_processes();
    for (int i = 0; i < after_count; ++i)
    {
        bool existed = false;
        for (int j = 0; j < before_count; ++j)
            if (process_snapshot[i].pid == before[j]) existed = true;
        if (!existed && process_snapshot[i].pid != desktop_pid)
            add_window(process_snapshot[i].pid, name);
    }
    start_open = false;
    dirty = true;
}

static void draw_taskbar()
{
    const int y = (int)screen_height - 34;
    rect(0, y, (int)screen_width, 34, TASKBAR);
    bevel(0, y, (int)screen_width, 34, true);
    button(4, y + 3, 72, 27, "START", start_open);

    int x = 82;
    for (unsigned i = 0; i < window_count; ++i)
    {
        if (!windows[i].open) continue;
        char label[20];
        unsigned n = 0;
        while (windows[i].title[n] && n < 13)
        {
            label[n] = windows[i].title[n];
            ++n;
        }
        label[n] = 0;
        button(x, y + 3, 136, 27, label,
               (int)i == active_window && !windows[i].minimized);
        x += 140;
        if (x + 140 > (int)screen_width - 92) break;
    }

    rect((int)screen_width - 86, y + 5, 80, 23, FACE);
    bevel((int)screen_width - 86, y + 5, 80, 23, false);
    text("ATL2S", (int)screen_width - 66, y + 10, BLACK);
}

static void draw_start_menu()
{
    if (!start_open) return;

    const int menu_width = 292;
    int menu_height = (int)screen_height - 70;
    if (menu_height > 410) menu_height = 410;
    if (menu_height < 170) menu_height = 170;
    const int x = 4;
    const int y = (int)screen_height - 34 - menu_height;

    rect(x, y, menu_width, menu_height, FACE);
    bevel(x, y, menu_width, menu_height, true);
    rect(x + 4, y + 4, 38, menu_height - 8, NAVY);
    text("ATL2S", x + 10, y + menu_height - 48, WHITE);
    text("PROGRAMS", x + 54, y + 12, BLACK);
    rect(x + 52, y + 31, menu_width - 60, 1, INACTIVE);

    const int rows = (menu_height - 72) / (int)MENU_ROW_HEIGHT;
    for (int row = 0; row < rows; ++row)
    {
        const int index = menu_scroll + row;
        if (index >= (int)app_count) break;
        const int item_y = y + 38 + row * (int)MENU_ROW_HEIGHT;
        const bool selected = index == selected_app;
        if (selected) rect(x + 50, item_y, menu_width - 58, 23, SELECT);
        rect(x + 58, item_y + 4, 15, 14, selected ? WHITE : NAVY);
        bevel(x + 58, item_y + 4, 15, 14, true);
        text(apps[index].name, x + 82, item_y + 7,
             selected ? SELECT_TEXT : BLACK);
    }

    if (!app_count)
        text("NO APPLICATIONS FOUND", x + 58, y + 48, BLACK);

    button(x + 52, y + menu_height - 30, menu_width - 60, 24,
           "REFRESH APPLICATIONS");
}

static void render()
{
    a2_call(29, 0);
    rect(0, 0, (int)screen_width, (int)screen_height, DESKTOP);
    flush_draw();

    a2_call(29, 1);
    a2_call(30, 1);
    draw_taskbar();
    draw_start_menu();
    flush_draw();

    a2_call(29, 0);
    a2_call(22, (uint32_t)mouse_x, (uint32_t)mouse_y, 1, 1);
    a2_call(16);

    dirty = false;
    cursor_dirty = false;
}

static int top_window_at(int x, int y)
{
    int best = -1;
    uint32_t best_z = 0;
    for (unsigned i = 0; i < window_count; ++i)
    {
        const AppWindow& window = windows[i];
        if (!window.open || window.minimized) continue;
        if (x >= window.x && y >= window.y &&
            x < window.x + window.width &&
            y < window.y + window.height &&
            (best < 0 || window.z > best_z))
        {
            best = (int)i;
            best_z = window.z;
        }
    }
    return best;
}

static void close_window(int index)
{
    if (index < 0 || index >= (int)window_count) return;
    a2_call(21, windows[index].pid);
    windows[index].minimized = true;
    dirty = true;
}

static void mouse_down()
{
    const int taskbar_y = (int)screen_height - 34;
    if (mouse_y >= taskbar_y && mouse_x >= 4 && mouse_x < 76)
    {
        start_open = !start_open;
        if (start_open)
        {
            refresh_apps();
            set_focus(desktop_pid);
        }
        dirty = true;
        return;
    }

    if (start_open)
    {
        const int menu_width = 292;
        int menu_height = (int)screen_height - 70;
        if (menu_height > 410) menu_height = 410;
        if (menu_height < 170) menu_height = 170;
        const int menu_x = 4;
        const int menu_y = (int)screen_height - 34 - menu_height;
        const int rows = (menu_height - 72) / (int)MENU_ROW_HEIGHT;

        if (mouse_x >= menu_x + 52 && mouse_x < menu_x + menu_width - 6 &&
            mouse_y >= menu_y + 38 &&
            mouse_y < menu_y + 38 + rows * (int)MENU_ROW_HEIGHT)
        {
            const int row = (mouse_y - (menu_y + 38)) /
                            (int)MENU_ROW_HEIGHT;
            const int index = menu_scroll + row;
            if (index >= 0 && index < (int)app_count)
            {
                selected_app = index;
                launch_app(apps[index].name);
                return;
            }
        }

        if (mouse_x >= menu_x + 52 && mouse_x < menu_x + menu_width - 6 &&
            mouse_y >= menu_y + menu_height - 30)
        {
            refresh_apps();
            dirty = true;
            return;
        }

        start_open = false;
        dirty = true;
    }

    if (mouse_y >= taskbar_y && mouse_x >= 82)
    {
        int x = 82;
        for (unsigned i = 0; i < window_count; ++i)
        {
            if (!windows[i].open) continue;
            if (mouse_x >= x && mouse_x < x + 136)
            {
                if ((int)i == active_window && !windows[i].minimized)
                {
                    windows[i].minimized = true;
                    active_window = -1;
                    set_focus(desktop_pid);
                }
                else
                    bring_front((int)i);
                dirty = true;
                return;
            }
            x += 140;
        }
    }

    const int index = top_window_at(mouse_x, mouse_y);
    if (index < 0)
    {
        active_window = -1;
        set_focus(desktop_pid);
        dirty = true;
        return;
    }

    bring_front(index);
    AppWindow& window = windows[index];

    if (mouse_y < window.y + 26)
    {
        if (mouse_x >= window.x + window.width - 24)
        {
            close_window(index);
            return;
        }
        if (mouse_x >= window.x + window.width - 44)
        {
            if (window.maximized)
            {
                window.x = window.restore_x;
                window.y = window.restore_y;
                window.width = window.restore_width;
                window.height = window.restore_height;
                window.maximized = false;
            }
            else
            {
                window.restore_x = window.x;
                window.restore_y = window.y;
                window.restore_width = window.width;
                window.restore_height = window.height;
                window.x = 4;
                window.y = 4;
                window.width = (int)screen_width - 8;
                window.height = (int)screen_height - 42;
                window.maximized = true;
            }
            dirty = true;
            return;
        }
        if (mouse_x >= window.x + window.width - 64)
        {
            window.minimized = true;
            active_window = -1;
            set_focus(desktop_pid);
            dirty = true;
            return;
        }
        drag_window = index;
        resizing = false;
        drag_dx = mouse_x - window.x;
        drag_dy = mouse_y - window.y;
        return;
    }

    if (mouse_x >= window.x + window.width - 18 &&
        mouse_y >= window.y + window.height - 18)
    {
        drag_window = index;
        resizing = true;
        drag_dx = window.width - mouse_x;
        drag_dy = window.height - mouse_y;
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

    if (drag_window >= 0 && (mouse_buttons & 1))
    {
        AppWindow& window = windows[drag_window];
        if (resizing)
        {
            window.width = mouse_x - window.x + drag_dx;
            window.height = mouse_y - window.y + drag_dy;
            if (window.width < 300) window.width = 300;
            if (window.height < 180) window.height = 180;
            if (window.x + window.width > (int)screen_width)
                window.width = (int)screen_width - window.x;
            if (window.y + window.height > (int)screen_height - 34)
                window.height = (int)screen_height - 34 - window.y;
        }
        else
        {
            window.x = mouse_x - drag_dx;
            window.y = mouse_y - drag_dy;
            if (window.x < 0) window.x = 0;
            if (window.y < 0) window.y = 0;
            if (window.x + window.width > (int)screen_width)
                window.x = (int)screen_width - window.width;
            if (window.y + window.height > (int)screen_height - 34)
                window.y = (int)screen_height - 34 - window.height;
        }
        dirty = true;
    }
    else if (start_open)
        dirty = true;
    else
        cursor_dirty = true;
}

static void handle_key(uint8_t key)
{
    if (key == 27)
    {
        if (start_open)
        {
            start_open = false;
            dirty = true;
        }
        else if (active_window >= 0)
        {
            set_focus(windows[active_window].pid);
        }
        return;
    }

    if (!start_open) return;
    if (key == 'w' || key == 'W')
    {
        if (selected_app > 0) --selected_app;
        if (selected_app < menu_scroll) menu_scroll = selected_app;
        dirty = true;
    }
    else if (key == 's' || key == 'S')
    {
        if (selected_app + 1 < (int)app_count) ++selected_app;
        const int visible = ((int)screen_height - 70 > 410 ? 410 :
                             (int)screen_height - 70) - 72;
        const int rows = visible > 0 ? visible / (int)MENU_ROW_HEIGHT : 1;
        if (selected_app >= menu_scroll + rows)
            menu_scroll = selected_app - rows + 1;
        dirty = true;
    }
    else if (key == 13 && app_count)
    {
        launch_app(apps[selected_app].name);
    }
}

extern "C" [[noreturn]] void _start()
{
    screen_width = (uint32_t)a2_call(13);
    screen_height = (uint32_t)a2_call(14);
    if (screen_width < 640) screen_width = 640;
    if (screen_height < 480) screen_height = 480;

    desktop_pid = a2_call(26);
    mouse_x = (int)screen_width / 2;
    mouse_y = (int)screen_height / 2;
    refresh_apps();
    render();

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
            if (!left && previous_left)
            {
                drag_window = -1;
                resizing = false;
            }
            previous_left = left;
        }

        const uint8_t key = (uint8_t)a2_call(12);
        if (key) handle_key(key);

        sync_windows();

        if (dirty)
        {
            for (unsigned i = 0; i < window_count; ++i)
                configure_window(windows[i]);
            render();
        }
        else if (cursor_dirty)
        {
            a2_call(22, (uint32_t)mouse_x, (uint32_t)mouse_y, 1, 1);
            a2_call(16);
            cursor_dirty = false;
        }

        asm volatile("pause");
    }
}
