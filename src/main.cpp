#include "renderer/renderer.h"
#include <wtsapi32.h>
#include <shellapi.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <string_view>
#include <memory>
#include <vector>

namespace {
struct Handle {
    HANDLE value{};
    ~Handle() { if (value) CloseHandle(value); }
};

struct Screen {
    HWND hwnd{};
    Renderer::Surface surface;
    Handle ready;
    UINT width{}, height{};
    bool resized = true, minimized{}, acquired{}, idleFrame{};
    std::unique_ptr<scene::Scene> simulation;
    scene::Effects effects;

    bool active() const { return simulation && !minimized && width && height; }
    ~Screen() { if (hwnd) DestroyWindow(hwnd); }
};

struct State {
    bool windowed{}, black{}, locked{}, displayOff{};
    bool layoutChanged = true, selectionChanged = true, resetClock = true;
    size_t selected = 0;
    std::vector<std::unique_ptr<Screen>> screens;
    scene::Effects effects;
    static constexpr int defaultExposure = 9;
    int exposure = defaultExposure, colorRate = 0;
    WPARAM held = 0;
    bool adjusted = false;
    WPARAM arrowOwner[4]{};
    uint32_t seed = GetTickCount();
} state;

scene::Effect* effectFor(WPARAM key, scene::Effects& effects = state.effects) {
    switch (key) {
    case 'C': return &effects.comets;
    case 'S': return &effects.stars;
    case 'A': return &effects.aurora;
    case 'F': return &effects.fireworks;
    default: return nullptr;
    }
}

void syncControls() {
    for (auto& screen : state.screens) {
        if (!screen->simulation) continue;
        screen->effects.cometCount = state.effects.cometCount;
        screen->effects.fireworkRateStep = state.effects.fireworkRateStep;
        for (auto key : {'C','S','A','F'}) {
            const auto& input = *effectFor(key);
            auto& effect = *effectFor(key,screen->effects);
            effect.setEnabled(input.enabled);
            effect.exposure = input.exposure;
            effect.speed = input.speed;
        }
    }
}

void resetControls() {
    state.exposure = State::defaultExposure;
    state.colorRate = 0;
    state.effects.cometCount = scene::defaultComets;
    state.effects.fireworkRateStep = 0;
    state.held = 0;
    for (auto key : {'C','S','A','F'}) {
        auto& effect = *effectFor(key);
        effect.setEnabled(true);
        effect.exposure = effect.speed = 0;
    }
}

void setCometCount(int count) {
    state.adjusted = true;
    state.effects.cometCount = std::clamp(count,1,int(scene::maxComets));
    state.effects.comets.setEnabled(true);
    syncControls();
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

LRESULT CALLBACK procedure(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* screen = reinterpret_cast<Screen*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (!screen) return DefWindowProcW(hwnd,msg,w,l);
    switch (msg) {
    case WM_KEYDOWN: {
        if (w >= VK_NUMPAD0 && w <= VK_NUMPAD9) w = '0' + w - VK_NUMPAD0;
        // VK_OEM_PLUS is the same key with or without Shift on US and RU layouts.
        const int step = (w == VK_OEM_PLUS || w == VK_ADD) ? 1 :
                         (w == VK_OEM_MINUS || w == VK_SUBTRACT) ? -1 : 0;
        if (state.held == 'C' && step) {
            setCometCount(int(state.effects.cometCount)+step);
        } else if (state.held == 'F' && step) {
            state.adjusted = true;
            auto& rate = state.effects.fireworkRateStep;
            rate = std::clamp(rate+step,-scene::maxFireworkRateStep,scene::maxFireworkRateStep);
            state.effects.fireworks.setEnabled(true);
            syncControls();
        } else if (w >= '0' && w <= '9') {
            if (l & (1L << 30)) return 0;
            if (state.held == 'C' && w != '0') {
                setCometCount(int(w - '0'));
                return 0;
            }
            if (state.windowed) return 0;
            const size_t number = w - '0';
            if (number <= state.screens.size() && number != state.selected) {
                state.selected = number;
                state.selectionChanged = true;
            }
        } else if (effectFor(w)) {
            if (!(l & (1L << 30))) {
                state.held = w;
                state.adjusted = false;
            }
        } else if (w == 'R') {
            if (!(l & (1L << 30))) { resetControls(); syncControls(); }
        } else if (w == VK_ESCAPE) {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        } else if (w >= VK_LEFT && w <= VK_DOWN) {
            // Releasing the letter first must not redirect key repeats to global controls.
            auto& owner = state.arrowOwner[w - VK_LEFT];
            if (!(l & (1L << 30))) owner = state.held;
            if (owner == state.held) { adjust(w); syncControls(); }
        }
        return 0;
    }
    case WM_KEYUP:
        if (state.held == w && state.held) {
            auto& effect = *effectFor(w);
            if (!state.adjusted) {
                effect.setEnabled(!effect.enabled);
                syncControls();
            }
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

void updateLayout(Renderer& renderer, HINSTANCE instance) {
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
        screen->hwnd = CreateWindowExW(0,L"Noctilume",L"Noctilume",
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
        if (screen.simulation) continue;
        const auto seed = state.seed + 0x9e3779b9u * static_cast<uint32_t>(i);
        screen.simulation = std::make_unique<scene::Scene>(seed);
        screen.effects = state.effects;
        screen.idleFrame = false;
        ShowWindow(screen.hwnd,state.selected || !i ? SW_SHOW : SW_SHOWNOACTIVATE);
    }
    if (state.selected) {
        auto hwnd = state.screens[state.selected-1]->hwnd;
        SetActiveWindow(hwnd);
        for (auto& screen : state.screens) {
            if (screen->hwnd == hwnd || !screen->simulation) continue;
            screen->simulation.reset();
            ShowWindow(screen->hwnd,SW_HIDE);
        }
    }
    state.resetClock = true;
}

void run(Renderer& renderer) {
    using namespace std::chrono;
    using Clock = steady_clock;
    constexpr auto period = nanoseconds(1'000'000'000 / 30);
    Handle timer{CreateWaitableTimerW(nullptr,FALSE,nullptr)};
    if (!timer.value) throw Failure{E_FAIL,L"Create frame timer"};
    static scene::Frame frame; // Fixed particle pool exceeds the default thread stack.
    auto last = Clock::now(), deadline = last, report = last;
    unsigned frames = 0;
    float brightness = std::exp2(state.exposure * .25f);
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
        const bool idle = !state.black && !state.effects.anyEnabled();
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
            deadline = last = report = Clock::now();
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
        const auto delta = now-last;
        const double dt = delta < milliseconds(250) ? duration<double>(delta).count() : 0.;
        const float smoothing = float(1. - std::exp(-dt * 8.));
        const double rate = std::exp2(state.colorRate * .5);
        const float target = std::exp2(state.exposure * .25f);
        brightness = std::lerp(brightness, target, smoothing);
        last = now;
        for (auto& screen : state.screens) {
            if (!needsFrame(*screen)) continue;
            if (!state.black && !idle) {
                screen->simulation->sample(frame,float(screen->width)/screen->height,screen->effects,
                                           brightness,dt,dt*1.5*rate,smoothing);
            }
            renderer.draw(screen->surface,state.black || idle ? nullptr : &frame);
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
            wchar_t line[160];
            swprintf_s(line,L"Noctilume  %.2f fps  %.2f ms/frame  light %.2fx  color %.2fx  comets %u  fireworks %.2fx  seed %u\n",
                       frames/interval,1000.*interval/frames,brightness,rate,
                       state.effects.comets.enabled ? state.effects.cometCount : 0u,
                       state.effects.fireworks.enabled ? state.effects.fireworkRate() : 0.,state.seed);
            OutputDebugStringW(line);
            if (state.windowed) SetWindowTextW(state.screens.front()->hwnd,line);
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
        Renderer renderer;
        updateLayout(renderer,instance);
        const HWND hwnd = state.screens.front()->hwnd;
        WTSRegisterSessionNotification(hwnd,NOTIFY_FOR_THIS_SESSION);
        auto power = RegisterPowerSettingNotification(hwnd,&GUID_CONSOLE_DISPLAY_STATE,DEVICE_NOTIFY_WINDOW_HANDLE);
        run(renderer);
        if (power) UnregisterPowerSettingNotification(power);
        WTSUnRegisterSessionNotification(hwnd);
        state.screens.clear();
        return 0;
    } catch (const Failure& error) {
        wchar_t message[256];
        swprintf_s(message,L"%s (0x%08X)",error.operation,static_cast<unsigned>(error.code));
        MessageBoxW(nullptr,message,L"Noctilume",MB_ICONERROR);
        return 1;
    }
}
