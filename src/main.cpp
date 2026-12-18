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
    static constexpr int defaultExposure = 9;
    int exposure = defaultExposure, colorRate = 0;
    WPARAM held = 0;
    bool adjusted = false;
    WPARAM arrowOwner[4]{};
    bool resized = true, resetClock = true;
    UINT width{}, height{};
    uint32_t seed = GetTickCount();
    bool paused() const { return locked || displayOff || minimized || !width || !height; }
} state;

scene::Effect* effectFor(WPARAM key) {
    switch (key) {
    case 'C': return &state.effects.comets;
    case 'S': return &state.effects.stars;
    case 'A': return &state.effects.aurora;
    case 'F': return &state.effects.fireworks;
    default: return nullptr;
    }
}

void resetControls() {
    state.exposure = State::defaultExposure;
    state.colorRate = 0;
    state.held = 0;
    for (auto key : {'C','S','A','F'}) {
        auto& effect = *effectFor(key);
        effect.setEnabled(true);
        effect.exposure = effect.speed = 0;
    }
}

void adjust(WPARAM arrow) {
    auto* effect = effectFor(state.held);
    if (effect) state.adjusted = true;
    if (arrow == VK_UP || arrow == VK_DOWN) {
        auto& level = effect ? effect->exposure : state.exposure;
        level = std::clamp(level + (arrow == VK_UP ? 1 : -1), effect ? -16 : -12, effect ? 16 : 24);
    } else {
        auto& rate = effect ? effect->speed : state.colorRate;
        rate = std::clamp(rate + (arrow == VK_RIGHT ? 1 : -1), effect ? -12 : -6, effect ? 12 : 8);
    }
}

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
        if (effectFor(w)) {
            if (!(l & (1L << 30))) {
                state.held = w;
                state.adjusted = false;
            }
        } else if (w == 'R') {
            if (!(l & (1L << 30))) resetControls();
        } else if (w == VK_ESCAPE) {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        } else if (w >= VK_LEFT && w <= VK_DOWN) {
            // Releasing the letter first must not redirect key repeats to global controls.
            auto& owner = state.arrowOwner[w - VK_LEFT];
            if (!(l & (1L << 30))) owner = state.held;
            if (owner == state.held) adjust(w);
        }
        return 0;
    case WM_KEYUP:
        if (state.held == w && state.held) {
            auto& effect = *effectFor(w);
            if (!state.adjusted) effect.setEnabled(!effect.enabled);
            state.held = 0;
        }
        return 0;
    case WM_KILLFOCUS:
        state.held = 0;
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
    bool idleFramePresented = false;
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
        // Keep --black running as a presentation benchmark even with all effects off.
        const bool idle = !state.black && !state.effects.anyEnabled();
        if (state.paused() || (idle && idleFramePresented && !state.resized)) {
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
        const float smoothing = float(1. - std::exp(-dt * 8.));
        const double rate = std::exp2(state.colorRate * .5);
        const float target = std::exp2(state.exposure * .25f);
        brightness = std::lerp(brightness, target, smoothing);
        last = now;
        if (!state.black && !idle) {
            simulation.sample(frame,float(state.width)/state.height,state.effects,
                              brightness,dt,dt*1.5*rate,smoothing);
        }
        renderer.draw(state.black || idle ? nullptr : &frame);
        idleFramePresented = idle;
        if (idle) {
            state.resetClock = true;
            continue;
        }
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
