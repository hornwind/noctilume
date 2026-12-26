# Noctilume

Silent procedural night animation for Windows 11 x64. Preserve dark-room comfort,
smooth motion and long-run stability. Optimize energy per second at comparable
visual quality. Keep the standalone C++20 / Win32 / D3D11 executable small,
offline and free of background services, telemetry and new runtime dependencies.

## Find the change

Start with the relevant row. Search for the symbol with `git grep -n` scoped to
the listed path, then read the enclosing function and only the callers needed.
Skip `build/`, generated headers and historical briefs. Use `README.md` for
controls, CLI and build prerequisites. Update it when user-facing behavior changes.

| Task | Start here |
| --- | --- |
| CLI, keys, defaults | `src/runtime/application.cpp` → `options`, `procedure`. `src/main.cpp` → `Noctilume::input`, `adjust`, `resetControls`, `syncControls` |
| Displays, pause, pacing | `src/runtime/application.cpp` → `selectScreens`, `updateLayout`, `frameLoop` |
| Comets, gravity, camera | `src/simulation/scene.cpp` → `Scene::advance`, `BarnesHut`, `Scene::reframe`, `drawComet` |
| Effect clocks, stars, aurora | Same file → `Effect::update`, `Scene::sample`, `drawStars`, `curtain` |
| Fireworks | `scene.cpp` schedules launches, `src/simulation/fireworks.cpp` → `firework` builds trajectories |
| Capacity, data layout, color | `src/simulation/scene.h` → `Frame`, `Vertex`, `Particle`, pool limits. Shared math and RNG in `math.h` beside it |
| Device, surfaces | `src/runtime/graphics.cpp` → `Graphics::attach`, `resize`, `begin`, `present` |
| Batches | `src/renderer/renderer.cpp` → `Renderer::setup`, `upload`, `draw`. Ownership in `renderer.h` |
| Shading | `shaders/glow.hlsl` → `psMain`, `auroraMain`, `nebulaMain`. FXC entry points and embedded headers in `CMakeLists.txt` |

Trace one frame through `frameLoop` → `NoctilumeView::draw` → per-display `Scene::sample` → fixed `Frame` →
`Renderer::draw`. When changing a batch, check its worst-case count, CPU stride,
D3D input layout, instance offsets and HLSL semantics together. Account for all
active displays when estimating total work and memory.

## Resource constraints

- **Idle first.** Keep the 30 FPS cap, waitable timer, message-aware waits and
  DXGI flip-discard latency handle with maximum latency 1. No spinning, polling,
  uncapped rendering or timer resolution increase without measured need.
  Pause when minimized, locked or display-off. Allow Windows sleep. Skip disabled
  effects entirely. With all effects off, present black once and wait for input.
- **Bound CPU and memory.** Use one main thread by default. Preallocate pools
  and geometry buffers. No application heap allocations, unbounded growth or
  resource creation in steady-state frames. Minimize system calls. Prefer compact
  data and auto-vectorization. Profile before adding intrinsics, workers or LUTs.
  Keep motion time-based and geometry finite across long runs and resume.
- **Prefer integrated graphics.** Enumerate by minimum power. Use Intel
  (`0x8086`) or AMD (`0x1002`) integrated graphics. Allow a discrete GPU of any
  vendor only when DXGI reports exactly one non-software adapter and enumeration
  is complete. Count adapters before filtering by vendor or capability. Verify
  DXCore hardware status, matching LUID, integration status and feature level
  ≥ 11_0. Never use WARP. Fail with diagnostics if no eligible GPU works.
  Windows may route presentation through another GPU.
- **Bound pixel work.** Preserve aspect ratio and the 1920×1080 per-surface
  render cap independently of desktop resolution. Batch curves, instance lights,
  minimize overdraw and state changes. Use local analytical glow and build-time
  shaders. Avoid full-screen bloom, blur, ray marching, frame history, mandatory
  MSAA and 2D depth buffers. No GPU readback in the frame loop.
- **Keep it dim.** Preserve black backgrounds, linear RGB blending and smooth
  fades. Check peak brightness, mean luminance and lit area separately, including
  overlaps. Avoid flashes and abrupt palette changes.

## Targets and verification

Engineering targets, not measured results. Balanced aims for ≤64 MiB private
process memory (track GPU allocations separately), <1% average total CPU usage,
≤10 draw calls per frame and ≤2–3 W extra CPU package power. If adding Eco,
target 24 FPS, at most 1280×720 and ≤1–1.5 W extra. Avoid sustained discrete
GPU activity on hybrid systems and noticeable fan increases. On discrete-only
systems, measure GPU power separately from CPU package power.

For code or shader changes, use an x64 VS 2022 Developer Command Prompt with
MSVC, Windows SDK FXC, CMake ≥3.24 and Ninja. Configure once, then build.

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

No automated test suite is configured. For visual comparisons use
`build\Noctilume.exe --windowed --seed=42` with identical settings and elapsed
time. For power comparisons measure the whole CPU package including the iGPU
against a static black image under identical display and system settings.
`--black` continuously presents frames and isolates presentation cost.
Report hardware checks separately from compilation. Long-run validation includes
a 24-hour soak, sleep/resume, lock/unlock and monitor changes. Device loss
currently exits with a diagnostic.
