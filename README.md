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

Use **Up / Down** to brighten or dim all effects. The default is 8x the original linear intensity, adjustable from 0.125x to 64x in quarter stops. **Right / Left** speeds up or slows down the palette from 0.125x to 16x without changing motion or event timing. At 1x each palette transition takes 60 seconds. Settings reset on launch.

| Option | Behavior |
| --- | --- |
| `--windowed` | Resizable window with average FPS, frame interval and seed in the title |
| `--seed=42` | Repeat the same composition using a decimal 32-bit seed |
| `--aurora` | Keep the aurora visible throughout the randomized scene |
| `--black` | Keep frame scheduling, clearing and presentation active with all effects disabled |

## First scene

Each launch opens with two layers of drifting northern lights, with randomized ribbons and dust. The aurora fades in and out with later scene changes. The first change begins after 8 to 18 seconds. Subsequent mixes crossfade over five seconds every 14 to 32 seconds. Fireworks run independently, starting after 3 to 17 seconds and recurring at intervals of 12 to 46 seconds. Each burst lasts 8 to 20 seconds.

Edit `src/simulation/scene.cpp` for trajectories, palette and timing. The CPU samples curves and particle instances into fixed arrays. The renderer submits up to three draws per scene frame. `shaders/glow.hlsl` shapes the light and allows the full SDR range for manual brightness control. Maximum blending limits overlap. Frame-average luminance and illuminated area still need measurement.

The prototype targets 30 FPS with a render surface capped at 1920 by 1080. It pauses on minimize, session lock and display-off notifications. Device loss currently exits with a diagnostic. External configuration, power profiles and automatic device recovery remain future work.



