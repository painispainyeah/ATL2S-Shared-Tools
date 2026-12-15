/*
 * ATL2S HYPER Text Editor
 *
 * Ring 3 A2EX application.
 *
 * Controls:
 *   Arrow keys    Move cursor
 *   Home          Beginning of line
 *   End           End of line
 *   Backspace     Delete previous character
 *   Delete        Delete character under cursor
 *   Enter         Insert newline
 *   Tab           Insert tab
 *   Ctrl+S        Save
 *   Ctrl+Q        Quit
 */

using u64 = unsigned long;
using i64 = long;

static constexpr u64 DOCUMENT_CAPACITY = 4096;
static constexpr u64 PATH_CAPACITY = 256;

static constexpr i64 FILE_NOT_FOUND = -7;

static constexpr unsigned char KEY_UP = 0x80;
static constexpr unsigned char KEY_DOWN = 0x81;
static constexpr unsigned char KEY_LEFT = 0x82;
static constexpr unsigned char KEY_RIGHT = 0x83;
static constexpr unsigned char KEY_HOME = 0x84;
static constexpr unsigned char KEY_END = 0x85;
static constexpr unsigned char KEY_DELETE = 0x86;

static char document[DOCUMENT_CAPACITY];
static char file_path[PATH_CAPACITY];

static u64 document_length = 0;
static u64 cursor_position = 0;

static u64 preferred_column = 0;

static bool modified = false;
static bool quit_armed = false;

extern "C"
i64 a2syscall(
    u64 number,
    u64 arg1,
    u64 arg2,
    u64 arg3
)
{
    register u64 rax asm("rax") = number;
    register u64 rdi asm("rdi") = arg1;
    register u64 rsi asm("rsi") = arg2;
    register u64 rdx asm("rdx") = arg3;

    asm volatile(
        "int $0x80"
        : "+a"(rax)
        : "D"(rdi), "S"(rsi), "d"(rdx)
        : "rcx", "r11", "memory"
    );

    return static_cast<i64>(rax);
}

static u64 string_length(const char* text)
{
    u64 length = 0;

    while (text[length])
        ++length;

    return length;
}

static void print(const char* text)
{
    a2syscall(
        1,
        reinterpret_cast<u64>(text),
        string_length(text),
        0
    );
}

static void print_character(char character)
{
    a2syscall(
        1,
        reinterpret_cast<u64>(&character),
        1,
        0
    );
}

static unsigned char read_key()
{
    return static_cast<unsigned char>(
        a2syscall(2, 0, 0, 0)
    );
}

static u64 terminal_columns()
{
    i64 result = a2syscall(7, 0, 0, 0);
    return result > 0 ? static_cast<u64>(result) : 80;
}

static u64 terminal_rows()
{
    i64 result = a2syscall(8, 0, 0, 0);
    return result > 0 ? static_cast<u64>(result) : 25;
}

static void terminal_clear()
{
    a2syscall(6, 0, 0, 0);
}

static void terminal_set_cursor(u64 x, u64 y)
{
    a2syscall(5, x, y, 0);
}

static void erase_character()
{
    print_character('\b');
    print_character(' ');
    print_character('\b');
}

static bool read_path()
{
    print("File path: ");

    u64 length = 0;

    for (;;)
    {
        unsigned char key = read_key();

        if (key == '\n' || key == '\r')
        {
            file_path[length] = 0;
            print_character('\n');
            break;
        }

        if (key == '\b' || key == 127)
        {
            if (length)
            {
                --length;
                erase_character();
            }

            continue;
        }

        if (key < 32 || key > 126)
            continue;

        if (length >= PATH_CAPACITY - 1)
            continue;

        file_path[length++] = static_cast<char>(key);
        print_character(static_cast<char>(key));
    }

    return length != 0;
}

static bool read_file()
{
    i64 result = a2syscall(
        3,
        reinterpret_cast<u64>(file_path),
        reinterpret_cast<u64>(document),
        DOCUMENT_CAPACITY - 1
    );

    if (result == FILE_NOT_FOUND)
    {
        document_length = 0;
        document[0] = 0;

        print("[New file]\n");
        return true;
    }

    if (result < 0)
    {
        print("[ERROR] Could not open file. A2FS error.\n");
        return false;
    }

    document_length = static_cast<u64>(result);

    if (document_length >= DOCUMENT_CAPACITY)
        document_length = DOCUMENT_CAPACITY - 1;

    document[document_length] = 0;
    cursor_position = document_length;

    print("[File loaded]\n");

    return true;
}

static bool save_file()
{
    i64 result = a2syscall(
        4,
        reinterpret_cast<u64>(file_path),
        reinterpret_cast<u64>(document),
        document_length
    );

    if (result < 0)
    {
        print("\n[ERROR] Save failed. A2FS error.\n");
        return false;
    }

    modified = false;
    quit_armed = false;

    print("\n[SAVED]\n");

    return true;
}

static u64 line_start(u64 position)
{
    while (position > 0 &&
           document[position - 1] != '\n')
    {
        --position;
    }

    return position;
}

static u64 line_end(u64 position)
{
    while (position < document_length &&
           document[position] != '\n')
    {
        ++position;
    }

    return position;
}

static u64 current_column()
{
    return cursor_position - line_start(cursor_position);
}

static void insert_character(char character)
{
    if (document_length >= DOCUMENT_CAPACITY - 1)
        return;

    for (u64 i = document_length; i > cursor_position; --i)
        document[i] = document[i - 1];

    document[cursor_position] = character;

    ++document_length;
    ++cursor_position;

    document[document_length] = 0;

    modified = true;
    quit_armed = false;
    preferred_column = current_column();
}

static void delete_before_cursor()
{
    if (!cursor_position)
        return;

    for (u64 i = cursor_position - 1;
         i < document_length - 1;
         ++i)
    {
        document[i] = document[i + 1];
    }

    --cursor_position;
    --document_length;

    document[document_length] = 0;

    modified = true;
    quit_armed = false;
    preferred_column = current_column();
}

static void delete_at_cursor()
{
    if (cursor_position >= document_length)
        return;

    for (u64 i = cursor_position;
         i < document_length - 1;
         ++i)
    {
        document[i] = document[i + 1];
    }

    --document_length;
    document[document_length] = 0;

    modified = true;
    quit_armed = false;
    preferred_column = current_column();
}

static void move_up()
{
    const u64 start = line_start(cursor_position);

    if (start == 0)
        return;

    const u64 previous_end = start - 1;
    const u64 previous_start = line_start(previous_end);

    u64 target = previous_start + preferred_column;

    if (target > previous_end)
        target = previous_end;

    cursor_position = target;
}

static void move_down()
{
    const u64 end = line_end(cursor_position);

    if (end >= document_length)
        return;

    const u64 next_start = end + 1;
    const u64 next_end = line_end(next_start);

    u64 target = next_start + preferred_column;

    if (target > next_end)
        target = next_end;

    cursor_position = target;
}

static void calculate_cursor_position(
    u64 columns,
    u64* row,
    u64* column
)
{
    *row = 0;
    *column = 0;

    if (!columns)
        columns = 1;

    for (u64 i = 0; i < cursor_position; ++i)
    {
        if (document[i] == '\n')
        {
            ++(*row);
            *column = 0;
        }
        else
        {
            ++(*column);

            if (*column >= columns)
            {
                *column = 0;
                ++(*row);
            }
        }
    }
}

static void render_document()
{
    const u64 columns = terminal_columns();
    const u64 rows = terminal_rows();

    // Four header rows, one spare row at the bottom.
    const u64 document_rows =
        rows > 5 ? rows - 5 : 1;

    u64 cursor_row = 0;
    u64 cursor_column = 0;

    calculate_cursor_position(
        columns,
        &cursor_row,
        &cursor_column
    );

    u64 view_top = 0;

    if (cursor_row >= document_rows)
        view_top = cursor_row - document_rows + 1;

    terminal_clear();

    print("ATL2S HYPER TEXT EDITOR\n");

    print("File: ");
    print(file_path);
    print("\n");

    print("Ctrl+S Save | Ctrl+Q Quit | Arrows Move\n");
    print("----------------------------------------\n");

    u64 row = 0;
    u64 column = 0;

    for (u64 i = 0; i < document_length; ++i)
    {
        const char c = document[i];

        if (row >= view_top &&
            row < view_top + document_rows)
        {
            // Avoid causing the console to wrap past the
            // bottom of the display.
            if (c == '\n')
            {
                if (row + 1 < view_top + document_rows)
                    print_character('\n');
            }
            else
            {
                print_character(c);
            }
        }

        if (c == '\n')
        {
            ++row;
            column = 0;
        }
        else
        {
            ++column;

            if (column >= columns)
            {
                column = 0;
                ++row;
            }
        }
    }

    const u64 screen_y = 4 + cursor_row - view_top;

    terminal_set_cursor(
        cursor_column,
        screen_y
    );
}

extern "C"
[[noreturn]]
void _start()
{
    print("\nATL2S HYPER TEXT EDITOR\n");
    print("----------------------\n");

    if (!read_path())
    {
        print("No filename supplied.\n");

        a2syscall(0, 1, 0, 0);

        for (;;)
            asm volatile("pause");
    }

    if (!read_file())
    {
        a2syscall(0, 1, 0, 0);

        for (;;)
            asm volatile("pause");
    }

    preferred_column = current_column();

    render_document();

    for (;;)
    {
        const unsigned char key = read_key();

        if (key == 19)
        {
            save_file();
            render_document();
            continue;
        }

        if (key == 17)
        {
            if (modified && !quit_armed)
            {
                quit_armed = true;

                print("\nUnsaved changes. Press Ctrl+Q again to discard.\n");
                continue;
            }

            if (modified && quit_armed)
                print("\nDiscarding unsaved changes.\n");

            print("\nLeaving ATL2S Editor.\n");

            a2syscall(0, 0, 0, 0);

            for (;;)
                asm volatile("pause");
        }

        if (key == KEY_LEFT)
        {
            if (cursor_position)
                --cursor_position;

            preferred_column = current_column();
        }
        else if (key == KEY_RIGHT)
        {
            if (cursor_position < document_length)
                ++cursor_position;

            preferred_column = current_column();
        }
        else if (key == KEY_UP)
        {
            preferred_column = current_column();
            move_up();
        }
        else if (key == KEY_DOWN)
        {
            preferred_column = current_column();
            move_down();
        }
        else if (key == KEY_HOME)
        {
            cursor_position = line_start(cursor_position);
            preferred_column = current_column();
        }
        else if (key == KEY_END)
        {
            cursor_position = line_end(cursor_position);
            preferred_column = current_column();
        }
        else if (key == KEY_DELETE)
        {
            delete_at_cursor();
        }
        else if (key == '\b' || key == 127)
        {
            delete_before_cursor();
        }
        else if (key == '\n' || key == '\r')
        {
            insert_character('\n');
        }
        else if (key == '\t')
        {
            insert_character('\t');
        }
        else if (key >= 32 && key <= 126)
        {
            insert_character(static_cast<char>(key));
        }
        else
        {
            continue;
        }

        quit_armed = false;
        render_document();
    }
}