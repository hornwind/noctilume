#include "renderer.h"
#include "runtime/application.h"
#include <cstdlib>

namespace {
constexpr char help[] = R"(Waves - a flight along a bioluminescent shore

Waves.exe [--windowed] [--seed=N] [--time=N] [--black]
  --windowed    Open a resizable window
  --seed=N      Choose a repeatable coast (decimal 32-bit seed)
  --time=N      Start N seconds into the flight
  --black       Present black frames for power comparisons
  --help, -h    Print this help and exit

Escape exits. In fullscreen, 1-9 select a display and 0 restores all displays.
)";

struct Flight final : runtime::View {
    Coast& coast;
    Coast::ViewState state;
    uint32_t seed;
    double seconds;

    Flight(Coast& renderer, uint32_t seedValue, double start)
        : coast(renderer), seed(seedValue), seconds(start) {}

    void draw(Graphics::Surface& target, float aspect, double dt) override {
        seconds += dt;
        coast.draw(target,state,aspect,seconds,seed);
    }
};

struct Waves final : runtime::Application {
    std::unique_ptr<Coast> coast;
    double start = 0;

    void option(std::wstring_view arg) override {
        if (arg.starts_with(L"--time=")) start = wcstoul(arg.data()+7,nullptr,10);
    }
    Graphics& initialize() override {
        coast = std::make_unique<Coast>();
        return *coast;
    }
    std::unique_ptr<runtime::View> createView(uint32_t seed) override {
        return std::make_unique<Flight>(*coast,seed,start);
    }
};
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int) {
    Waves app;
    return runtime::run(instance,app,L"Waves",help);
}
