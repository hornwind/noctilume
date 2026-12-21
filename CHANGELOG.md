# Changelog

## [Unreleased]

- Groups of 3–5 comets now start with more varied headings and speeds that depend on their masses and spacing. This gives them more chances to meet again before drifting apart, without changing gravity.
- With a target of 3–8 comets, newcomers aim near the visible group's center of mass and adjust their speed to the group's motion and local escape speed. They use a direct approach if the group is out of view or moving too fast for the approach to cross the screen.

## [0.3.1] - 2026-12-20

- Fixed an issue that caused the aurora to drift out of view with comet tracking off. The two curtains can now spread farther apart while each stays within a quarter screen of its starting position.
- With comet tracking on, auroras still drift across the sky. Switching modes blends the two views over two seconds.

## [0.3.0] - 2026-12-20

The camera now starts at a fixed 1× view. Comets can travel across the sky and leave the frame without moving the camera or changing the zoom.

### Camera and controls

- Press **T** to follow a group of comets. Each display tracks its own group and favors the current one when two groups are similar in size. Turn tracking off to coast to a stop at the current zoom.
- Use **+** and **−** or the mouse wheel to zoom between 0.3× and 1×. **Home** restores 1× without changing tracking. **R** resets the camera and effects.
- Run `Noctilume.exe --help` or `Noctilume.exe -h` to print all controls and command-line options in the terminal without starting the animation.

### Comets

- Comets continue to interact beyond the screen and can return with their trails intact. Replacements fly in from beyond the edge, usually toward the group.
- The selected count is now a target. If a comet keeps moving away for 5–8 seconds of simulation time after its trail disappears, another can enter while the first is still active. Targets of 3–5 allow one extra comet and higher targets allow two, up to 100 total. Solo and binary modes keep their exact counts.

### Sky and fireworks

- Stars, nebulae and auroras move at different rates as the camera travels, giving the sky depth. Fireworks stay anchored to their launch locations, including bursts triggered by comet turns.
- New auroras drift into view roughly every 10–20 minutes at normal speed, even with a stationary camera. Gaps between them reveal stretches of open sky.

## [0.2.0] - 2026-12-20

Noctilume now supports AMD integrated graphics, including Ryzen APUs, alongside Intel integrated graphics.

### GPU selection

- On systems with multiple GPUs, Noctilume uses only a verified Intel or AMD integrated GPU. If none is available, the app stops with a diagnostic.
- A discrete GPU from any vendor is supported when it is the only hardware graphics adapter Windows reports. Software adapters such as WARP are excluded.

The same Windows x64 executable supports all configurations. Windows 11, an AVX2-capable CPU, Direct3D feature level 11_0 or higher and DXCore support are still required.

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
