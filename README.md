# Noctilume

Noctilume is a silent ambient animation for Windows 11. Three comets orbit one another beneath drifting auroras, stars and fireworks. This working prototype generates the scene in real time.

## Quick start

On a [compatible Intel integrated GPU](#requirements), run `Noctilume.exe` for borderless fullscreen on every active display. In Windows, choose **Extend** to give each monitor its own animation. Duplicated displays share one image. Press **Escape** to exit. Use `--windowed` for a single resizable window with frame statistics and the seed in its title.

The built executable embeds its shaders and uses the static C++ runtime. It can run independently on a compatible machine.

## Keyboard controls

All four effects start enabled. Tap an effect key to toggle it on release. Hold it while pressing arrows to adjust that effect without toggling it.

| Key | Tap | Hold + Up / Down | Hold + Right / Left |
| --- | --- | --- | --- |
| C | Comets | Brighten / dim | Faster / slower motion |
| S | Stars and supernovae | Brighten / dim | Faster / slower evolution |
| A | Aurora | Brighten / dim | Faster / slower drift |
| F | Fireworks | Brighten / dim | Faster / slower effects and scheduling |

Per-effect brightness ranges from 1/16x to 16x and speed from 1/8x to 8x. Adjustments use quarter-stop steps.

| Key | Action |
| --- | --- |
| 1–9 | Show only the selected display and reveal the desktop on the others |
| 0 | Show all displays |
| Up / Down | Increase / decrease global brightness from 0.125x to 64x |
| Right / Left | Speed up / slow down global palette transitions from 0.125x to 16x |
| R | Enable all effects and restore default brightness, speeds and palette rate |
| Escape | Exit |

In fullscreen, use the number row or the numeric keypad with Num Lock on. **1** selects the Windows primary display. The remaining displays are numbered from left to right, then top to bottom for equal left edges. Missing numbers are ignored. Hidden scenes stop updating and restart from the beginning with the same seed when shown again. A scene that stays visible keeps running. Effect controls apply to all scenes.

Plain arrows do not change motion. The default global brightness is about 4.76x linear intensity. At the default palette rate, a transition takes 60 seconds. Disabling an effect stops its simulation. Enabling it again starts it from the beginning with its saved brightness and speed. Reset keeps active effects running and restarts disabled effects with default settings. With all effects off, the app presents one black frame and waits for input. The `--black` benchmark continues presenting frames. Settings do not persist between launches.

## Command line

```bat
Noctilume.exe --windowed --seed=42
Noctilume.exe --aurora
Noctilume.exe --black
```

| Option | Behavior |
| --- | --- |
| `--windowed` | Open a resizable window |
| `--seed=42` | Set a decimal 32-bit seed |
| `--aurora` | Keep both aurora layers at full overall strength while local waves continue |
| `--black` | Clear and present black frames with effects disabled |

The primary display uses the supplied seed. Each additional display derives a distinct seed from its position in the display order. The default seed comes from the system tick count. Supply the same seed to reproduce the initial composition and seeded event choices.

## Visual tour

Three bodies interact through softened gravity, leaving curved trails that fade with age. The view follows their recent paths. Each of the 80 stars has its own color and lifetime. Smaller stars last longer. As a star fades, it flares and leaves a cloud that expands and dissipates. Two aurora curtains drift independently. Waves of light travel along their folds, lifting clusters of fine green rays into a diffuse upper glow. The [NOAA aurora tutorial](https://www.spaceweather.gov/content/aurora-tutorial) shows the natural forms that inspired the animation.

Fireworks include peony shells, chrysanthemum spokes, willow streamers, palm fronds, rings, splitting crossettes, sequential bouquets, rocket fans and weaving fish. The [PBS fireworks guide](https://www.pbs.org/a-capitol-fourth/fireworks-fun/firework-names/) illustrates several of these shapes. Scheduled displays cycle through all nine styles in a seeded shuffle. Each comet can independently trigger a burst on a sharp turn, including simultaneous turns.

## Requirements

- Windows 11 x64 with an AVX2-capable CPU for Release builds
- Intel integrated GPU with Direct3D 11 feature level 11_0 or higher and DXCore support
- A graphics driver that exposes the integrated adapter identity through DXCore

The app stops with a diagnostic if it cannot verify a suitable Intel integrated adapter. There is no WARP or discrete-GPU fallback. Windows may still route presentation through another GPU on hybrid systems.

## Build

Open an **x64 Visual Studio 2022 Developer Command Prompt** with MSVC, the Windows SDK and its x64 FXC compiler, CMake 3.24 or newer, and Ninja available. Run these commands from the project directory.

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build\Noctilume.exe
```

CMake compiles the HLSL shaders with FXC and embeds them in `build\Noctilume.exe`.

## Source guide

| Location | Responsibility |
| --- | --- |
| `src/main.cpp` | Window, input, timing and application lifecycle |
| `src/simulation/scene.cpp` | Gravity, framing, stars, aurora and event scheduling |
| `src/simulation/fireworks.cpp` | Firework shapes and trajectories |
| `src/simulation/math.h` | Shared random and color helpers |
| `src/simulation/scene.h` | Scene state and fixed frame buffers |
| `src/renderer/` | D3D11 device, per-window swap chains and drawing |
| `shaders/glow.hlsl` | Light, aurora and nebula shading |

The CPU samples the scene into fixed arrays. D3D11 draws curves and instanced glows with maximum and screen blending. The render loop targets 30 FPS, waits for frame deadlines and DXGI back pressure, and caps each render surface at 1920 Ã— 1080. Rendering pauses when the window is minimized, the session is locked or the display turns off.

The Release build has compiled successfully with MSVC and Ninja. Power consumption, average luminance and illuminated area remain unmeasured. Device loss currently exits with a diagnostic. Automatic recovery and external configuration are not implemented.


