#include "application.h"
#include <wtsapi32.h>
#include <shellapi.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <string_view>
#include <memory>
#include <vector>

namespace runtime {
namespace {
struct Handle {
    HANDLE value{};
    ~Handle() { if (value) CloseHandle(value); }
};

struct Screen {
    HWND hwnd{};
    Graphics::Surface surface;
    Handle ready;
    UINT width{}, height{};
    bool resized = true, minimized{}, acquired{}, idleFrame{};
    std::unique_ptr<View> view;

    bool active() const { return view && !minimized && width && height; }
    ~Screen() { if (hwnd) DestroyWindow(hwnd); }
};

struct State {
    bool help{}, windowed{}, black{}, locked{}, displayOff{};
    bool layoutChanged = true, selectionChanged = true, resetClock = true;
    size_t selected = 0;
    std::vector<std::unique_ptr<Screen>> screens;
    Application* app{};
    const wchar_t* name{};
    uint32_t seed = GetTickCount();
} state;

void options() {
    int count = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!args) throw Failure{E_FAIL,L"Read command line"};
    for (int i = 1; i < count; ++i) {
        const std::wstring_view arg(args[i]);
        if (arg == L"--help" || arg == L"-h") state.help = true;
        else if (arg == L"--windowed") state.windowed = true;
        else if (arg == L"--black") state.black = true;
        else if (arg.starts_with(L"--seed=")) state.seed = wcstoul(args[i]+7,nullptr,10);
        else state.app->option(arg);
    }
    LocalFree(args);
}

int printHelp(std::string_view help) {
    // Keep redirected stdout intact. A GUI launch may need the shell's console.
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!out || out == INVALID_HANDLE_VALUE || GetFileType(out) == FILE_TYPE_UNKNOWN) {
        if (!AttachConsole(ATTACH_PARENT_PROCESS)) return 1;
        out = GetStdHandle(STD_OUTPUT_HANDLE);
    }
    const DWORD size = static_cast<DWORD>(help.size());
    DWORD written = 0;
    return WriteFile(out,help.data(),size,&written,nullptr) && written == size ? 0 : 1;
}

LRESULT CALLBACK procedure(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* screen = reinterpret_cast<Screen*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (!screen) return DefWindowProcW(hwnd,msg,w,l);
    switch (msg) {
    case WM_MOUSEWHEEL:
    case WM_KEYUP:
    case WM_KILLFOCUS:
        state.app->input(msg,w,l);
        return 0;
    case WM_KEYDOWN:
        if (w >= VK_NUMPAD0 && w <= VK_NUMPAD9) w = '0' + w - VK_NUMPAD0;
        if (state.app->input(msg,w,l)) return 0;
        if (w == VK_ESCAPE) {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        } else if (w >= '0' && w <= '9' && !(l & (1L << 30))) {
            if (state.windowed) return 0;
            const size_t number = w - '0';
            if (number <= state.screens.size() && number != state.selected) {
                state.selected = number;
                state.selectionChanged = true;
            }
        }
        return 0;
    case WM_SETCURSOR:
        if (!state.windowed) { SetCursor(nullptr); return TRUE; }
        break;
    case WM_SIZE:
        screen->minimized = w == SIZE_MINIMIZED;
        screen->width = LOWORD(l);
        screen->height = HIWORD(l);
        screen->resized = true;
        return 0;
    case WM_DISPLAYCHANGE:
        if (!state.windowed) state.layoutChanged = true;
        return 0;
    case WM_DPICHANGED:
        if (state.windowed) {
            const RECT r = *reinterpret_cast<RECT*>(l);
            SetWindowPos(hwnd,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE);
        } else state.layoutChanged = true;
        return 0;
    case WM_WTSSESSION_CHANGE:
        if (w == WTS_SESSION_LOCK || w == WTS_SESSION_UNLOCK) {
            state.locked = w == WTS_SESSION_LOCK;
            state.resetClock = true;
        }
        return 0;
    case WM_POWERBROADCAST:
        if (w == PBT_POWERSETTINGCHANGE) {
            const auto* setting = reinterpret_cast<const POWERBROADCAST_SETTING*>(l);
            if (setting->PowerSetting == GUID_CONSOLE_DISPLAY_STATE && setting->DataLength == sizeof(DWORD))
                state.displayOff = setting->Data[0] == 0;
        }
        state.resetClock = true;
        return TRUE;
    case WM_CLOSE:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}

BOOL CALLBACK collectMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM data) {
    MONITORINFO info{sizeof(MONITORINFO)};
    if (GetMonitorInfoW(monitor,&info))
        reinterpret_cast<std::vector<MONITORINFO>*>(data)->push_back(info);
    return TRUE;
}

void updateLayout(Graphics& renderer, HINSTANCE instance) {
    state.layoutChanged = false;
    std::vector<MONITORINFO> monitors;
    if (state.windowed) monitors.resize(1);
    else {
        if (!EnumDisplayMonitors(nullptr,nullptr,collectMonitor,reinterpret_cast<LPARAM>(&monitors))
            || monitors.empty()) throw Failure{E_FAIL,L"Enumerate displays"};
        std::sort(monitors.begin(),monitors.end(),[](const auto& a, const auto& b) {
            if (a.dwFlags != b.dwFlags) return (a.dwFlags & MONITORINFOF_PRIMARY) != 0;
            if (a.rcMonitor.left != b.rcMonitor.left) return a.rcMonitor.left < b.rcMonitor.left;
            return a.rcMonitor.top < b.rcMonitor.top;
        });
    }
    state.screens.resize(monitors.size());
    for (size_t i = 0; i < monitors.size(); ++i) {
        const RECT r = monitors[i].rcMonitor;
        auto& screen = state.screens[i];
        if (screen) {
            SetWindowPos(screen->hwnd,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,
                         SWP_NOZORDER|SWP_NOACTIVATE);
            continue;
        }
        screen = std::make_unique<Screen>();
        screen->hwnd = CreateWindowExW(0,state.name,state.name,
            state.windowed ? WS_OVERLAPPEDWINDOW : WS_POPUP,
            state.windowed ? CW_USEDEFAULT : r.left,state.windowed ? CW_USEDEFAULT : r.top,
            state.windowed ? 1280 : r.right-r.left,state.windowed ? 720 : r.bottom-r.top,
            nullptr,nullptr,instance,screen.get());
        if (!screen->hwnd) throw Failure{HRESULT_FROM_WIN32(GetLastError()),L"Create window"};
        renderer.attach(screen->surface,screen->hwnd);
        screen->ready.value = screen->surface.latency();
        if (!screen->ready.value) throw Failure{E_FAIL,L"Get frame latency handle"};
    }
    if (state.selected > monitors.size()) state.selected = 0;
    state.selectionChanged = true;
}

void selectScreens() {
    state.selectionChanged = false;
    // Activate the destination before hiding the current keyboard focus.
    for (size_t i = 0; i < state.screens.size(); ++i) {
        if (state.selected && state.selected != i+1) continue;
        auto& screen = *state.screens[i];
        if (screen.view) continue;
        const auto seed = state.seed + 0x9e3779b9u * static_cast<uint32_t>(i);
        screen.view = state.app->createView(seed);
        screen.idleFrame = false;
        ShowWindow(screen.hwnd,state.selected || !i ? SW_SHOW : SW_SHOWNOACTIVATE);
    }
    if (state.selected) {
        auto hwnd = state.screens[state.selected-1]->hwnd;
        SetActiveWindow(hwnd);
        for (auto& screen : state.screens) {
            if (screen->hwnd == hwnd || !screen->view) continue;
            screen->view.reset();
            ShowWindow(screen->hwnd,SW_HIDE);
        }
    }
    state.resetClock = true;
}

void frameLoop(Graphics& renderer) {
    using namespace std::chrono;
    using Clock = steady_clock;
    constexpr auto period = nanoseconds(1'000'000'000 / 30);
    Handle timer{CreateWaitableTimerW(nullptr,FALSE,nullptr)};
    if (!timer.value) throw Failure{E_FAIL,L"Create frame timer"};
    auto lastFrame = Clock::now(), deadline = lastFrame, report = lastFrame;
    unsigned frames = 0;
    bool due = true;
    for (;;) {
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if (msg.message == WM_QUIT) return;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (state.layoutChanged) updateLayout(renderer,GetModuleHandleW(nullptr));
        if (state.selectionChanged) selectScreens();
        // Keep --black running as a presentation benchmark even with all effects off.
        const bool idle = !state.black && state.app->idle();
        auto needsFrame = [idle](const Screen& screen) {
            return screen.active() && (!idle || !screen.idleFrame || screen.resized);
        };
        bool pending = false;
        if (!state.locked && !state.displayOff) {
            for (auto& screen : state.screens) {
                if (!needsFrame(*screen)) continue;
                pending = true;
                if (screen->resized) {
                    renderer.resize(screen->surface,screen->width,screen->height);
                    screen->resized = screen->idleFrame = false;
                }
            }
        }
        if (!pending) {
            state.resetClock = true;
            MsgWaitForMultipleObjectsEx(0,nullptr,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            continue;
        }
        if (state.resetClock) {
            deadline = lastFrame = report = Clock::now();
            frames = 0;
            due = true;
            state.resetClock = false;
        }
        // A message can interrupt the waits. Keep acquired slots until Present.
        bool interrupted = false;
        for (auto& screen : state.screens) {
            if (!needsFrame(*screen) || (due && screen->acquired)) continue;
            const HANDLE event = due ? screen->ready.value : timer.value;
            const DWORD result = MsgWaitForMultipleObjectsEx(1,&event,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if (result == WAIT_FAILED) throw Failure{HRESULT_FROM_WIN32(GetLastError()),L"Wait for frame"};
            if (result != WAIT_OBJECT_0) { interrupted = true; break; }
            if (!due) { due = true; interrupted = true; break; }
            screen->acquired = true;
        }
        if (interrupted) continue;

        const auto now = Clock::now();
        const auto delta = now-lastFrame;
        const double dt = delta < milliseconds(250) ? duration<double>(delta).count() : 0.;
        state.app->beginFrame(dt);
        lastFrame = now;
        for (auto& screen : state.screens) {
            if (!needsFrame(*screen)) continue;
            renderer.begin(screen->surface);
            if (!state.black && !idle)
                screen->view->draw(screen->surface,float(screen->width)/screen->height,dt);
            renderer.present(screen->surface);
            screen->acquired = false;
            screen->idleFrame = idle;
        }
        if (idle) {
            state.resetClock = true;
            continue;
        }
        ++frames;
        const double interval = duration<double>(now-report).count();
        if (interval >= 5.) {
            state.app->report(state.windowed ? state.screens.front()->hwnd : nullptr,
                              state.seed,frames/interval);
            frames = 0;
            report = now;
        }
        deadline += period;
        const auto end = Clock::now();
        if (deadline <= end) deadline = end + period;
        LARGE_INTEGER delay{};
        delay.QuadPart = -std::max<LONGLONG>(1,duration_cast<nanoseconds>(deadline-end).count()/100);
        if (!SetWaitableTimer(timer.value,&delay,0,nullptr,nullptr,FALSE))
            throw Failure{HRESULT_FROM_WIN32(GetLastError()),L"Schedule frame"};
        due = false;
    }
}
}

void syncViews() {
    for (auto& screen : state.screens)
        if (screen && screen->view) screen->view->syncControls();
}

int run(HINSTANCE instance, Application& app, const wchar_t* name, std::string_view help) {
    state.app = &app;
    state.name = name;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try {
        options();
        if (state.help) return printHelp(help);
        WNDCLASSW wc{};
        wc.lpfnWndProc = procedure;
        wc.hInstance = instance;
        wc.lpszClassName = state.name;
        wc.hCursor = LoadCursorW(nullptr,IDC_ARROW);
        wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        if (!RegisterClassW(&wc)) throw Failure{HRESULT_FROM_WIN32(GetLastError()),L"Register window"};
        auto& renderer = app.initialize();
        updateLayout(renderer,instance);
        const HWND hwnd = state.screens.front()->hwnd;
        WTSRegisterSessionNotification(hwnd,NOTIFY_FOR_THIS_SESSION);
        auto power = RegisterPowerSettingNotification(hwnd,&GUID_CONSOLE_DISPLAY_STATE,DEVICE_NOTIFY_WINDOW_HANDLE);
        frameLoop(renderer);
        if (power) UnregisterPowerSettingNotification(power);
        WTSUnRegisterSessionNotification(hwnd);
        state.screens.clear();
        return 0;
    } catch (const Failure& error) {
        state.screens.clear();
        wchar_t message[256];
        swprintf_s(message,L"%s (0x%08X)",error.operation,static_cast<unsigned>(error.code));
        MessageBoxW(nullptr,message,state.name,MB_ICONERROR);
        return 1;
    }
}

}
