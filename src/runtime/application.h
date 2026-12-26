#pragma once
#include "graphics.h"
#include <cstdint>
#include <memory>
#include <string_view>

namespace runtime {

// One view per selected display. All views draw serially on the main thread.
struct View {
    virtual ~View() = default;
    virtual void syncControls() {}
    virtual void draw(Graphics::Surface& surface, float aspect, double dt) = 0;
};

struct Application {
    virtual ~Application() = default;
    virtual Graphics& initialize() = 0;
    virtual std::unique_ptr<View> createView(uint32_t seed) = 0;
    virtual void option(std::wstring_view) {}
    // Return true to consume a key before the default display shortcuts.
    virtual bool input(UINT, WPARAM, LPARAM) { return false; }
    virtual bool idle() const { return false; }
    virtual void beginFrame(double) {}
    virtual void report(HWND, uint32_t, double) {}
};

// Propagate control changes immediately, including toggles between frames.
void syncViews();
int run(HINSTANCE instance, Application& app, const wchar_t* name, std::string_view help);

}
