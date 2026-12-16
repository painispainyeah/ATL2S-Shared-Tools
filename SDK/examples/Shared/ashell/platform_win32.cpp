// Windows host backend for the shared A-Shell desktop.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <algorithm>
#include <deque>
#include <filesystem>
#include <string>
#include <vector>
#include <fstream>

#include "platform.hpp"

extern "C" [[noreturn]] void _start();

namespace
{
    constexpr int DEFAULT_WIDTH = 1024;
    constexpr int DEFAULT_HEIGHT = 768;

    HWND g_window = nullptr;
    HDC g_memory_dc = nullptr;
    HBITMAP g_bitmap = nullptr;
    HBITMAP g_old_bitmap = nullptr;
    void* g_pixels = nullptr;
    HFONT g_font = nullptr;
    int g_width = DEFAULT_WIDTH;
    int g_height = DEFAULT_HEIGHT;
    int g_last_mouse_x = 0;
    int g_last_mouse_y = 0;
    int64_t g_mouse_dx = 0;
    int64_t g_mouse_dy = 0;
    bool g_have_mouse = false;
    uint8_t g_mouse_buttons = 0;
    std::deque<uint8_t> g_keys;
    std::filesystem::path g_data_root;
    std::filesystem::path g_working_directory;

    void log_error(const char* operation)
    {
        char buffer[256];
        snprintf(buffer, sizeof(buffer), "[A-Shell Runner] %s failed (Win32 error %lu)\n",
                 operation, static_cast<unsigned long>(GetLastError()));
        OutputDebugStringA(buffer);
        fputs(buffer, stderr);
    }

    void destroy_surface()
    {
        if (g_memory_dc)
        {
            if (g_old_bitmap) SelectObject(g_memory_dc, g_old_bitmap);
            if (g_bitmap) DeleteObject(g_bitmap);
            DeleteDC(g_memory_dc);
        }
        if (g_font) DeleteObject(g_font);
        g_memory_dc = nullptr;
        g_bitmap = nullptr;
        g_old_bitmap = nullptr;
        g_pixels = nullptr;
        g_font = nullptr;
    }

    bool create_surface(int width, int height)
    {
        if (width < 1 || height < 1) return false;
        destroy_surface();
        g_width = width;
        g_height = height;
        g_memory_dc = CreateCompatibleDC(nullptr);
        if (!g_memory_dc) { log_error("CreateCompatibleDC"); return false; }

        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;

        g_bitmap = CreateDIBSection(g_memory_dc, &info, DIB_RGB_COLORS, &g_pixels, nullptr, 0);
        if (!g_bitmap || !g_pixels) { log_error("CreateDIBSection"); destroy_surface(); return false; }
        g_old_bitmap = static_cast<HBITMAP>(SelectObject(g_memory_dc, g_bitmap));
        g_font = CreateFontA(16, 8, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            OEM_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            NONANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, "Terminal");
        if (!g_font)
            g_font = CreateFontA(16, 8, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                NONANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas");
        if (g_font) SelectObject(g_memory_dc, g_font);
        SetBkMode(g_memory_dc, TRANSPARENT);
        PatBlt(g_memory_dc, 0, 0, width, height, BLACKNESS);
        return true;
    }

    COLORREF to_color(uint64_t value)
    {
        const uint32_t c = static_cast<uint32_t>(value);
        return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255);
    }

    void pump_messages()
    {
        MSG message;
        while (PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT) ExitProcess(0);
            TranslateMessage(&message);
            DispatchMessageA(&message);
        }
    }

    void queue_key(uint8_t key) { if (key) g_keys.push_back(key); }

    uint8_t virtual_key(WPARAM key)
    {
        switch (key)
        {
            case VK_ESCAPE: return 27;
            case VK_UP: return 0x80;
            case VK_DOWN: return 0x81;
            default: return 0;
        }
    }

    std::filesystem::path safe_virtual_path(const char* input)
    {
        std::string value = input ? input : "";
        std::replace(value.begin(), value.end(), '\\', '/');
        while (!value.empty() && value.front() == '/') value.erase(value.begin());
        std::filesystem::path relative(value);
        if (relative.is_absolute()) return {};
        for (const auto& part : relative)
        {
            const std::string component = part.string();
            if (component == ".." || component == "." || component.find(':') != std::string::npos)
                return {};
        }
        return (g_data_root / relative).lexically_normal();
    }

    bool inside_root(const std::filesystem::path& path)
    {
        const auto root = g_data_root.lexically_normal();
        const auto candidate = path.lexically_normal();
        auto r = root.begin();
        auto c = candidate.begin();
        for (; r != root.end() && c != candidate.end(); ++r, ++c)
            if (*r != *c) return false;
        return r == root.end();
    }

    uint64_t read_file(const char* path, void* output, size_t capacity)
    {
        const auto file = safe_virtual_path(path);
        if (file.empty() || !inside_root(file)) return static_cast<uint64_t>(-1);
        std::ifstream stream(file, std::ios::binary);
        if (!stream) return static_cast<uint64_t>(-1);
        stream.read(static_cast<char*>(output), static_cast<std::streamsize>(capacity));
        return static_cast<uint64_t>(stream.gcount());
    }

    uint64_t write_file(const char* path, const void* input, size_t length)
    {
        const auto file = safe_virtual_path(path);
        if (file.empty() || !inside_root(file)) return static_cast<uint64_t>(-1);
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        std::ofstream stream(file, std::ios::binary | std::ios::trunc);
        if (!stream) return static_cast<uint64_t>(-1);
        stream.write(static_cast<const char*>(input), static_cast<std::streamsize>(length));
        return stream ? 0 : static_cast<uint64_t>(-1);
    }

    uint64_t list_directory(const char* path, char* output, size_t capacity)
    {
        if (!output || !capacity) return static_cast<uint64_t>(-1);
        output[0] = 0;
        const auto directory = safe_virtual_path(path);
        if (directory.empty() || !inside_root(directory) || !std::filesystem::is_directory(directory))
            return static_cast<uint64_t>(-1);

        std::vector<std::string> entries;
        std::error_code ec;
        for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec))
        {
            std::string name = it->path().filename().string();
            if (it->is_directory(ec)) name += "/";
            entries.push_back(name);
        }
        std::sort(entries.begin(), entries.end());
        size_t used = 0;
        for (const auto& entry : entries)
        {
            if (used + entry.size() + 1 >= capacity) break;
            memcpy(output + used, entry.data(), entry.size());
            used += entry.size();
            output[used++] = '\n';
        }
        output[used] = 0;
        return static_cast<uint64_t>(used);
    }

    std::string trim(const char* value)
    {
        std::string result = value ? value : "";
        while (!result.empty() && (result.back() == '\r' || result.back() == '\n' || result.back() == ' '))
            result.pop_back();
        const size_t first = result.find_first_not_of(' ');
        return first == std::string::npos ? std::string() : result.substr(first);
    }

    uint64_t terminal_command(const char* command, char* output, size_t capacity)
    {
        if (!output || !capacity) return static_cast<uint64_t>(-1);
        output[0] = 0;
        const std::string line = trim(command);
        if (line.empty()) return 0;

        auto append = [&](const std::string& value)
        {
            const size_t used = strlen(output);
            if (used >= capacity - 1) return;
            const size_t count = (std::min)(value.size(), capacity - used - 1);
            memcpy(output + used, value.data(), count);
            output[used + count] = 0;
        };

        std::string lower = line;
        std::transform(lower.begin(), lower.end(), lower.begin(),
            [](unsigned char c) { return static_cast<char>(tolower(c)); });

        if (lower == "help")
        {
            append("A-SHELL WINDOWS HOST TERMINAL\nHELP  VER  PWD  CD  DIR  LS\n");
            append("Other commands are passed to cmd.exe.\n");
            return strlen(output);
        }
        if (lower == "ver")
        {
            append("A-Shell Windows Runner 1.0\n");
            return strlen(output);
        }
        if (lower == "pwd")
        {
            append(g_working_directory.string() + "\n");
            return strlen(output);
        }
        if (lower == "ls" || lower == "dir")
        {
            std::error_code ec;
            for (std::filesystem::directory_iterator it(g_working_directory, ec), end;
                 !ec && it != end; it.increment(ec))
            {
                append(it->is_directory(ec) ? "<DIR>  " : "       ");
                append(it->path().filename().string() + "\n");
            }
            if (ec) append("Directory listing failed.\n");
            return strlen(output);
        }
        if (lower.rfind("cd", 0) == 0 && (lower.size() == 2 || lower[2] == ' '))
        {
            std::string target = line.size() > 2 ? trim(line.c_str() + 2) : "";
            if (target.empty()) target = g_data_root.string();
            std::filesystem::path next = target;
            if (next.is_relative()) next = g_working_directory / next;
            std::error_code ec;
            next = std::filesystem::weakly_canonical(next, ec);
            if (!ec && std::filesystem::is_directory(next))
            {
                g_working_directory = next;
                append(g_working_directory.string() + "\n");
            }
            else append("The system cannot find the path specified.\n");
            return strlen(output);
        }

        // Deliberately use the current user's Windows shell for the desktop
        // Terminal. This is a local development runner, not a sandbox.
        const std::string full_command = "cmd.exe /D /C " + line;
        FILE* pipe = _popen(full_command.c_str(), "r");
        if (!pipe) { append("Could not start cmd.exe.\n"); return strlen(output); }
        char buffer[256];
        while (fgets(buffer, sizeof(buffer), pipe)) append(buffer);
        const int status = _pclose(pipe);
        if (!output[0]) append(status == 0 ? "Command completed.\n" : "Command failed.\n");
        return strlen(output);
    }

    LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
    {
        switch (message)
        {
            case WM_CLOSE: DestroyWindow(window); return 0;
            case WM_DESTROY: PostQuitMessage(0); return 0;
            case WM_SIZE:
            {
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            }
            case WM_ERASEBKGND: return 1;
            case WM_PAINT:
            {
                PAINTSTRUCT paint;
                HDC dc = BeginPaint(window, &paint);
                if (g_memory_dc)
                {
                    RECT client;
                    GetClientRect(window, &client);
                    SetStretchBltMode(dc, COLORONCOLOR);
                    StretchBlt(dc, 0, 0, client.right, client.bottom,
                               g_memory_dc, 0, 0, g_width, g_height, SRCCOPY);
                }
                EndPaint(window, &paint);
                return 0;
            }
            case WM_MOUSEMOVE:
            {
                const int client_x = GET_X_LPARAM(lparam), client_y = GET_Y_LPARAM(lparam);
                RECT client;
                GetClientRect(window, &client);
                const int client_width = (std::max)(1L, client.right);
                const int client_height = (std::max)(1L, client.bottom);
                const int x = client_x * g_width / client_width;
                const int y = client_y * g_height / client_height;
                if (g_have_mouse) { g_mouse_dx += x - g_last_mouse_x; g_mouse_dy += y - g_last_mouse_y; }
                g_last_mouse_x = x; g_last_mouse_y = y; g_have_mouse = true;
                return 0;
            }
            case WM_LBUTTONDOWN: SetCapture(window); g_mouse_buttons |= 1; return 0;
            case WM_LBUTTONUP: g_mouse_buttons &= static_cast<uint8_t>(~1u); if (!g_mouse_buttons) ReleaseCapture(); return 0;
            case WM_RBUTTONDOWN: SetCapture(window); g_mouse_buttons |= 2; return 0;
            case WM_RBUTTONUP: g_mouse_buttons &= static_cast<uint8_t>(~2u); if (!g_mouse_buttons) ReleaseCapture(); return 0;
            case WM_MBUTTONDOWN: SetCapture(window); g_mouse_buttons |= 4; return 0;
            case WM_MBUTTONUP: g_mouse_buttons &= static_cast<uint8_t>(~4u); if (!g_mouse_buttons) ReleaseCapture(); return 0;
            case WM_KEYDOWN:
                if ((GetKeyState(VK_CONTROL) & 0x8000) != 0)
                {
                    switch (wparam)
                    {
                        case 'S': queue_key(19); return 0;
                        case 'O': queue_key(15); return 0;
                        case 'Q': queue_key(17); return 0;
                        case 'R': queue_key(18); return 0;
                    }
                }
                queue_key(virtual_key(wparam));
                return 0;
            case WM_CHAR:
                if (wparam >= 32 && wparam < 127) queue_key(static_cast<uint8_t>(wparam));
                else if (wparam == '\r' || wparam == '\n') queue_key(13);
                else if (wparam == '\b') queue_key(8);
                else if (wparam == '\t') queue_key(9);
                return 0;
        }
        return DefWindowProcA(window, message, wparam, lparam);
    }

    bool create_window(HINSTANCE instance)
    {
        WNDCLASSA wc = {};
        wc.lpfnWndProc = window_proc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
        wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        wc.lpszClassName = "AShellWindowsRunner";
        if (!RegisterClassA(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        { log_error("RegisterClass"); return false; }

        RECT bounds = { 0, 0, DEFAULT_WIDTH, DEFAULT_HEIGHT };
        AdjustWindowRect(&bounds, WS_OVERLAPPEDWINDOW, FALSE);
        g_window = CreateWindowExA(0, wc.lpszClassName, "A-Shell Desktop | Windows Runner",
            WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
            bounds.right - bounds.left, bounds.bottom - bounds.top,
            nullptr, nullptr, instance, nullptr);
        if (!g_window) { log_error("CreateWindowEx"); return false; }
        if (!create_surface(DEFAULT_WIDTH, DEFAULT_HEIGHT)) return false;
        ShowWindow(g_window, SW_SHOW);
        UpdateWindow(g_window);
        SetFocus(g_window);
        return true;
    }
}

uint64_t a2_call(uint64_t number, uint64_t a, uint64_t b,
                 uint64_t c, uint64_t d, uint64_t e)
{
    switch (number)
    {
        case 0: ExitProcess(0); return 0;
        case 3: return read_file(reinterpret_cast<const char*>(a), reinterpret_cast<void*>(b), static_cast<size_t>(c));
        case 4: return write_file(reinterpret_cast<const char*>(a), reinterpret_cast<const void*>(b), static_cast<size_t>(c));
        case 9:
        {
            if (!g_memory_dc) return 0;
            const int x = static_cast<int32_t>(a), y = static_cast<int32_t>(b);
            const int width = static_cast<int32_t>(c), height = static_cast<int32_t>(d);
            if (width <= 0 || height <= 0) return 0;
            RECT area = { x, y, x + width, y + height };
            HBRUSH brush = CreateSolidBrush(to_color(e));
            FillRect(g_memory_dc, &area, brush);
            DeleteObject(brush);
            return 0;
        }
        case 10:
        {
            if (!g_memory_dc || !a) return 0;
            const char* value = reinterpret_cast<const char*>(a);
            SetTextColor(g_memory_dc, to_color(e));
            TextOutA(g_memory_dc, static_cast<int32_t>(b), static_cast<int32_t>(c),
                     value, static_cast<int>(strlen(value)));
            return 0;
        }
        case 11:
        {
            pump_messages();
            Sleep(1);
            const int16_t dx = static_cast<int16_t>((std::max)(-32768LL, (std::min)(32767LL, g_mouse_dx)));
            const int16_t dy = static_cast<int16_t>((std::max)(-32768LL, (std::min)(32767LL, g_mouse_dy)));
            g_mouse_dx = 0; g_mouse_dy = 0;
            return 1ull | (static_cast<uint64_t>(g_mouse_buttons) << 8) |
                (static_cast<uint64_t>(static_cast<uint16_t>(dx)) << 16) |
                (static_cast<uint64_t>(static_cast<uint16_t>(dy)) << 32);
        }
        case 12:
            pump_messages();
            if (g_keys.empty()) return 0;
            {
                const uint8_t key = g_keys.front();
                g_keys.pop_front();
                return key;
            }
        case 13: return static_cast<uint64_t>(g_width);
        case 14: return static_cast<uint64_t>(g_height);
        case 15: return list_directory(reinterpret_cast<const char*>(a), reinterpret_cast<char*>(b), static_cast<size_t>(c));
        case 16:
            if (g_window) { InvalidateRect(g_window, nullptr, FALSE); UpdateWindow(g_window); }
            return 0;
        case 17:
            return terminal_command(reinterpret_cast<const char*>(a), reinterpret_cast<char*>(b), static_cast<size_t>(c));
        default: return static_cast<uint64_t>(-1);
    }
}

int main()
{
    AllocConsole();
    freopen("CONOUT$", "w", stdout);
    freopen("CONOUT$", "w", stderr);
    SetConsoleTitleA("A-Shell Runner Log");

    char executable[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, executable, MAX_PATH);
    g_data_root = std::filesystem::path(executable).parent_path() / "runner-data";
    std::error_code ec;
    std::filesystem::create_directories(g_data_root, ec);
    g_working_directory = g_data_root;

    if (!create_window(GetModuleHandleA(nullptr)))
    {
        MessageBoxA(nullptr, "Could not create the A-Shell runner window. See the console for details.",
                    "A-Shell Runner", MB_ICONERROR | MB_OK);
        return 1;
    }

    puts("[A-Shell Runner] Running the shared ashell.cpp source.");
    puts("[A-Shell Runner] Virtual A2FS root: runner-data");
    puts("[A-Shell Runner] Desktop Terminal commands execute through cmd.exe.");
    _start();
    return 0;
}
