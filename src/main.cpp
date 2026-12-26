#include "runtime/application.h"
#include "renderer/renderer.h"
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <optional>

namespace {
struct State {
    scene::Effects effects;
    static constexpr int defaultExposure = 9;
    int exposure = defaultExposure, colorRate = 0;
    int wheelRemainder = 0;
    WPARAM held = 0;
    bool adjusted = false;
    WPARAM arrowOwner[4]{};
    WPARAM stepOwner[4]{};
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

struct Noctilume;
struct NoctilumeView final : runtime::View {
    scene::Scene simulation;
    scene::Effects effects = state.effects;
    Noctilume& app;
    NoctilumeView(uint32_t seed, Noctilume& owner) : simulation(seed), app(owner) {}
    void draw(Graphics::Surface& surface, float aspect, double dt) override;
    void syncControls() override {
        effects.cometCount = state.effects.cometCount;
        effects.fireworkRateStep = state.effects.fireworkRateStep;
        effects.blackHoles = state.effects.blackHoles;
        effects.collapseStep = state.effects.collapseStep;
        effects.tracking = state.effects.tracking;
        effects.zoomStep = state.effects.zoomStep;
        effects.cameraReset = state.effects.cameraReset;
        for (auto key : {'C','S','A','F'}) {
            const auto& input = *effectFor(key);
            auto& effect = *effectFor(key,effects);
            effect.setEnabled(input.enabled);
            effect.exposure = input.exposure;
            effect.speed = input.speed;
        }
    }
};

void adjustZoom(int steps) {
    auto& zoom = state.effects.zoomStep;
    const int next = std::clamp(zoom + steps,-scene::Effects::zoomSteps,0);
    if (zoom == next) return;
    zoom = next;
    runtime::syncViews();
}

void resetControls() {
    state.exposure = State::defaultExposure;
    state.colorRate = 0;
    state.effects.cometCount = scene::defaultComets;
    state.effects.fireworkRateStep = 0;
    state.effects.blackHoles = true;
    state.effects.collapseStep = 0;
    state.effects.tracking = false;
    state.effects.zoomStep = 0;
    state.wheelRemainder = 0;
    ++state.effects.cameraReset;
    state.held = 0;
    for (auto key : {'C','S','A','F'}) {
        auto& effect = *effectFor(key);
        effect.setEnabled(true);
        effect.exposure = 0;
        effect.speed = key == 'C' ? scene::Effects::defaultCometSpeed : 0;
    }
}

void setCometCount(int count) {
    state.adjusted = true;
    state.effects.cometCount = std::clamp(count,1,int(scene::maxComets));
    state.effects.comets.setEnabled(true);
    runtime::syncViews();
}

void adjust(WPARAM arrow) {
    if (state.held == 'B') {
        state.adjusted = true;
        if (arrow == VK_RIGHT || arrow == VK_LEFT) {
            auto& step = state.effects.collapseStep;
            step = std::clamp(step + (arrow == VK_RIGHT ? 1 : -1),
                              -scene::Effects::maxCollapseStep, scene::Effects::maxCollapseStep);
        }
        return;
    }
    auto* effect = effectFor(state.held);
    if (effect) state.adjusted = true;
    if (arrow == VK_UP || arrow == VK_DOWN) {
        auto& level = effect ? effect->exposure : state.exposure;
        level = std::clamp(level + (arrow == VK_UP ? 1 : -1), effect ? -16 : -12, effect ? 16 : 24);
    } else {
        auto& rate = effect ? effect->speed : state.colorRate;
        const int maximum = effect == &state.effects.comets ? scene::Effects::maxCometSpeed : effect ? 12 : 8;
        rate = std::clamp(rate + (arrow == VK_RIGHT ? 1 : -1), effect ? -12 : -6, maximum);
    }
}

constexpr char help[] =
        "Noctilume.exe [options]\r\n"
        "\r\nOptions\r\n"
        "  -h, --help          Show this help and exit\r\n"
        "  --windowed          Open a resizable window instead of fullscreen\r\n"
        "  --seed=N            Set a decimal 32-bit seed (example: --seed=42)\r\n"
        "  --aurora            Keep both aurora layers at full strength\r\n"
        "  --black             Present black frames for benchmarking\r\n"
        "\r\nCamera and display\r\n"
        "  T                   Toggle comet group tracking\r\n"
        "  + / - or wheel      Zoom in / out (0.3x to 1x)\r\n"
        "  Home                Return to 1x zoom\r\n"
        "  1-9 / 0             Show one display / all displays (fullscreen only)\r\n"
        "\r\nEffects\r\n"
        "  Tap C, S, A or F    Toggle comets, stars, aurora or fireworks\r\n"
        "  Hold one of these keys and press:\r\n"
        "    Up / Down         Brighten / dim that effect\r\n"
        "    Right / Left      Speed up / slow down that effect\r\n"
        "  Hold C with 1-9     Set the comet count directly\r\n"
        "  Hold C with + or -  Raise / lower the comet count (1 to 100)\r\n"
        "  Hold F with + or -  Raise / lower the scheduled firework rate (0.25x to 4x)\r\n"
        "  Tap B               Toggle black holes, collisions and mass transfer\r\n"
        "  Hold B with +/- or Right/Left  Raise / lower the collapse threshold\r\n"
        "\r\nGlobal controls\r\n"
        "  Up / Down           Brighten / dim the scene\r\n"
        "  Right / Left        Speed up / slow down palette changes\r\n"
        "  R                   Reset camera and effects to defaults\r\n"
        "  Esc                 Exit\r\n";

struct Noctilume final : runtime::Application {
    std::optional<Renderer> renderer;
    float brightness = std::exp2(state.exposure * .25f), smoothing{};
    double rate = 1.;
    unsigned comets{}, targetComets{}, holes{};

    Graphics& initialize() override { return renderer.emplace(); }
    std::unique_ptr<runtime::View> createView(uint32_t seed) override {
        return std::make_unique<NoctilumeView>(seed,*this);
    }
    void option(std::wstring_view arg) override {
        if (arg == L"--aurora") state.effects.fullAurora = true;
    }
    bool idle() const override { return !state.effects.anyEnabled(); }
    bool input(UINT msg, WPARAM w, LPARAM l) override;
    void beginFrame(double dt) override {
        smoothing = float(1. - std::exp(-dt * 8.));
        rate = std::exp2(state.colorRate * .5);
        brightness = std::lerp(brightness,std::exp2(state.exposure * .25f),smoothing);
        comets = targetComets = holes = 0;
    }
    void report(HWND window, uint32_t seed, double fps) override {
        wchar_t line[224];
        swprintf_s(line,L"Noctilume  %ls  zoom %.2fx  %.2f fps  %.2f ms/frame  light %.2fx  color %.2fx  comets %u/%u  holes %u  fireworks %.2fx  BH %ls%.2f  seed %u\n",
                   state.effects.tracking ? L"tracking" : L"fixed",state.effects.targetZoom(),
                   fps,1000./fps,brightness,rate,
                   comets,targetComets,holes,
                   state.effects.fireworks.enabled ? state.effects.fireworkRate() : 0.,
                   state.effects.blackHoles ? L"" : L"off ",state.effects.collapseMass(),seed);
        OutputDebugStringW(line);
        if (window) SetWindowTextW(window,line);
    }
};

void NoctilumeView::draw(Graphics::Surface& surface, float aspect, double dt) {
    // All displays reuse this pool, which exceeds the default thread stack.
    static scene::Frame frame;
    simulation.sample(frame,aspect,effects,app.brightness,dt,dt*1.5*app.rate,app.smoothing);
    app.renderer->draw(surface,frame);
    if (effects.comets.enabled) {
        app.comets += simulation.cometCount();
        app.targetComets += effects.cometCount;
        app.holes += simulation.blackHoleCount();
    }
}

bool Noctilume::input(UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_MOUSEWHEEL: {
        // High-resolution wheels can send a fraction of a notch per message.
        const int delta = state.wheelRemainder + GET_WHEEL_DELTA_WPARAM(w);
        state.wheelRemainder = delta % WHEEL_DELTA;
        adjustZoom(delta / WHEEL_DELTA);
        return true;
    }
    case WM_KEYDOWN: {
        // VK_OEM_PLUS is the same key with or without Shift on US and RU layouts.
        const int step = (w == VK_OEM_PLUS || w == VK_ADD) ? 1 :
                         (w == VK_OEM_MINUS || w == VK_SUBTRACT) ? -1 : 0;
        if (step) {
            // Releasing C or F while holding +/- must not start zooming.
            const int index = (w == VK_ADD || w == VK_SUBTRACT ? 2 : 0) + (step < 0);
            auto& owner = state.stepOwner[index];
            if (!(l & (1L << 30))) owner = state.held;
            if (owner != state.held) return true;
            if (owner == 'C') {
                setCometCount(int(state.effects.cometCount)+step);
            } else if (owner == 'F') {
                state.adjusted = true;
                auto& fireworkRate = state.effects.fireworkRateStep;
                fireworkRate = std::clamp(fireworkRate+step,-scene::maxFireworkRateStep,scene::maxFireworkRateStep);
                state.effects.fireworks.setEnabled(true);
                runtime::syncViews();
            } else if (owner == 'B') {
                state.adjusted = true;
                auto& threshold = state.effects.collapseStep;
                threshold = std::clamp(threshold+step,-scene::Effects::maxCollapseStep,
                                       scene::Effects::maxCollapseStep);
                runtime::syncViews();
            } else if (!owner) {
                adjustZoom(step);
            }
        } else if (w == 'T' || w == VK_HOME) {
            if (l & (1L << 30)) return true;
            if (w == 'T') state.effects.tracking = !state.effects.tracking;
            else {
                state.effects.zoomStep = 0;
                state.wheelRemainder = 0;
            }
            runtime::syncViews();
        } else if (w >= '0' && w <= '9') {
            if (l & (1L << 30)) return true;
            if (state.held == 'C' && w != '0') {
                setCometCount(int(w - '0'));
                return true;
            }
            return false;
        } else if (effectFor(w) || w == 'B') {
            if (!(l & (1L << 30))) {
                state.held = w;
                state.adjusted = false;
            }
        } else if (w == 'R') {
            if (!(l & (1L << 30))) { resetControls(); runtime::syncViews(); }
        } else if (w >= VK_LEFT && w <= VK_DOWN) {
            // Releasing the letter first must not redirect key repeats to global controls.
            auto& owner = state.arrowOwner[w - VK_LEFT];
            if (!(l & (1L << 30))) owner = state.held;
            if (owner == state.held) { adjust(w); runtime::syncViews(); }
        } else return false;
        return true;
    }
    case WM_KEYUP:
        if (state.held == w && state.held) {
            if (!state.adjusted) {
                if (w == 'B') state.effects.blackHoles = !state.effects.blackHoles;
                else {
                    auto& effect = *effectFor(w);
                    effect.setEnabled(!effect.enabled);
                }
                runtime::syncViews();
            }
            state.held = 0;
        }
        return true;
    case WM_KILLFOCUS:
        state.held = 0;
        state.wheelRemainder = 0;
        return true;
    }
    return false;
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int) {
    Noctilume app;
    return runtime::run(instance,app,L"Noctilume",help);
}
