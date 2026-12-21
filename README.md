# Noctilume

Noctilume is a silent ambient animation for Windows 11. Up to 100 comets move beneath drifting auroras, stars and fireworks. This working prototype generates the scene in real time.

## Quick start

On a [supported system](#requirements), run `Noctilume.exe` for borderless fullscreen on every active display. In Windows, choose **Extend** to give each monitor its own animation. Duplicated displays share one image. Press **Escape** to exit. Use `--windowed` for a single resizable window with frame statistics, the comet count and the seed in its title.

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

### Comet count

Hold **C** in fullscreen or windowed mode to change the target count on all displays. These shortcuts enable comets if they are off. The range is **1 to 100**, with **3** by default.

| Key while holding C | Action |
| --- | --- |
| 1-9 | Set the count directly using the number row or keypad with Num Lock on |
| + | Add one comet. Hold to keep adding |
| - | Remove one comet. Hold to keep removing |

On a US keyboard, both **Shift + =** and **=** work for plus. The numeric keypad's plus and minus keys also work. Changing between counts of three or more preserves the remaining comets' trails. Switching to or from one or two restarts the comet simulation.

### Firework frequency

Hold **F** and press **+** or **-** to launch scheduled fireworks more or less often on all displays. Hold either shortcut to repeat. The same plus and minus keys work as for comets. Adjusting the frequency enables fireworks. Each four steps double or halve the rate, from **0.25x to 4x**. **R** restores **1x**. The window title shows the multiplier.

The change applies to the remaining wait until the next launch. It leaves active bursts and comet-triggered fireworks alone. At normal effect speed, scheduled launches are 12–46 seconds apart at 1x and 3–11.5 seconds apart at 4x.

### Global and display controls

| Key | Action |
| --- | --- |
| 1-9 | Show only the selected display and reveal the desktop on the others |
| 0 | Show all displays |
| T | Toggle group tracking on all displays. Each follows its own group |
| + / - | Smoothly zoom in / out between 0.3x and 1x. Hold to repeat |
| Mouse wheel | Scroll up to zoom in or down to zoom out on all displays. One notch equals one keyboard step |
| Home | Restore 1x zoom without changing tracking |
| Up / Down | Increase / decrease global brightness from 0.125x to 64x |
| Right / Left | Speed up / slow down global palette transitions from 0.125x to 16x |
| R | Restore the fixed camera at 1x, enable all effects and restore three comets, default brightness, speeds and palette rate |
| Escape | Exit |

In fullscreen, use the number row or the numeric keypad with Num Lock on. **1** selects the Windows primary display. The remaining displays are numbered from left to right, then top to bottom for equal left edges. Missing numbers are ignored. Hidden scenes stop updating and restart from the beginning with the same seed when shown again. A scene that stays visible keeps running. Effect controls apply to all scenes.

Plain arrows do not change motion. The default global brightness is about 4.76x linear intensity. At the default palette rate, a transition takes 60 seconds. Disabling an effect stops its simulation. Enabling it again starts it from the beginning with its saved brightness and speed. Reset restores three comets and restarts disabled effects with default settings. With all effects off, the app presents one black frame and waits for input. The `--black` benchmark continues presenting frames. Settings do not persist between launches.

## Command line

Run `Noctilume.exe --help` or `Noctilume.exe -h` in a terminal to print all controls and options without starting the animation.

```bat
Noctilume.exe --help
Noctilume.exe --windowed --seed=42
Noctilume.exe --aurora
Noctilume.exe --black
```

| Option | Behavior |
| --- | --- |
| `--help`, `-h` | Print keyboard and mouse controls and command-line options to standard output, then exit |
| `--windowed` | Open a resizable window |
| `--seed=42` | Set a decimal 32-bit seed |
| `--aurora` | Keep both aurora layers at full overall strength while local waves continue |
| `--black` | Clear and present black frames with effects disabled |

The primary display uses the supplied seed. Each additional display derives a distinct seed from its position in the display order. The default seed comes from the system tick count. Supply the same seed to reproduce the initial composition and seeded event choices.

## Visual tour

The camera starts stationary at 1x, the closest view. Eight steps out reach 0.5x and fourteen reach 0.3x. Tracking gives the group room to move before panning, limits speed and acceleration and gently coasts to a stop when switched off. It favors the largest local group, with smaller preferences for mass and the current group. Zoom is always manual. Comet thickness scales with the fourth root of zoom. Resetting after a pan restarts the comets at the original center.

Comets keep interacting beyond the widest view. Once a departing comet and its entire trail have left the current view, a 5–8 second countdown runs on the comet clock. A return cancels it. When coverage falls below the target, an incoming comet can join from beyond the edge, usually heading toward the group. Targets of 3–5 allow one spare and higher targets allow two, up to 100 bodies total. Solo and binary modes have no spares. A returning comet stays in the simulation. The next permanent departure uses up a spare before another replacement launches. The gravity multiplier depends on the target count, so adding a spare changes attraction only through its own mass.

Groups of 3–5 comets start with a wider range of headings. In roughly half of these starts, one comet initially heads against the others before the simulation removes the group's drift. Initial kinetic energy in the center-of-mass frame is set to 30–45% of the magnitude of the gravitational potential energy. This favors repeated encounters while still allowing individual comets to escape.

With a target of 3–8 comets, incoming comets aim near the visible group's center of mass. Their speed relative to that group is 70–95% of the local escape speed estimated from all existing bodies, including those offscreen. If no heads are visible or the group's drift would send the newcomer past the view, it uses the usual direct approach.

Heavier comets shine brighter and have thicker heads and tails. As a comet speeds up, its entire trail fades more slowly. When it slows down, the trail fades faster.

Comets start evenly spaced around the OKLCH color wheel. Each added or replacement comet takes the midpoint of the widest gap between the remaining hues. The whole palette rotates together so the colors stay separated.

The Barnes-Hut algorithm calculates nearby attractions individually and treats each distant group as a single body at its center of mass. Gravity follows the inverse-square law outside a small core. Inside the core, acceleration falls linearly toward zero to keep close encounters stable. Larger groups share a fixed budget of trail segments, so individual trails shorten as the count rises.

Each of the 80 stars has its own color and lifetime. Smaller stars last longer. As a star fades, it flares and leaves a cloud that expands and dissipates. Stars and clouds pan at 5% of camera motion. Their zoom factor is the camera zoom raised to 0.05, while the aurora uses 0.15. Active fireworks stay anchored in comet space.

By default, the two aurora curtains sway and spread apart. Each stays within a quarter screen of its starting position. While the camera tracks comets, auroras pan at 10% of camera motion and drift through the view, occasionally leaving open sky. Switching modes blends the two views over two seconds.

Waves of light travel along the folds, lifting clusters of fine green rays into a diffuse upper glow. The [NOAA aurora tutorial](https://www.spaceweather.gov/content/aurora-tutorial) shows the natural forms that inspired the animation.

Fireworks include peony shells, chrysanthemum spokes, willow streamers, palm fronds, rings, splitting crossettes, sequential bouquets, rocket fans and weaving fish. The [PBS fireworks guide](https://www.pbs.org/a-capitol-fourth/fireworks-fun/firework-names/) illustrates several of these shapes. Scheduled displays cycle through all nine styles in a seeded shuffle. Each comet can independently trigger a burst on a sharp turn, including simultaneous turns.

## Requirements

- Windows 11 x64 with an AVX2-capable CPU for Release builds
- An Intel or AMD integrated GPU, or a discrete GPU of any vendor if it is the only hardware graphics adapter Windows reports
- Direct3D 11 feature level 11_0 or higher and a driver that exposes adapter identity and integration status through DXCore

At startup, Noctilume checks adapters in minimum-power order. On systems with multiple GPUs, it renders only on a verified Intel or AMD integrated GPU. If verification or device creation fails for every eligible GPU, the app stops with a diagnostic. It never uses WARP. Windows may still route presentation through another GPU on hybrid systems.

## Build

Open an **x64 Visual Studio 2022 Developer Command Prompt** with MSVC, the Windows SDK and its x64 FXC compiler, CMake 3.24 or newer, and Ninja available. Run these commands from the project directory.

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build\Noctilume.exe
```

CMake compiles the HLSL shaders with FXC and embeds them in `build\Noctilume.exe`.

## Releases

Add a nonempty `## [X.Y.Z] - YYYY-MM-DD` section to [CHANGELOG.md](CHANGELOG.md)
and push the release commit to `main`. Tag that commit `vX.Y.Z` and push the tag.
GitHub Actions checks that the commit belongs to `main`, builds on a hosted
Windows runner and publishes the executable and `SHA256SUMS.txt` immediately.
The matching changelog section becomes the release description.

## Source guide

| Location | Responsibility |
| --- | --- |
| `src/main.cpp` | Window, input, timing and application lifecycle |
| `src/simulation/scene.cpp` | Gravity, camera, comet population and event scheduling |
| `src/simulation/sky.cpp` | Stars, nebulae and drifting auroras |
| `src/simulation/fireworks.cpp` | Firework shapes and trajectories |
| `src/simulation/math.h` | Shared random and color helpers |
| `src/simulation/scene.h` | Scene state and fixed frame buffers |
| `src/renderer/` | D3D11 device, per-window swap chains and drawing |
| `shaders/glow.hlsl` | Light, aurora and nebula shading |

The CPU samples the scene into fixed arrays. D3D11 draws curves and instanced glows with maximum and screen blending. The render loop targets 30 FPS, waits for frame deadlines and DXGI back pressure, and caps each render surface at 1920 × 1080. Rendering pauses when the window is minimized, the session is locked or the display turns off.

The Release build has compiled successfully with MSVC and Ninja. Power consumption, average luminance and illuminated area remain unmeasured. Device loss currently exits with a diagnostic. Automatic recovery and external configuration are not implemented.


