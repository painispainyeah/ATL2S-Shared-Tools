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
static constexpr uint32_t TEXT = 0x000000;
static constexpr uint32_t SELECT = 0x000080;
static constexpr uint32_t SELECT_TEXT = 0xFFFFFF;
static constexpr uint32_t WINDOW_BG = 0xFFFFFF;

static uint32_t sw = 1024, sh = 768;
static int mouse_x = 200, mouse_y = 160;
static uint8_t mouse_buttons = 0;
static bool previous_left = false;
static bool start_open = false;
static bool dirty = true;
static bool cursor_dirty = false;
static int selected_file = -1;
static char current_path[128] = "/";
static char file_listing[1800];
static char note_path[128] = "/NOTES.TXT";
static char note[700];
static unsigned note_len = 0;
static char terminal_line[256];
static unsigned terminal_len = 0;
static char terminal_output[1024] = "ATL2S native shell bridge ready. TYPE HELP.";

// Drawing commands are copied into a bounded frame buffer and sent to
// the kernel in one syscall. Text is copied too, so stack-backed labels remain
// valid until the batch is submitted.
struct DrawCommand
{
    uint32_t type;
    uint32_t x, y, width, height, color;
    char text[96];
};

static constexpr unsigned DRAW_COMMAND_CAPACITY = 2048;
static DrawCommand draw_commands[DRAW_COMMAND_CAPACITY];
static unsigned draw_command_count = 0;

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

static void rect(int x, int y, int w, int h, uint32_t color)
{
    if (w <= 0 || h <= 0) return;
    DrawCommand& command = next_draw_command();
    command.type = 1;
    command.x = (uint32_t)x;
    command.y = (uint32_t)y;
    command.width = (uint32_t)w;
    command.height = (uint32_t)h;
    command.color = color;
}

static void text(const char* s, int x, int y, uint32_t color = TEXT)
{
    if (!s) return;
    DrawCommand& command = next_draw_command();
    command.type = 2;
    command.x = (uint32_t)x;
    command.y = (uint32_t)y;
    command.color = color;
    unsigned i = 0;
    while (s[i] && i + 1 < sizeof(command.text))
    {
        command.text[i] = s[i];
        ++i;
    }
    command.text[i] = 0;
}
static unsigned slen(const char* s)
{
    unsigned n = 0;
    if (s) while (s[n]) ++n;
    return n;
}
static bool equal(const char* a, const char* b)
{
    unsigned i = 0;
    while (a[i] && b[i])
    {
        char ca = a[i], cb = b[i];
        if (ca >= 'a' && ca <= 'z') ca -= 32;
        if (cb >= 'a' && cb <= 'z') cb -= 32;
        if (ca != cb) return false;
        ++i;
    }
    return a[i] == 0 && b[i] == 0;
}
static void copy(char* dst, unsigned cap, const char* src)
{
    if (!cap) return;
    unsigned i = 0;
    while (src && src[i] && i + 1 < cap) { dst[i] = src[i]; ++i; }
    dst[i] = 0;
}
static void append(char* dst, unsigned cap, char c)
{
    unsigned n = slen(dst);
    if (n + 1 < cap) { dst[n] = c; dst[n + 1] = 0; }
}
static void bevel(int x, int y, int w, int h, bool raised)
{
    uint32_t top = raised ? HILITE : SHADOW;
    uint32_t bottom = raised ? SHADOW : HILITE;
    rect(x, y, w, 2, top);
    rect(x, y, 2, h, top);
    rect(x, y + h - 2, w, 2, bottom);
    rect(x + w - 2, y, 2, h, bottom);
}
static void button(int x, int y, int w, int h, const char* label, bool pressed = false)
{
    rect(x, y, w, h, FACE);
    bevel(x, y, w, h, !pressed);
    text(label, x + 7, y + (h - 14) / 2, BLACK);
}

enum WindowKind { W_EXPLORER = 0, W_NOTEPAD, W_TERMINAL, W_CONTROL, W_SETTINGS, W_ABOUT, W_COUNT };
struct Window { int x, y, w, h; bool open, minimized, maximized; };
static Window windows[W_COUNT] = {
    {110,70,590,420,false,false,false}, {160,95,540,390,false,false,false},
    {190,110,520,350,false,false,false}, {230,120,420,330,false,false,false},
    {210,100,500,410,false,false,false}, {250,140,390,260,false,false,false}
};
static int zorder[W_COUNT], zcount = 0, active = -1;
static int drag_window = -1, drag_dx = 0, drag_dy = 0;
static bool resizing = false;
static bool adjusting_sensitivity = false;

static uint32_t mouse_sensitivity = 200;
static bool mouse_acceleration = true;
static bool invert_mouse_y = false;
static bool swap_mouse_buttons = false;
static bool large_cursor = false;
static constexpr uint32_t SETTINGS_MAGIC = 0x4153484Cu;

static void save_settings()
{
    const uint32_t cfg[6] = { SETTINGS_MAGIC, mouse_sensitivity,
        mouse_acceleration ? 1u : 0u, invert_mouse_y ? 1u : 0u,
        swap_mouse_buttons ? 1u : 0u, large_cursor ? 1u : 0u };
    a2_call(4, (uint64_t)"/A-SHELL.CFG", (uint64_t)cfg, sizeof(cfg));
}

static void load_settings()
{
    uint32_t cfg[6] = {};
    const uint64_t got = a2_call(3, (uint64_t)"/A-SHELL.CFG",
        (uint64_t)cfg, sizeof(cfg));
    if (got == sizeof(cfg) && cfg[0] == SETTINGS_MAGIC &&
        cfg[1] >= 50 && cfg[1] <= 500 && cfg[2] <= 1 && cfg[3] <= 1 &&
        cfg[4] <= 1 && cfg[5] <= 1)
    {
        mouse_sensitivity = cfg[1];
        mouse_acceleration = cfg[2] != 0;
        invert_mouse_y = cfg[3] != 0;
        swap_mouse_buttons = cfg[4] != 0;
        large_cursor = cfg[5] != 0;
    }
}

static int scaled_mouse_delta(int delta, bool vertical)
{
    if (!delta) return 0;
    int value = delta * (int)mouse_sensitivity / 100;
    if (mouse_acceleration)
    {
        const int magnitude = delta < 0 ? -delta : delta;
        const int factor = magnitude >= 8 ? 190 : (magnitude >= 4 ? 145 : 110);
        value = value * factor / 100;
    }
    if (!value) value = delta > 0 ? 1 : -1;
    if (vertical && invert_mouse_y) value = -value;
    return value;
}
static const char* titles[W_COUNT] = {
    "MY COMPUTER", "NOTEPAD", "HYPER TERMINAL", "CONTROL PANEL", "SETTINGS", "ABOUT A-SHELL"
};

static void refresh_files()
{
    for (unsigned i = 0; i < sizeof(file_listing); ++i) file_listing[i] = 0;
    const uint64_t result = a2_call(15, (uint64_t)current_path,
                                 (uint64_t)file_listing, sizeof(file_listing));
    if (static_cast<int64_t>(result) < 0)
        copy(file_listing, sizeof(file_listing), "A2FS NOT MOUNTED OR DIRECTORY UNAVAILABLE.");
    selected_file = -1;
}
static void bring_front(int kind)
{
    for (int i = 0; i < zcount; ++i)
        if (zorder[i] == kind)
        {
            for (int j = i; j + 1 < zcount; ++j) zorder[j] = zorder[j + 1];
            --zcount; break;
        }
    if (zcount < W_COUNT) zorder[zcount++] = kind;
    active = kind;
}
static void open_window(int kind)
{
    if (kind < 0 || kind >= W_COUNT) return;
    windows[kind].open = true;
    windows[kind].minimized = false;
    if (kind == W_EXPLORER) refresh_files();
    bring_front(kind);
    start_open = false;
    dirty = true;
}
static void close_window(int kind)
{
    if (kind < 0 || kind >= W_COUNT) return;
    windows[kind].open = false;
    for (int i = 0; i < zcount; ++i)
        if (zorder[i] == kind)
        {
            for (int j = i; j + 1 < zcount; ++j) zorder[j] = zorder[j + 1];
            --zcount; break;
        }
    active = zcount ? zorder[zcount - 1] : -1;
    dirty = true;
}
static int top_window_at(int x, int y)
{
    for (int i = zcount - 1; i >= 0; --i)
    {
        int k = zorder[i]; Window& w = windows[k];
        if (w.open && !w.minimized && x >= w.x && y >= w.y &&
            x < w.x + w.w && y < w.y + w.h) return k;
    }
    return -1;
}
static void draw_icon(int x, int y, const char* label, int type)
{
    if (type == 0)
    {
        rect(x+5,y+3,34,24,FACE); bevel(x+5,y+3,34,24,true);
        rect(x+10,y+8,24,14,NAVY); rect(x+17,y+29,10,4,FACE);
        rect(x+12,y+33,20,3,INACTIVE);
    }
    else if (type == 1)
    {
        rect(x+6,y+8,32,25,0xFFFF80); bevel(x+6,y+8,32,25,true);
        rect(x+6,y+5,15,5,0xFFFF80);
    }
    else if (type == 3)
    {
        rect(x+5,y+5,34,28,BLACK); bevel(x+5,y+5,34,28,true);
        rect(x+9,y+10,5,2,0x80FF80); rect(x+16,y+10,17,2,WHITE);
        rect(x+9,y+17,22,2,0x80FF80); rect(x+9,y+24,15,2,WHITE);
    }
    else
    {
        rect(x+8,y+4,28,31,WHITE); bevel(x+8,y+4,28,31,true);
        rect(x+13,y+10,18,2,NAVY); rect(x+13,y+16,18,2,NAVY);
        rect(x+13,y+22,14,2,NAVY);
    }
    text(label,x-5,y+42,WHITE);
}
static void draw_desktop()
{
    rect(0,0,sw,sh,DESKTOP);
    draw_icon(12,12,"MY COMPUTER",0);
    draw_icon(12,88,"MY DOCUMENTS",1);
    draw_icon(12,164,"NOTEPAD",2);
    draw_icon(104,12,"TERMINAL",3);
}
static void draw_terminal_output(int x, int y, int max_lines)
{
    if (max_lines < 1) return;

    const unsigned wrap_width = 58;
    unsigned total_lines = 1;
    unsigned column = 0;
    for (unsigned i = 0; terminal_output[i]; ++i)
    {
        if (terminal_output[i] == '\n') { ++total_lines; column = 0; }
        else if (++column >= wrap_width) { ++total_lines; column = 0; }
    }

    const unsigned skip = total_lines > (unsigned)max_lines
        ? total_lines - (unsigned)max_lines : 0;
    unsigned logical_line = 0;
    unsigned shown = 0;
    char line[80];
    unsigned length = 0;
    column = 0;

    for (unsigned i = 0;; ++i)
    {
        const char c = terminal_output[i];
        const bool end = c == 0;
        if (c == '\n' || end || column >= wrap_width)
        {
            line[length] = 0;
            if (logical_line >= skip && shown < (unsigned)max_lines)
            {
                if (length) text(line, x, y, WHITE);
                y += 16;
                ++shown;
            }
            length = 0;
            column = 0;
            ++logical_line;
            if (end) break;
            if (c == '\n') continue;
        }
        if (!end)
        {
            if (length + 1 < sizeof(line)) line[length++] = c;
            ++column;
        }
    }
}

static void draw_window(int kind)
{
    Window& w = windows[kind];
    if (!w.open || w.minimized) return;
    rect(w.x,w.y,w.w,w.h,FACE); bevel(w.x,w.y,w.w,w.h,true);
    rect(w.x+4,w.y+4,w.w-8,22,kind==active?ACTIVE:INACTIVE);
    text(titles[kind],w.x+10,w.y+8,WHITE);
    button(w.x+w.w-68,w.y+6,18,17,"_");
    button(w.x+w.w-47,w.y+6,18,17,"[]");
    button(w.x+w.w-26,w.y+6,18,17,"X");
    const int cx=w.x+7, cy=w.y+31, cw=w.w-14, ch=w.h-39;
    rect(cx,cy,cw,ch,kind==W_TERMINAL?BLACK:WINDOW_BG); bevel(cx,cy,cw,ch,false);
    if (kind==W_EXPLORER)
    {
        rect(cx+2,cy+2,cw-4,23,FACE); text("ADDRESS",cx+9,cy+7,BLACK);
        rect(cx+75,cy+4,cw-84,18,WHITE); text(current_path,cx+81,cy+6,BLACK);
        rect(cx+2,cy+28,115,ch-32,0xE0E0E0);
        text("A2FS VOLUME",cx+10,cy+38,BLACK); text("ROOT",cx+20,cy+62,BLACK);
        text("DIRECTORIES",cx+10,cy+92,BLACK);
        rect(cx+121,cy+28,cw-125,ch-32,WHITE);
        text("NAME",cx+132,cy+35,BLACK); rect(cx+125,cy+53,cw-133,1,INACTIVE);
        int row_y=cy+61,row=0; const char* p=file_listing;
        while (*p && row<12)
        {
            char line[80]; unsigned n=0;
            while (*p && *p!='\n' && n+1<sizeof(line)) line[n++]=*p++;
            line[n]=0; if (*p=='\n') ++p;
            if (row==selected_file) rect(cx+126,row_y-3,cw-135,18,SELECT);
            text(line,cx+134,row_y,row==selected_file?SELECT_TEXT:BLACK);
            row_y+=20; ++row;
        }
        if (!row) text("(EMPTY DIRECTORY)",cx+134,row_y,BLACK);
        text("ENTER: OPEN   BACKSPACE: UP   CTRL+R: REFRESH",cx+10,cy+ch-22,BLACK);
    }
    else if (kind==W_NOTEPAD)
    {
        rect(cx+2,cy+2,cw-4,23,FACE); text("FILE   EDIT   SEARCH   HELP",cx+10,cy+7,BLACK);
        rect(cx+3,cy+28,cw-6,ch-32,WHITE);
        int px=cx+12,py=cy+38;
        for (unsigned i=0;i<note_len && py<cy+ch-18;++i)
        {
            if (note[i]=='\n') { px=cx+12; py+=18; }
            else { char one[2]={note[i],0}; text(one,px,py,BLACK); px+=12;
                if (px>cx+cw-24) { px=cx+12; py+=18; } }
        }
        rect(cx+4,cy+ch-18,cw-8,14,FACE);
        text("CTRL+S SAVE   CTRL+O OPEN   CTRL+Q CLOSE",cx+10,cy+ch-16,BLACK);
    }
    else if (kind==W_TERMINAL)
    {
        text("ATL2S NATIVE COMMAND SHELL",cx+12,cy+10,0x80FF80);
        text("OUTPUT:",cx+12,cy+34,0x80FF80);
        draw_terminal_output(cx+12,cy+56,(ch-112)/16);
        text("ATL2S> ",cx+12,cy+ch-34,0x80FF80);
        text(terminal_line,cx+76,cy+ch-34,WHITE);
        text("ENTER EXECUTES IN THE KERNEL SHELL",cx+12,cy+ch-14,0x808080);
    }
    else if (kind==W_CONTROL)
    {
        text("CONTROL PANEL",cx+18,cy+18,BLACK);
        button(cx+20,cy+52,150,42,"DISPLAY"); button(cx+190,cy+52,150,42,"MOUSE");
        button(cx+20,cy+108,150,42,"SYSTEM"); button(cx+190,cy+108,150,42,"KEYBOARD");
        text("OPEN MOUSE AND DESKTOP SETTINGS",cx+20,cy+ch-32,BLACK);
    }
    else if (kind==W_SETTINGS)
    {
        text("MOUSE AND DESKTOP",cx+18,cy+16,BLACK);
        text("POINTER SPEED",cx+22,cy+52,BLACK);
        rect(cx+22,cy+78,cw-44,8,0x808080);
        const int sx=cx+22+(int)(mouse_sensitivity-50)*(cw-44)/450;
        rect(sx-4,cy+70,8,24,NAVY);
        char value[8];
        value[0]=(char)('0'+(mouse_sensitivity/100));
        value[1]=(char)('0'+((mouse_sensitivity/10)%10));
        value[2]=(char)('0'+(mouse_sensitivity%10)); value[3]=0;
        text(value,cx+cw-42,cy+52,BLACK); text("50%",cx+22,cy+94,BLACK);
        text("500%",cx+cw-62,cy+94,BLACK);
        button(cx+22,cy+124,210,30,mouse_acceleration?"ACCELERATION: ON":"ACCELERATION: OFF");
        button(cx+22,cy+166,210,30,invert_mouse_y?"INVERT Y AXIS: ON":"INVERT Y AXIS: OFF");
        button(cx+22,cy+208,210,30,swap_mouse_buttons?"SWAP BUTTONS: ON":"SWAP BUTTONS: OFF");
        button(cx+22,cy+250,210,30,large_cursor?"LARGE CURSOR: ON":"LARGE CURSOR: OFF");
        text("CHANGES SAVE AUTOMATICALLY TO A2FS.",cx+22,cy+294,BLACK);
        button(cx+22,cy+ch-42,126,26,"DEFAULTS");
        button(cx+cw-112,cy+ch-42,94,26,"SAVE");
    }
    else
    {
        text("A-SHELL FOR ATL2S HYPER",cx+18,cy+20,BLACK);
        text("WINDOWS 2000-INSPIRED DESKTOP",cx+18,cy+50,BLACK);
        text("BUILD 0.1.0 - EXPERIMENTAL",cx+18,cy+80,BLACK);
        text("FREESTANDING RING 3 APPLICATION",cx+18,cy+110,BLACK);
        text("ATL2S / HYPER / X86-64",cx+18,cy+140,BLACK);
        button(cx+cw-90,cy+ch-42,72,26,"OK");
    }
}
static void draw_start_menu()
{
    if (!start_open) return;
    const int y=(int)sh-350;
    rect(0,y,236,350,FACE); bevel(0,y,236,350,true);
    rect(4,y+4,34,342,NAVY); text("A",8,y+18,WHITE); text("T",8,y+38,WHITE); text("L",8,y+58,WHITE); text("2",8,y+78,WHITE); text("S",8,y+98,WHITE); text("H",8,y+138,WHITE); text("Y",8,y+158,WHITE); text("P",8,y+178,WHITE);  text("E",8,y+198,WHITE); text("R",8,y+218,WHITE);
    const char* items[]={"MY COMPUTER","NOTEPAD","TERMINAL","CONTROL PANEL","SETTINGS","ABOUT A-SHELL","EXIT A-SHELL"};
    for (int i=0;i<7;++i)
    {
        int iy=y+10+i*46;
        bool hot=mouse_x>=42 && mouse_x<232 && mouse_y>=iy && mouse_y<iy+40;
        if (hot) rect(42,iy,190,40,SELECT);
        text(items[i],54,iy+12,hot?WHITE:BLACK);
    }
}
static void draw_taskbar()
{
    const int y=(int)sh-34;
    rect(0,y,sw,34,TASKBAR); bevel(0,y,sw,34,true);
    button(3,y+3,72,27,"START");
    int x=82;
    for (int i=0;i<zcount;++i)
    {
        int k=zorder[i]; if (!windows[k].open) continue;
        button(x,y+3,142,27,titles[k],k==active && !windows[k].minimized);
        x+=146;
    }
    rect((int)sw-86,y+5,80,23,TASKBAR); bevel((int)sw-86,y+5,80,23,false);
    text("HYPER",(int)sw-73,y+10,BLACK);
}
static void draw_cursor()
{
    const int scale = large_cursor ? 2 : 1;
    rect(mouse_x,mouse_y,2*scale,18*scale,BLACK);
    rect(mouse_x,mouse_y,10*scale,2*scale,BLACK);
    rect(mouse_x+2*scale,mouse_y+3*scale,2*scale,9*scale,WHITE);
    rect(mouse_x+4*scale,mouse_y+5*scale,2*scale,8*scale,WHITE);
    rect(mouse_x+6*scale,mouse_y+7*scale,2*scale,6*scale,WHITE);
}
static void render()
{
    draw_desktop();
    for (int i=0;i<zcount;++i) draw_window(zorder[i]);
    draw_taskbar();
    draw_start_menu();
    draw_cursor();

    // Submit the complete frame as one batched syscall, then present it.
    flush_draw_commands();
    a2_call(16);

    dirty = false;
    cursor_dirty = false;
}
static void render_cursor_update()
{
    // Text rendering is not region-clipped by the kernel, so a partial
    // cursor redraw can overwrite neighboring glyphs. Rebuild the full frame.
    render();
}
static void file_open_selected()
{
    if (selected_file<0) return;
    const char* p=file_listing; int row=0;
    while (*p && row<selected_file) { while (*p && *p!='\n') ++p; if (*p=='\n') ++p; ++row; }
    if (!*p) return;
    char name[80]; unsigned n=0;
    while (*p && *p!='\n' && n+1<sizeof(name)) name[n++]=*p++;
    name[n]=0; if (!n) return;
    const unsigned plen=slen(current_path);
    if (name[n-1]=='/')
    {
        if (plen+n+1<sizeof(current_path))
        {
            if (plen>1) append(current_path,sizeof(current_path),'/');
            for (unsigned i=0;i+1<n;++i) append(current_path,sizeof(current_path),name[i]);
            if (current_path[slen(current_path)-1]!='/') append(current_path,sizeof(current_path),'/');
            refresh_files();
        }
    }
    else
    {
        copy(note_path,sizeof(note_path),current_path);
        if (slen(note_path)>1 && note_path[slen(note_path)-1]!='/') append(note_path,sizeof(note_path),'/');
        for (unsigned i=0;i<n;++i) append(note_path,sizeof(note_path),name[i]);
        const uint64_t got=a2_call(3,(uint64_t)note_path,(uint64_t)note,sizeof(note)-1);
        if (static_cast<int64_t>(got)>=0)
        {
            note_len=(unsigned)got; if (note_len>=sizeof(note)) note_len=sizeof(note)-1;
            note[note_len]=0; open_window(W_NOTEPAD);
        }
    }
}
static void handle_terminal()
{
    terminal_line[terminal_len] = 0;

    if (equal(terminal_line, "EXIT"))
    {
        close_window(W_TERMINAL);
    }
    else if (equal(terminal_line, "CLS") || equal(terminal_line, "CLEAR"))
    {
        copy(terminal_output, sizeof(terminal_output), "");
    }
    else if (terminal_len)
    {
        const uint64_t result = a2_call(
            17,
            (uint64_t)terminal_line,
            (uint64_t)terminal_output,
            sizeof(terminal_output)
        );

        if (static_cast<int64_t>(result) < 0)
        {
            copy(terminal_output, sizeof(terminal_output),
                 "ATL2S SHELL BRIDGE FAILED. CHECK HYPER SYSCALL 17.");
        }
        else if (result == 0 && !terminal_output[0])
        {
            copy(terminal_output, sizeof(terminal_output), "COMMAND COMPLETED.");
        }
    }

    terminal_len = 0;
    terminal_line[0] = 0;
    dirty = true;
}
static void handle_key(uint8_t key)
{
    if (!key) return;
    if (key==27)
    {
        if (start_open) start_open=false;
        else if (active>=0) close_window(active);
        dirty=true; return;
    }
    if (key==9) { if (zcount) bring_front(zorder[0]); dirty=true; return; }
    if (active<0) return;
    if (active==W_NOTEPAD)
    {
        if (key==19)
        {
            note[note_len]=0;
            const uint64_t r=a2_call(4,(uint64_t)note_path,(uint64_t)note,note_len);
            copy(terminal_output,sizeof(terminal_output),static_cast<int64_t>(r)==0?"SAVED.":"SAVE FAILED.");
        }
        else if (key==15)
        {
            const uint64_t r=a2_call(3,(uint64_t)note_path,(uint64_t)note,sizeof(note)-1);
            if (static_cast<int64_t>(r)>=0) { note_len=(unsigned)r; if (note_len>=sizeof(note)) note_len=sizeof(note)-1; note[note_len]=0; }
        }
        else if (key==17) { close_window(W_NOTEPAD); return; }
        else if (key==8 || key==127) { if (note_len) note[--note_len]=0; }
        else if ((key==10 || key==13)) { append(note,sizeof(note),'\n'); note_len=slen(note); }
        else if (key>=32 && key<127) { append(note,sizeof(note),(char)key); note_len=slen(note); }
        dirty=true;
    }
    else if (active==W_TERMINAL)
    {
        if ((key==10 || key==13)) handle_terminal();
        else if (key==8) { if (terminal_len) terminal_line[--terminal_len]=0; dirty=true; }
        else if (key>=32 && key<127 && terminal_len+1<sizeof(terminal_line))
        { terminal_line[terminal_len++]=(char)key; terminal_line[terminal_len]=0; dirty=true; }
    }
    else if (active==W_EXPLORER)
    {
        if ((key==10 || key==13)) file_open_selected();
        else if (key==8)
        {
            unsigned n=slen(current_path);
            if (n>1)
            {
                if (current_path[n-1]=='/') current_path[--n]=0;
                while (n>1 && current_path[n-1]!='/') current_path[--n]=0;
                if (n>1) current_path[n-1]=0;
                if (!n) copy(current_path,sizeof(current_path),"/");
                refresh_files();
            }
        }
        else if (key==18) refresh_files();
        else if (key==0x81) { if (selected_file<30) ++selected_file; }
        else if (key==0x80) { if (selected_file>0) --selected_file; }
        dirty=true;
    }
}
static void mouse_down()
{
    const int task_y=(int)sh-34;
    if (mouse_y>=task_y && mouse_x<78) { start_open=!start_open; dirty=true; return; }
    if (start_open)
    {
        const int menu_y=(int)sh-350;
        if (mouse_x>=42 && mouse_x<236 && mouse_y>=menu_y && mouse_y<menu_y+350)
        {
            int item=(mouse_y-menu_y-10)/46; start_open=false;
            if (item==0) open_window(W_EXPLORER);
            else if (item==1) open_window(W_NOTEPAD);
            else if (item==2) open_window(W_TERMINAL);
            else if (item==3) open_window(W_CONTROL);
            else if (item==4) open_window(W_SETTINGS);
            else if (item==5) open_window(W_ABOUT);
            else if (item==6) a2_call(0,0);
            dirty=true; return;
        }
        start_open=false;
    }
    if (mouse_y>=task_y)
    {
        int x=82;
        for (int i=0;i<zcount;++i)
        {
            int k=zorder[i]; if (!windows[k].open) continue;
            if (mouse_x>=x && mouse_x<x+142)
            {
                if (active==k && !windows[k].minimized) windows[k].minimized=true;
                else { windows[k].minimized=false; bring_front(k); }
                dirty=true; return;
            }
            x+=146;
        }
        return;
    }
    if (mouse_x>=90 && mouse_x<170 && mouse_y<78)
    {
        open_window(W_TERMINAL);
        return;
    }
    if (mouse_x<75 && mouse_y<250)
    {
        if (mouse_y<88) open_window(W_EXPLORER);
        else if (mouse_y<164) open_window(W_EXPLORER);
        else open_window(W_NOTEPAD);
        return;
    }
    const int k=top_window_at(mouse_x,mouse_y); if (k<0) return;
    bring_front(k); Window& w=windows[k];
    if (mouse_y<w.y+27)
    {
        if (mouse_x>=w.x+w.w-28) { close_window(k); return; }
        if (mouse_x>=w.x+w.w-49)
        {
            w.maximized=!w.maximized;
            if (w.maximized) { w.x=4; w.y=4; w.w=(int)sw-8; w.h=(int)sh-42; }
            else { w.x=120; w.y=80; w.w=540; w.h=380; }
            dirty=true; return;
        }
        if (mouse_x>=w.x+w.w-70) { w.minimized=true; dirty=true; return; }
        drag_window=k; drag_dx=mouse_x-w.x; drag_dy=mouse_y-w.y; resizing=false;
    }
    else if (mouse_x>=w.x+w.w-16 && mouse_y>=w.y+w.h-16)
    {
        drag_window=k; resizing=true; drag_dx=w.w-mouse_x; drag_dy=w.h-mouse_y;
    }
    else if (k==W_EXPLORER && mouse_x>w.x+120 && mouse_y>w.y+82)
    {
        selected_file=(mouse_y-(w.y+31+61))/20; dirty=true;
    }
    else if (k==W_CONTROL && mouse_y<w.y+210) open_window(W_SETTINGS);
    else if (k==W_SETTINGS)
    {
        const int cx=w.x+7, cy=w.y+31, cw=w.w-14, ch=w.h-39;
        if (mouse_y>=cy+66 && mouse_y<=cy+106 && mouse_x>=cx+18 && mouse_x<=cx+cw-18)
        {
            int position=mouse_x-(cx+22); if (position<0) position=0;
            if (position>cw-44) position=cw-44;
            mouse_sensitivity=50u+(uint32_t)(position*450/(cw-44));
            adjusting_sensitivity=true;
            save_settings();
        }
        else if (mouse_y>=cy+120 && mouse_y<=cy+160) { mouse_acceleration=!mouse_acceleration; save_settings(); }
        else if (mouse_y>=cy+162 && mouse_y<=cy+202) { invert_mouse_y=!invert_mouse_y; save_settings(); }
        else if (mouse_y>=cy+204 && mouse_y<=cy+244) { swap_mouse_buttons=!swap_mouse_buttons; save_settings(); }
        else if (mouse_y>=cy+246 && mouse_y<=cy+286) { large_cursor=!large_cursor; save_settings(); }
        else if (mouse_y>=cy+ch-46 && mouse_y<=cy+ch-12)
        {
            if (mouse_x<cx+165) { mouse_sensitivity=200; mouse_acceleration=true; invert_mouse_y=false; swap_mouse_buttons=false; large_cursor=false; }
            save_settings();
        }
        dirty=true;
    }
    else if (k==W_ABOUT && mouse_y>w.y+w.h-60) close_window(k);
    dirty=true;
}
static void mouse_move(int dx,int dy)
{
    mouse_x+=scaled_mouse_delta(dx,false); mouse_y+=scaled_mouse_delta(dy,true);
    if (mouse_x<0) mouse_x=0; if (mouse_y<0) mouse_y=0;
    if (mouse_x>=(int)sw) mouse_x=(int)sw-1;
    if (mouse_y>=(int)sh) mouse_y=(int)sh-1;
    bool moved_window = false;
    if (adjusting_sensitivity && (mouse_buttons&1) && active==W_SETTINGS)
    {
        Window& w=windows[W_SETTINGS];
        const int cx=w.x+7, cw=w.w-14;
        int position=mouse_x-(cx+22);
        if (position<0) position=0;
        if (position>cw-44) position=cw-44;
        const uint32_t next=50u+(uint32_t)(position*450/(cw-44));
        if (next!=mouse_sensitivity) { mouse_sensitivity=next; save_settings(); dirty=true; }
    }
    if (drag_window>=0 && (mouse_buttons&1))
    {
        moved_window = true;
        Window& w=windows[drag_window];
        if (resizing)
        {
            w.w=mouse_x-w.x+drag_dx; w.h=mouse_y-w.y+drag_dy;
            if (w.w<260) w.w=260; if (w.h<160) w.h=160;
            if (w.x+w.w>(int)sw) w.w=(int)sw-w.x;
            if (w.y+w.h>(int)sh-34) w.h=(int)sh-34-w.y;
        }
        else
        {
            w.x=mouse_x-drag_dx; w.y=mouse_y-drag_dy;
            if (w.x<0) w.x=0; if (w.y<0) w.y=0;
            if (w.x+w.w>(int)sw) w.x=(int)sw-w.w;
            if (w.y+w.h>(int)sh-34) w.y=(int)sh-34-w.h;
        }
    }
    if (moved_window || start_open) dirty=true;
    else cursor_dirty=true;
}

extern "C" [[noreturn]] void _start()
{
    sw=(uint32_t)a2_call(13); sh=(uint32_t)a2_call(14);
    if (sw<640) sw=640; if (sh<480) sh=480;
    for (int i=0;i<W_COUNT;++i)
    {
        Window& w=windows[i];
        if (w.w>(int)sw-16) w.w=(int)sw-16;
        if (w.h>(int)sh-52) w.h=(int)sh-52;
        if (w.x+w.w>(int)sw) w.x=(int)sw-w.w-4;
        if (w.y+w.h>(int)sh-34) w.y=(int)sh-34-w.h;
    }
    mouse_x=(int)sw/2; mouse_y=(int)sh/2;
    note[0]=0; terminal_line[0]=0; load_settings(); refresh_files();
    for (;;)
    {
        const uint64_t m=a2_call(11);
        if (m&1)
        {
            const int dx=(int16_t)((m>>16)&0xFFFF);
            const int dy=(int16_t)((m>>32)&0xFFFF);
            mouse_buttons=(uint8_t)((m>>8)&0xFF);
            if (swap_mouse_buttons)
            {
                const uint8_t left = mouse_buttons & 1u;
                const uint8_t right = mouse_buttons & 2u;
                mouse_buttons = (uint8_t)((mouse_buttons & ~3u) | (left ? 2u : 0u) | (right ? 1u : 0u));
            }
            mouse_move(dx,dy);
            const bool left=(mouse_buttons&1)!=0;
            if (left && !previous_left) mouse_down();
            if (!left && previous_left) { drag_window=-1; resizing=false; adjusting_sensitivity=false; }
            previous_left=left;
        }
        const uint8_t key=(uint8_t)a2_call(12);
        if (key) handle_key(key);
        if (dirty) render();
        else if (cursor_dirty) render_cursor_update();
        asm volatile("pause");
    }
}
