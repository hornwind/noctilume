# Changelog

## [0.1.0] - 2026-12-19

Noctilume is a silent, real-time night sky animation for dark rooms.

### Visual effects

- **Comets** — Up to 100 interacting comets with gravity and speed-dependent trail fading.
- **Aurora** — Two independently drifting curtains with layered rays and traveling waves.
- **Stars** — An evolving starfield with supernovae.
- **Fireworks** — Procedural bursts with adjustable launch frequency.

### Features

- Independent scenes on extended displays, with borderless fullscreen and resizable windowed modes.
- Per-effect brightness and speed controls, plus adjustable comet count.
- Custom seeds for scene generation through `--seed`.
- Automatic rendering pauses when minimized, locked or the display turns off.
- Standalone executable with embedded shaders and a static C++ runtime. No installation required.

### System requirements

- Windows 11 x64 and an AVX2-capable CPU for Release builds.
- Intel integrated GPU with Direct3D 11 feature level 11_0 or higher and DXCore support.
