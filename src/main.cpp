#include "renderer/renderer.h"
#include <wtsapi32.h>
#include <shellapi.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <string_view>

namespace {
struct State {
    bool windowed{}, black{}, locked{}, displayOff{}, minimized{};
    scene::Effects effects;
    int exposure = 9, colorRate = 0;
    bool resized = true, resetClock = true;
    UINT width{}, height{};
    uint32_t seed = GetTickCount();
    bool paused() const { return locked || displayOff || minimized || !width || !height; }
} state;

void options() {
    int count = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!args) throw Failure{E_FAIL,L"Read command line"};
    for (int i = 1; i < count; ++i) {
        const std::wstring_view arg(args[i]);
        if (arg == L"--windowed") state.windowed = true;
        else if (arg == L"--black") state.black = true;
        else if (arg == L"--aurora") state.effects.fullAurora = true;
        else if (arg.starts_with(L"--seed=")) state.seed = wcstoul(args[i]+7,nullptr,10);
    }
    LocalFree(args);
}

RECT monitorRect(HWND hwnd) {
    MONITORINFO info{sizeof(MONITORINFO)};
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTOPRIMARY), &info))
        return {0,0,GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN)};
    return info.rcMonitor;
}

LRESULT CALLBACK procedure(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_KEYDOWN:
        switch (w) {
        case 'C': case 'S': case 'A': case 'F':
            if (l & (1L << 30)) break; // Ignore auto-repeat for toggles only.
            if (w == 'C') state.effects.comets = !state.effects.comets;
            if (w == 'S') state.effects.stars = !state.effects.stars;
            if (w == 'A') state.effects.aurora = !state.effects.aurora;
            if (w == 'F') state.effects.fireworks = !state.effects.fireworks;
            break;
        case VK_ESCAPE: PostMessageW(hwnd, WM_CLOSE, 0, 0); break;
        case VK_UP: state.exposure = std::min(24, state.exposure + 1); break;
        case VK_DOWN: state.exposure = std::max(-12, state.exposure - 1); break;
        case VK_RIGHT: state.colorRate = std::min(8, state.colorRate + 1); break;
        case VK_LEFT: state.colorRate = std::max(-6, state.colorRate - 1); break;
        }

        return 0;
    case WM_SETCURSOR:
        if (!state.windowed) { SetCursor(nullptr); return TRUE; }
        break;
    case WM_SIZE:
        state.minimized = w == SIZE_MINIMIZED;
        state.width = LOWORD(l);
        state.height = HIWORD(l);
        state.resized = true;
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
        if (!state.windowed || msg == WM_DPICHANGED) {
            const RECT r = state.windowed ? *reinterpret_cast<RECT*>(l) : monitorRect(hwnd);
            SetWindowPos(hwnd,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE);
        }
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
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}

struct Handle {
    HANDLE value;
    ~Handle() { if (value) CloseHandle(value); }
};

void run(HWND hwnd) {
    using namespace std::chrono;
    using Clock = steady_clock;
    constexpr auto period = nanoseconds(1'000'000'000 / 30);
    Renderer renderer(hwnd);
    Handle ready{renderer.latency()}, timer{CreateWaitableTimerW(nullptr,FALSE,nullptr)};
    if (!ready.value || !timer.value) throw Failure{E_FAIL,L"Create frame wait handles"};
    scene::Scene simulation(state.seed);
    static scene::Frame frame; // Fixed particle pool exceeds the default thread stack.
    auto last = Clock::now(), deadline = last, report = last;
    unsigned frames = 0;
    double elapsed = 0, colorTime = 0;
    float brightness = std::exp2(state.exposure * .25f);
    bool due = true;
    ShowWindow(hwnd,SW_SHOW);
    for (;;) {
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if (msg.message == WM_QUIT) return;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (state.paused()) {
            state.resetClock = true;
            MsgWaitForMultipleObjectsEx(0,nullptr,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            continue;
        }
        if (state.resized) {
            renderer.resize(state.width,state.height);
            state.resized = false;
        }
        if (state.resetClock) {
            deadline = last = report = Clock::now();
            frames = 0;
            due = true;
            state.resetClock = false;
        }
        // Wait for the FPS deadline, then for DXGI back pressure. Both waits pump messages.
        const HANDLE event = due ? ready.value : timer.value;
        const DWORD result = MsgWaitForMultipleObjectsEx(1,&event,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if (result == WAIT_FAILED) throw Failure{HRESULT_FROM_WIN32(GetLastError()),L"Wait for frame"};
        if (result != WAIT_OBJECT_0) continue;
        if (!due) { due = true; continue; }

        const auto now = Clock::now();
        const auto delta = now-last;
        const double dt = delta < milliseconds(250) ? duration<double>(delta).count() : 0.;
        elapsed += dt;
        const double rate = std::exp2(state.colorRate * .5);
        colorTime += dt * 1.5 * rate;
        const float target = std::exp2(state.exposure * .25f);
        brightness = std::lerp(brightness, target, float(1. - std::exp(-dt * 8.)));
        last = now;
        if (!state.black) simulation.sample(frame,elapsed,float(state.width)/state.height,
                                            state.effects,brightness,colorTime);
        renderer.draw(state.black ? nullptr : &frame);
        ++frames;
        const double interval = duration<double>(now-report).count();
        if (interval >= 5.) {
            wchar_t line[160];
            swprintf_s(line,L"Noctilume  %.2f fps  %.2f ms/frame  light %.2fx  color %.2fx  seed %u\n",
                       frames/interval,1000.*interval/frames,brightness,rate,state.seed);
            OutputDebugStringW(line);
            if (state.windowed) SetWindowTextW(hwnd,line);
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

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try {
        options();
        WNDCLASSW wc{};
        wc.lpfnWndProc = procedure;
        wc.hInstance = instance;
        wc.lpszClassName = L"Noctilume";
        wc.hCursor = LoadCursorW(nullptr,IDC_ARROW);
        wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        if (!RegisterClassW(&wc)) throw Failure{HRESULT_FROM_WIN32(GetLastError()),L"Register window"};
        const auto r = monitorRect(nullptr);
        const HWND hwnd = CreateWindowExW(0,wc.lpszClassName,L"Noctilume",
            state.windowed ? WS_OVERLAPPEDWINDOW : WS_POPUP,
            state.windowed ? CW_USEDEFAULT : r.left,state.windowed ? CW_USEDEFAULT : r.top,
            state.windowed ? 1280 : r.right-r.left,state.windowed ? 720 : r.bottom-r.top,
            nullptr,nullptr,instance,nullptr);
        if (!hwnd) throw Failure{HRESULT_FROM_WIN32(GetLastError()),L"Create window"};
        WTSRegisterSessionNotification(hwnd,NOTIFY_FOR_THIS_SESSION);
        auto power = RegisterPowerSettingNotification(hwnd,&GUID_CONSOLE_DISPLAY_STATE,DEVICE_NOTIFY_WINDOW_HANDLE);
        run(hwnd);
        if (power) UnregisterPowerSettingNotification(power);
        return 0;
    } catch (const Failure& error) {
        wchar_t message[256];
        swprintf_s(message,L"%s (0x%08X)",error.operation,static_cast<unsigned>(error.code));
        MessageBoxW(nullptr,message,L"Noctilume",MB_ICONERROR);
        return 1;
    }
}
