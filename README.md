# Noctilume

A silent Windows 11 x64 ambient graphics prototype. Run on an Intel integrated GPU with Direct3D feature level 11_0 or higher. If DXCore cannot confirm the adapter, startup stops with a diagnostic. Windows may still route presentation through a discrete GPU.

## Build

Use an x64 Visual Studio 2022 developer prompt with MSVC, the Windows SDK including FXC, CMake 3.24+, and Ninja. Release targets AVX2.

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build\Noctilume.exe --windowed --seed=42
```

The executable includes the compiled shaders and static C++ runtime. Run without arguments for borderless fullscreen on the primary display. Press **Escape** to exit.

Press **C** for comets, **S** for stars and supernovae, **A** for the aurora, and **F** for all fireworks. Each key toggles its effect independently. All four start enabled. Hidden effects stay on the same timeline.

Tap an effect key to toggle it on release. Hold it and use **Up / Down** to adjust its brightness (1/16x to 16x), or **Right / Left** to adjust its animation speed (1/8x to 8x). For example, **F + Right** speeds up fireworks and their schedule. Release the letter without toggling after an adjustment. **R** restores all four effects, their default speeds and brightness, and global brightness and palette speed without restarting the scene.

Use **Up / Down** to brighten or dim all effects. The default is approximately 4.76x the original linear intensity, adjustable from 0.125x to 64x in quarter stops. **Right / Left** speeds up or slows down the palette from 0.125x to 16x without changing motion or event timing. At 1x each palette transition takes 60 seconds. Settings reset on launch.

| Option | Behavior |
| --- | --- |
| `--windowed` | Resizable window with average FPS, frame interval and seed in the title |
| `--seed=42` | Repeat the same composition using a decimal 32-bit seed |
| `--aurora` | Hold the aurora at full strength |
| `--black` | Keep frame scheduling, clearing and presentation active with all effects disabled |

## First scene

Two layers of drifting northern lights vary continuously between 8% and 104% intensity. The background keeps 80 stars with independent positions, colors and lifetimes. Small stars live up to 345 seconds and large stars as little as 90 seconds. Each retiring star flares for four seconds and leaves an expanding cloud that fades over twenty seconds while a new star appears elsewhere.

Scheduled fireworks begin after 3 to 17 seconds and recur every 12 to 46 seconds. Each lasts 8 to 20 seconds. Each comet independently triggers an extra burst when its heading changes by at least 80 degrees across two half-second intervals. The trigger rearms below 50 degrees, allowing simultaneous turns and consecutive distinct bends.
Scheduled displays cycle through a seeded shuffle of nine styles. Turn bursts choose independently. The [PBS fireworks guide](https://www.pbs.org/a-capitol-fourth/fireworks-fun/firework-names/) illustrates several of the reference shapes.

| Style | Motion |
| --- | --- |
| Peony | A spherical shell of colored points with no trails |
| Chrysanthemum | Radiating spokes of fine sparks |
| Willow | Long amber streamers that fall in a wide canopy |
| Palm | A handful of thick arcing golden fronds |
| Ring | A tilted circle with alternating bands of color |
| Crossette | Each parent splits into four smaller stars |
| Bouquet | Several independent miniature shells bloom in sequence |
| Rockets | A staggered fan of accelerating colored trails with secondary bursts |
| Fish | Short, weaving paths with scattered embers |

The comets start with seeded random masses, positions and velocities. The simulation runs at 40% speed and evaluates three pairs 30 times per second using softened gravity and symplectic Euler integration. A comet leaving the viewport is immediately replaced with a fresh trail. Only the soft trails are drawn. Initial colors are spaced around a randomly rotated palette. Each trail uses overlapping radial glows weighted by path length, avoiding folded strip edges at sharp turns. Trails retain 36 seconds of motion and fade from a pale leading edge into a faint colored tip. The view tracks only the latest twenty seconds of paths and aims to fill 63% of the limiting screen dimension.

Edit `src/simulation/scene.cpp` for scene timing, `src/simulation/math.h` for the shared palette and `src/simulation/fireworks.cpp` for burst styles. The CPU samples curves and particle instances into fixed arrays. The renderer submits up to four draws per scene frame. `shaders/glow.hlsl` shapes the light and allows the full SDR range for manual brightness control. Trails use screen blending in linear RGB so both colors contribute at crossings. Nebulae also use screen blending. The aurora and point lights use per-channel maximum blending. Frame-average luminance and illuminated area still need measurement.

The prototype targets 30 FPS with a render surface capped at 1920 by 1080. It pauses on minimize, session lock and display-off notifications. Device loss currently exits with a diagnostic. External configuration, power profiles and automatic device recovery remain future work.

