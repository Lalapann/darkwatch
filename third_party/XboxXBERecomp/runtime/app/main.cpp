// the host: window, message loop, crash dumps; the game is described by app::kGame
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#include <timeapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cwchar>
#include <thread>

#include <imgui.h>
#include <backends/imgui_impl_win32.h>

#include "app/app.h"
#include "core/input.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "image_symbols.h"
#include "kernel/kernel.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace app {

namespace {

HWND g_hwnd = nullptr;
constexpr UINT kApplyDisplay = WM_APP + 1, kOpenWindow = WM_APP + 2, kSyncInput = WM_APP + 3;
bool g_mode_changed = false;
bool g_apply_posted = false;  // a display apply is waiting in the queue or running
bool g_pc_enabled = true, g_cursor_captured = false, g_cursor_hidden = false;
std::atomic<bool> g_menu_pointer{false};
bool g_preparing = false;
std::filesystem::path g_preparation_hdd;

void SyncInput(HWND hwnd, bool resize = false) {
    if (PreparingShaders()) return;
    bool blocked = false, software_cursor = false;
    {
        std::lock_guard lock(UiLock());
        if (ImGui::GetCurrentContext()) {
            const auto& io = ImGui::GetIO();
            blocked = io.WantCaptureKeyboard || io.WantCaptureMouse;
            software_cursor = io.MouseDrawCursor;
        }
    }
    bool foreground = GetForegroundWindow() == hwnd && IsWindowVisible(hwnd) && !IsIconic(hwnd);
    input::SetForeground(foreground);
    bool active = g_pc_enabled && !blocked && foreground;
    bool pointer = g_menu_pointer.load();
    bool capture = active && !pointer;
    input::SetActive(active);
    if (capture != g_cursor_captured || (capture && resize)) {
        if (capture) {
            RECT r{};
            GetClientRect(hwnd, &r);
            MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT*>(&r), 2);
            ClipCursor(&r);
        } else {
            ClipCursor(nullptr);
        }
        g_cursor_captured = capture;
    }
    bool hidden = active || (foreground && (software_cursor || pointer));
    if (hidden != g_cursor_hidden) {
        SetCursor(hidden ? nullptr : LoadCursorW(nullptr, IDC_ARROW));
        g_cursor_hidden = hidden;
    }
}

// Fatal-only context: bounded reads, no guest strings or continuous tracing.
void LogCrashContext(EXCEPTION_POINTERS* e) {
    if (e && e->ExceptionRecord && e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION &&
        e->ExceptionRecord->NumberParameters >= 2) {
        const auto* r = e->ExceptionRecord;
        const auto address = r->ExceptionInformation[1];
        const auto base = reinterpret_cast<uintptr_t>(kernel::g_base);
        LOGE("  access %llu address %llX", static_cast<unsigned long long>(r->ExceptionInformation[0]),
             static_cast<unsigned long long>(address));
        if (kernel::g_base && address >= base && address - base <= UINT32_MAX)
            LOGE("  guest address %08X", uint32_t(address - base));
    }
    auto* thread = kernel::Current();
    X86Context ctx{};
    SIZE_T bytes = 0;
    if (!thread || !thread->ctx || !ReadProcessMemory(GetCurrentProcess(), thread->ctx, &ctx, sizeof(ctx), &bytes) ||
        bytes != sizeof(ctx)) return;
    LOGE("  eax %08X ecx %08X edx %08X ebx %08X esp %08X ebp %08X esi %08X edi %08X",
         ctx.eax, ctx.ecx, ctx.edx, ctx.ebx, ctx.esp, ctx.ebp, ctx.esi, ctx.edi);
    if (!kernel::g_base) return;
    for (unsigned i = 0; i < 64; ++i) {
        const uint64_t address = uint64_t(ctx.esp) + i * 4;
        if (address > UINT32_MAX - 3) break;
        uint32_t value = 0;
        if (!ReadProcessMemory(GetCurrentProcess(), kernel::g_base + address, &value, sizeof(value), &bytes) ||
            bytes != sizeof(value)) break;
        if (value >= X86CodeBase && value < X86CodeEnd)
            LOGE("  candidate return [esp+%03X] %08X", i * 4, value);
    }
}

// crash dump in CrashDumps beside the exe
LONG WINAPI WriteCrashDump(EXCEPTION_POINTERS* e) {
    if (PreparingShaders()) {
        std::fputs("{\"state\":\"error\",\"message\":\"Shader preparation stopped unexpectedly. Please retry.\"}\n", stdout);
        std::fflush(stdout);
        FinishPreparation(1);
    }
#ifdef XBE_RELEASE
    if (e && e->ExceptionRecord)
        LOGE("Fatal exception %08lX at module offset %llX", e->ExceptionRecord->ExceptionCode,
             static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(e->ExceptionRecord->ExceptionAddress) -
                                             reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))));
    else LOGE("The game stopped after an unrecoverable error.");
    LogCrashContext(e);
    logx::Flush();
    MessageBoxW(nullptr, L"Darkwatch stopped unexpectedly. A small error report may be available in the game's logs folder.",
                kGame.short_title, MB_ICONERROR);
    return EXCEPTION_EXECUTE_HANDLER;
#else
    // the dump holds no guest memory: the guest registers and return addresses go to the log
    if (kernel::Thread* t = kernel::Current(); e && t && t->ctx) {
        auto* r = e->ExceptionRecord;
        LOGE("exception %08lX at %p on guest thread %X", r->ExceptionCode, r->ExceptionAddress, t->id);
        if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
            uint64_t va = r->ExceptionInformation[1], g = uint64_t(reinterpret_cast<uintptr_t>(kernel::g_base));
            LOGE("  %s %llX, guest %08llX", r->ExceptionInformation[0] ? "write" : "read", (unsigned long long)va,
                 (unsigned long long)(va - g));
        }
        kernel::LogGuestStack(*t->ctx, 256);
    }
    auto dir = ExeDir() / "CrashDumps";
    CreateDirectoryW(dir.c_str(), nullptr);
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[64];
    swprintf(name, 64, L"%ls.%04u.%02u.%02u_%02u.%02u.%02u.dmp", kGame.name, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
             t.wSecond);
    HANDLE f = CreateFileW((dir / name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return EXCEPTION_CONTINUE_SEARCH;
    MINIDUMP_EXCEPTION_INFORMATION info{GetCurrentThreadId(), e, FALSE};
    MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f,
                      MINIDUMP_TYPE(MiniDumpWithDataSegs | MiniDumpWithHandleData | MiniDumpWithThreadInfo |
                                    MiniDumpWithUnloadedModules | MiniDumpWithIndirectlyReferencedMemory),
                      e ? &info : nullptr, nullptr, nullptr);
    CloseHandle(f);
    logx::Flush();
    return EXCEPTION_CONTINUE_SEARCH;
#endif
}

#ifndef XBE_RELEASE
void DumpThreads() {
    gpu::g_capture = true;
    for (auto& t : kernel::Threads())
        if (t->ctx) {
            LOGI("thread %X", t->id);
            kernel::LogGuestStack(*t->ctx, 32);
        }
}
#endif

// window thread only
void ApplyNow() {
    InvalidateOutput();
    if (PreparingShaders()) return;
    const Settings s = Snapshot();
    HMONITOR mon = MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    if (g_mode_changed) {
        ChangeDisplaySettingsExW(mi.szDevice, nullptr, nullptr, 0, nullptr);
        g_mode_changed = false;
    }
    Mode out = Output();
    LONG_PTR visible = IsWindowVisible(g_hwnd) ? WS_VISIBLE : 0;  // a window held back for a splash or handover stays so
    DEVMODEW desktop{};
    desktop.dmSize = sizeof(desktop);
    EnumDisplaySettingsW(mi.szDevice, ENUM_REGISTRY_SETTINGS, &desktop);
    // the desktop's own size is no mode change: switching to it anyway blanks the screen for nothing
    if (s.display_mode == DisplayMode::Fullscreen && s.width && s.height &&
        (s.width != desktop.dmPelsWidth || s.height != desktop.dmPelsHeight)) {
        DEVMODEW dm{};
        dm.dmSize = sizeof(dm);
        dm.dmPelsWidth = s.width;
        dm.dmPelsHeight = s.height;
        dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
        g_mode_changed = ChangeDisplaySettingsExW(mi.szDevice, &dm, nullptr, CDS_FULLSCREEN, nullptr) == DISP_CHANGE_SUCCESSFUL;
        GetMonitorInfoW(mon, &mi);
    }
    if (s.display_mode == DisplayMode::Windowed) {
        RECT r{0, 0, LONG(out.width), LONG(out.height)};
        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        int w = r.right - r.left, h = r.bottom - r.top;
        const RECT& a = mi.rcWork;
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | visible);
        SetWindowPos(g_hwnd, HWND_NOTOPMOST, a.left + (a.right - a.left - w) / 2, a.top + (a.bottom - a.top - h) / 2, w, h,
                     SWP_FRAMECHANGED);
    } else {
        const RECT& m = mi.rcMonitor;
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, WS_POPUP | visible);
        SetWindowPos(g_hwnd, HWND_NOTOPMOST, m.left, m.top, m.right - m.left, m.bottom - m.top, SWP_FRAMECHANGED);
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (PreparingShaders()) {
        if (msg == WM_CLOSE || msg == WM_DESTROY) FinishPreparation(1);
        if (msg == kOpenWindow || msg == kApplyDisplay || msg == kSyncInput) return 0;
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    if (msg == WM_SIZE || msg == WM_MOVE || msg == WM_DISPLAYCHANGE) InvalidateOutput();
    bool handled_ui = false;
    {
        std::lock_guard lock(UiLock());
        if (ImGui::GetCurrentContext()) handled_ui = ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp) != 0;
    }
    if (msg == WM_KILLFOCUS || msg == WM_DESTROY) {
        input::SetForeground(false);
        input::SetActive(false);
        if (g_cursor_captured) ClipCursor(nullptr);
        if (g_cursor_hidden) SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        g_cursor_captured = false;
        g_cursor_hidden = false;
    } else SyncInput(hwnd, msg == WM_SIZE || msg == WM_MOVE);
    if (msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP ||
        msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP) {
        RECT r{}; GetClientRect(hwnd, &r);
        const auto old = input::GetPointerSnapshot();
        if (msg == WM_MOUSEMOVE && GetForegroundWindow() == hwnd &&
            old.width == uint32_t(std::max(0L, r.right)) && old.height == uint32_t(std::max(0L, r.bottom)) &&
            (old.x != int16_t(LOWORD(lp)) || old.y != int16_t(HIWORD(lp)))) input::NotePcActivity(true);
        input::PointerPosition(int16_t(LOWORD(lp)), int16_t(HIWORD(lp)),
                               uint32_t(std::max(0L, r.right)), uint32_t(std::max(0L, r.bottom)),
                               msg == WM_MOUSEMOVE && GetForegroundWindow() == hwnd);
    }
    if (msg == WM_SIZE) {
        RECT r{}; GetClientRect(hwnd, &r);
        const auto pointer = input::GetPointerSnapshot();
        input::PointerPosition(pointer.x, pointer.y, uint32_t(std::max(0L, r.right)),
                               uint32_t(std::max(0L, r.bottom)), false);
    }
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP) input::PointerButton(VK_LBUTTON, msg == WM_LBUTTONDOWN);
    if (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP) input::PointerButton(VK_RBUTTON, msg == WM_RBUTTONDOWN);
    if ((msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) && wp == VK_ESCAPE)
        input::PointerButton(VK_ESCAPE, msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN);
    if (msg == WM_MOUSEWHEEL) input::PointerWheel(int16_t(HIWORD(wp)));
    if (GetForegroundWindow() == hwnd && (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN ||
        ((input::GetPointerSnapshot().enabled || !g_menu_pointer.load()) &&
         (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN ||
          msg == WM_XBUTTONDOWN || msg == WM_MOUSEWHEEL)))) input::NotePcActivity();
    if (intptr_t result = 0; kGame.message && kGame.message(hwnd, msg, wp, lp, &result)) return result;
    if (msg == WM_KEYDOWN && wp == VK_F1 && !(lp & (intptr_t(1) << 30))) {
        g_pc_enabled = !g_pc_enabled; SyncInput(hwnd); return 0;
    }
    if (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP)
        input::Key(uint32_t(wp), msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN, (lp & (intptr_t(1) << 30)) != 0,
                   ((GetKeyState(VK_SHIFT) | GetKeyState(VK_CONTROL) | GetKeyState(VK_MENU) |
                     GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) != 0);
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP) input::Key(VK_LBUTTON, msg == WM_LBUTTONDOWN);
    if (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP) input::Key(VK_RBUTTON, msg == WM_RBUTTONDOWN);
    if (msg == WM_MBUTTONDOWN || msg == WM_MBUTTONUP) input::Key(VK_MBUTTON, msg == WM_MBUTTONDOWN);
    if (msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP)
        input::Key(HIWORD(wp) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2, msg == WM_XBUTTONDOWN);
    if (msg == WM_MOUSEWHEEL) input::Wheel(int16_t(HIWORD(wp)));
    if (msg == WM_INPUT) {
        RAWINPUT raw{}; UINT size = sizeof(raw);
        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) == sizeof(raw) &&
            raw.header.dwType == RIM_TYPEMOUSE && !(raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE))
            input::Mouse(raw.data.mouse.lLastX, raw.data.mouse.lLastY);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    if (msg == WM_SETCURSOR && LOWORD(lp) == HTCLIENT) {
        SetCursor(g_cursor_hidden ? nullptr : LoadCursorW(nullptr, IDC_ARROW)); return TRUE;
    }
    if (msg == kSyncInput) return 0;
    if (handled_ui) return 1;
    switch (msg) {
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
            return TRUE;
        case WM_KEYDOWN:
#ifndef XBE_RELEASE
            if (wp == VK_F3) DumpThreads();
#endif
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) {
                // a changed display mode steps aside for the desktop, minimized, and comes back on return; not while
                // handing over to the next instance, which runs in the same mode
                if (g_mode_changed && !kernel::g_relaunching) {
                    MONITORINFOEXW mi{};
                    mi.cbSize = sizeof(mi);
                    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
                    ChangeDisplaySettingsExW(mi.szDevice, nullptr, nullptr, 0, nullptr);
                    g_mode_changed = false;
                    ShowWindow(hwnd, SW_MINIMIZE);
                }
            } else if (const auto s = Snapshot(); s.display_mode == DisplayMode::Fullscreen && s.width && s.height && !g_mode_changed &&
                       IsWindowVisible(hwnd) && !g_apply_posted) {
                // once: restoring the window activates it again from inside the apply, and a second apply switched
                // the mode back and forth, after which presents were not taken for a while (the game stood still
                // until the next alt-tab)
                g_apply_posted = true;
                PostMessageW(hwnd, kApplyDisplay, 0, 0);
            }
            break;
        case kApplyDisplay:
            if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
            ApplyNow();
            g_apply_posted = false;
            return 0;
        case kOpenWindow:
            CloseSplash();
            if (wp) ApplyNow();
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

std::filesystem::path ExeDir() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return std::filesystem::path(p).parent_path();
}

int Instance() {
    static const int n = [] {
        const wchar_t* p = std::wcsstr(GetCommandLineW(), L"--instance");
        return p ? std::max(0, std::min(8, _wtoi(p + 10))) : 0;
    }();
    return n;
}

void* Window() { return g_hwnd; }
bool PreparingShaders() { return g_preparing; }

[[noreturn]] void FinishPreparation(int code) {
    // Only this process's freshly created scratch HDD; player data never mounts here.
    if (!g_preparation_hdd.empty()) {
        std::error_code ec;
        std::filesystem::remove_all(g_preparation_hdd, ec);
    }
    std::fflush(stdout);
    ExitProcess(UINT(code));
}

void SetMenuPointer(bool enabled) {
    g_menu_pointer.store(enabled);
    input::SetMenuMode(enabled);
}

std::recursive_mutex& UiLock() {
    static std::recursive_mutex m;
    return m;
}

void ApplyDisplay() { if (!PreparingShaders()) PostMessageW(g_hwnd, kApplyDisplay, 0, 0); }
void OpenGameWindow(bool apply) { if (!PreparingShaders()) SendMessageW(g_hwnd, kOpenWindow, apply, 0); }

void Pace() {
    using clock = std::chrono::steady_clock;
    static clock::time_point next = clock::now();
    uint32_t cap = Snapshot().fps_cap;
    auto now = clock::now();
    if (!cap) {
        next = now;
    } else {
        auto period = std::chrono::nanoseconds(1000000000ull / cap);
        next += period;
        if (next < now - period) next = now;
        while (clock::now() + std::chrono::milliseconds(2) < next) Sleep(1);
        while (clock::now() < next) std::this_thread::yield();
    }
    input::AdvanceFrame(uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(clock::now().time_since_epoch()).count()));
    PostMessageW(g_hwnd, kSyncInput, 0, 0);
}

}  // namespace app

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR command, int) {
    app::g_preparing = command && std::wcscmp(command, L"--prepare-shaders") == 0;
    SetUnhandledExceptionFilter(app::WriteCrashDump);
    std::signal(SIGABRT, [](int) { app::WriteCrashDump(nullptr); });
    if (app::PreparingShaders()) {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
        int state = app::kGame.prepare ? app::kGame.prepare() : -1;
        if (state != 1) return state == 0 ? 0 : 1;
    }
    timeBeginPeriod(1);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // one log a session: a relaunch into another image carries on its predecessor's
    bool relaunched = std::wcsstr(GetCommandLineW(), L"--relaunched") != nullptr;
    std::string log = app::kGame.log;
    if (app::Instance() > 1) log += "-" + std::to_string(app::Instance());
    logx::Init((app::ExeDir() / "logs").string(), log, relaunched);
    if (!app::PreparingShaders()) {
        app::Load();
        if (app::kGame.init) app::kGame.init();
    }
#ifndef XBE_RELEASE
    if (relaunched && !logx::kVerbose) LOGR("Relaunched: %s", IMAGE_XBE);
    else app::LogSystem();
#else
    if (logx::SessionEnabled()) app::LogSystem();
#endif

    app::GameFiles game;
    if (!app::FindGame(game)) return 1;

    bool splash = !app::PreparingShaders() && app::OpenSplash();
    bool handover = !app::PreparingShaders() && app::StartHandover();

    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = app::WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = app::kGame.name;
    RegisterClassExW(&wc);
    app::g_hwnd = CreateWindowExW(0, wc.lpszClassName, app::kGame.title, WS_POPUP, 0, 0, 1280, 720,
                                  nullptr, nullptr, inst, nullptr);
    if (!app::g_hwnd) return 1;
    // behind a splash the window stays hidden until the game's first frame; handed over, it is set up hidden
    if (handover) {
        app::ApplyNow();
    } else if (!splash && !app::PreparingShaders()) {
        app::ApplyNow();
        ShowWindow(app::g_hwnd, SW_SHOW);
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    // The window thread owns OS cursor visibility; ImGui may draw a software cursor for host UI.
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NoMouseCursorChange;
    ImGui_ImplWin32_Init(app::g_hwnd);

    if (!app::PreparingShaders()) {
        input::Init();
        RAWINPUTDEVICE mouse{0x01, 0x02, 0, app::g_hwnd};
        if (!RegisterRawInputDevices(&mouse, 1, sizeof(mouse))) LOGE("input: raw mouse registration failed (%lu)", GetLastError());
        app::SyncInput(app::g_hwnd);
        if (app::kGame.window) app::kGame.window(app::g_hwnd);
    }
    std::wstring hdd = app::Instance() > 1 ? L"hdd" + std::to_wstring(app::Instance()) : L"hdd";
    auto data = app::ExeDir() / hdd;
    if (app::PreparingShaders()) {
        std::error_code ec;
        auto parent = app::ExeDir() / "cache" / "shader-preparation-hdd";
        std::filesystem::create_directories(parent, ec);
        auto scratch = parent / (std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
        if (ec || !std::filesystem::create_directory(scratch, ec) || ec) return 1;
        app::g_preparation_hdd = data = scratch;
    }
    if (app::Instance())
        SetWindowTextW(app::g_hwnd, (std::wstring(app::kGame.title) + L" [" + std::to_wstring(app::Instance()) + L"]").c_str());
    if (!kernel::Boot(std::move(game.xbe), IMAGE_XBE, game.dir.string(), data.string())) {
        if (app::PreparingShaders()) app::FinishPreparation(1);
        MessageBoxW(app::g_hwnd, L"The game failed to start, see the log in the logs folder.", app::kGame.short_title,
                    MB_ICONERROR);
        return 1;
    }
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (app::PreparingShaders()) app::FinishPreparation(1);
    if (app::g_mode_changed) ChangeDisplaySettingsW(nullptr, 0);
    logx::Flush();
    kernel::Shutdown(0);
}
