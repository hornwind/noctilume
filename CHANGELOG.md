# Changelog

## [Unreleased]

## [0.6.0] - 2026-12-28

### Waves

**Waves** is a new standalone animation for Windows x64. Run `Waves-v0.6.0-win-x64.exe` to fly along the coast of a procedurally generated Pacific coral island. The original Noctilume animation is available as a separate download.

- The camera skims the surf, climbs over sandy coves and rises ahead of steep headlands. Sunset fades into a starry night with a distant aurora and returns over eight minutes.
- Offshore swells turn toward the beach, wash up the sand and recede. Blue bioluminescence follows the waterline. The same gusts that ripple the sea stir the grasses, leaves and palm crowns.
- Low sand drifts give way to smooth wet sand near the surf. Look for pebbles and four kinds of shells, from ribbed scallops to glossy cowries.
- Buried artifacts send up amber sparks that light the sand and leave short trails of golden stars. Larger finds cast wider showers. The camera occasionally dips closer to reveal a low mound or the end of a weathered grip.
- Dune grasses and shrubs give way to tropical forest. Each seed arranges ten plant species across groves and clearings, from creeping pennywort to fan palms.
- Each island has 4–12 wandering wisps. They chase one another between trees, split into groups and sometimes venture onto the beach. At night, blue and occasional violet glows filter through the leaves and spill onto the sand.

Use `--seed=N` to revisit a coast and `--time=N` to start partway through the flight. Try `--windowed --seed=106 --time=224` for a low pass over buried armour at night.

### Shared runtime and downloads

- Noctilume and Waves share window management, display selection, frame pacing and Direct3D 11 presentation. Each executable includes its own simulation and shaders and runs independently.
- Both executables are listed in `SHA256SUMS.txt`.

## [0.5.0] - 2026-12-26

### Comet orbits and arrivals

- Groups of 3–5 comets start on a loose ring that widens when you zoom out. With **B** off, each comet keeps more of its own initial motion, allowing earlier close passes.
- When a comet and its tail leave the view, the remaining bodies' motion determines what comes next. A replacement can join their orbit around a shared center of mass. If the group is breaking apart or drifting out of view, a new group forms near the center. The old bodies keep moving and can return.
- In solo and binary modes, a new group starts when the last head leaves the view. The old tails continue to fade. Groups of six or more have more varied starting layouts and incoming paths.
- Comet flight starts at 6× and can reach 12× with **C + Right**. On fast turns, fragments and satellites spread some of their light along their recent paths to soften the motion without changing their orbits.
- Comet tails blend into a broader, translucent glow around the nucleus. Nuclei and debris rings rotate more slowly relative to flight at higher speed settings.

### Collisions and black holes

- Tap **B** to switch black holes, collisions, mergers and mass transfer off or on together. With **B** off, comets and debris still attract one another. Returning black hole nuclei keep their mass and no longer displace visible comets.
- Each display can hold 25 black holes alongside up to 100 comets. A collapse frees a comet slot for a new arrival. The window title shows the active comet count, the target and the black hole count separately.
- Glancing impacts can throw off a fan of two to four fragments. Mergers can scatter up to 24 fragments, and a black hole can tear a passing comet into as many as 64. Each display now supports 256 fragments and satellites.
- Bound streams spiral into black holes more gradually. Accretion disks drain and cool at half their previous rates.

## [0.4.0] - 2026-12-21

### Comets and debris

- Every comet now has a slowly rotating nucleus. Its uneven surface blends into the glow at small sizes. Impacts reveal glowing cracks that fade as the nucleus cools.
- Close encounters can stretch comets, strip away material or bring their nuclei together. A glancing impact can send both comets on their way. When one comet is more than twice as massive as the other, a close pass can leave the smaller one flying on with a lighter, dimmer core.
- Mergers scatter fragments around a growing nucleus. Some fall back, some escape with long tails and others clump into small satellites. A passing comet can pull a satellite out of orbit.
- Comets pick up loose debris along their path on screen, gaining mass and brightness. New comets fill vacancies left by mergers at intervals of 5–8 seconds of comet time.

### Black holes

- Several black holes can form independently on the same display. Each nucleus needs at least two mergers in its history and enough mass to collapse. The default threshold is 6.50 mass units.
- Nearby black holes can orbit each other and exchange gas through tidal streams. When they merge, the remaining gas feeds a single disk. Two cold holes can merge without a flash.
- Each hole bends the sky around its shadow and has a disk with its own tilt and rotation. The far side arches over the shadow, the approaching side shines brighter and the hotter inner gas glows a paler color.
- A close pass can tear a comet into streams of debris. Some fragments escape, while others return and feed an accretion disk that brightens with each capture and gradually fades.
- Black holes start enabled. Tap **B** to toggle them. Turning them off returns each hole to a merged nucleus with its disk mass intact.
- Hold **B** and press **+** or **Right** to raise the collapse threshold, or **−** or **Left** to lower it. Lowering it can trigger several collapses at once. Raising it leaves existing holes intact. The window title shows the setting. **R** restores the defaults.

### Orbits and tracking

- Groups of 3–5 comets start with varied headings and speeds based on their masses and spacing, giving them room to orbit before meeting again.
- Newcomers usually approach a visible merged nucleus or black hole on a curved path that leaves room for a flyby. Otherwise, groups of 3–8 guide newcomers toward their visible center of mass using the group's motion and local escape speed. A direct approach remains the fallback.
- With **T** tracking on, the camera favors groups with a merged nucleus. Black holes take priority. The camera picks the most massive hole and stays with it as others form. For a close pair, it follows their shared center of mass without changing the zoom.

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
