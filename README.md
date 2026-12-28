# Noctilume

Noctilume is a silent ambient animation for Windows 11. Up to 100 comets move beneath drifting auroras, stars and fireworks. This working prototype generates the scene in real time.

## Quick start

On a [supported system](#requirements), run `Noctilume.exe` for borderless fullscreen on every active display. In Windows, choose **Extend** to give each monitor its own animation. Duplicated displays share one image. Press **Escape** to exit. Use `--windowed` for a single resizable window with frame statistics, the comet count and the seed in its title.

The built executable embeds its shaders and uses the static C++ runtime. It can run independently on a compatible machine.

## Waves

Run the [Waves executable](https://github.com/hornwind/noctilume/releases/latest)
or your local `build\Waves.exe` for a continuous flight along an uninhabited Pacific
coral island. The camera descends to the surf, lifts gently over headlands
and climbs over sandy coves. The foreground grid follows the camera to
resolve the surf. Beyond 64 metres, the grid follows the island so the
distant beach keeps its shape as the camera rises.
Patchy sand drifts rise a few centimetres above the dry beach. The wet
sand near the surf is smoother. Pebbles and four kinds of shells dot the
beach. Look for ribbed scallops, spiral moon snails, pointed augers and
smooth cowries with a narrow, toothed opening.
Dune grass, pineapple rosettes, pennywort and ferns fringe the open sand.
Inland, elephant ears, monstera and deeply lobed philodendrons grow beneath
banana plants, fan palms, fishtail palms and broadleaf trees. Each seed
determines the clearings, the mix of plants and where each species clusters.
Gusts travel from the sea across the beach. Grass and leaves flutter first,
then the trunks bend under the load of their crowns. Thicker trunks and
branches flex less. The same wind drives ripples, changes the height of
short waves and pushes shallow water towards the beach.
Gentle swells slow and turn as the water gets shallower. A small Direct3D 11
compute shader simulates the last few metres of surf. A thin sheet of water
runs up the beach and drains back with each swell. The blue glow of plankton
follows the waterline, leaving the exposed sand dark.
Sunset fades into night and returns over eight minutes, with a distant aurora
during the dark part of the flight.

Clusters of amber sparks mark buried artifacts along the beach, from the
wet sand by the surf to the first dune grasses. Occasionally the camera
descends and turns gently towards a cluster on the open sand.
The smallest clusters mark rings and amulets. Daggers, large weapons and armour cast
progressively wider, denser showers. The sparks drift a little inland as
they rise, leaving trails of tiny four-pointed stars that fade in less than
a second. The sparks cast warm light on the grains and fade within about
60 cm of the ground.
Most sites have undisturbed sand. A few have a low mound or the end of a
weathered grip peeking through.

Each seed gives the forest 4–12 wandering wisps. Each follows its own long,
low path along the coast, weaving between trunks roughly 0.75–2.25 metres
above the ground. As they cross ridges and sand drifts, the wisps and their
light rise together to clear the terrain. When one darts away, a neighbour
can give chase a moment later, tracing the bends in its path at a changing
pace before peeling away.
Some chases last nearly half a minute along the shore. The wisps may drift
apart, join the same group or split up to follow different groups. Rarely,
they slip deep into the forest and their glow fades behind the leaves.
Occasionally a wisp leaves its companions to join another group farther down the coast.
A few venture out over the beach. Most glow blue, with a
rare pink core inside a violet halo. At night their light picks out fronds,
filters through leaves and falls on the sand. The moving camera and dense
canopy can hide some or all of them at any given moment.

```bat
build\Waves.exe --windowed --seed=42
build\Waves.exe --windowed --seed=42 --time=230
build\Waves.exe --windowed --seed=106 --time=224
```

`--time=N` starts the flight N seconds in. Use the same `--seed=N` to revisit
a stretch of coast. The last example flies low past buried armour at night.
Escape exits, and in fullscreen 1–9 select a display and
0 restores all displays. Waves also accepts `--help` and `--black`. The effect
controls and command-line options below apply to Noctilume.

## Keyboard controls

All four effects and black holes start enabled. Tap an effect key to toggle it on release. Hold it while pressing arrows to adjust that effect without toggling it.

| Key | Tap | Hold + Up / Down | Hold + Right / Left |
| --- | --- | --- | --- |
| C | Comets | Brighten / dim | Faster / slower motion |
| S | Stars and supernovae | Brighten / dim | Faster / slower evolution |
| A | Aurora | Brighten / dim | Faster / slower drift |
| F | Fireworks | Brighten / dim | Faster / slower effects and scheduling |

Per-effect brightness ranges from 1/16x to 16x. Speed ranges from 1/8x to 8x for stars, auroras and fireworks, and from 1/8x to 12x for comets. Adjustments use quarter-stop steps, with extra 6x and 12x settings for comets.

Comet flight starts at 6x. Press **C + Left** eleven times for 1x or **C + Right** twice for 8x and five times from the default for 12x. **R** restores 6x. Faster settings run more physics steps per second. Above 1x, the visible rotation of comet nuclei grows with the square root of flight speed. Debris rings turn at half the nucleus rate. Individual fragments and satellites follow their simulated trajectories at the selected flight speed. On fast, tight turns, part of each fragment's light spreads along its recent path to soften the motion.

### Black holes

Tap **B** to toggle black holes, collisions, mergers and mass transfer together. With **B** off, comets and existing debris pass through one another under gravity. They cannot bounce, strip mass, fragment on impact or collect debris. Turning **B** back on resumes contact physics at the current positions.

Hold **B** and press **+** or **Right** to raise the collapse threshold, or **-** or **Left** to lower it. Both keyboard and keypad plus/minus support repeat. Adjustments preserve the on/off setting. The default threshold is **6.50** mass units, with four quarter-stop steps in either direction covering **3.25–13.00**. The window title shows the setting. **R** restores the default and enables black holes, collisions and mass transfer.

Collapse is a fictional transition requiring sufficient retained mass and at least two distinct mergers. The encounter model approximates tidal transfer and contact outcomes in the simulation plane. A compact remnant can feed a fading disk and bend the apparent sky. Optical effects use a separate visual scale. Ordinary comets cannot physically form black holes this way.

Each display has room for 25 black holes in addition to 100 comets. At the limit, eligible nuclei wait for a hole slot to open. Raising the threshold preserves existing holes. Turning **B** off fades their lenses and returns each hole's mass, including its disk, to a merged nucleus. These nuclei count as comets again. All existing bodies keep their paths and tails. If the count exceeds the target, new arrivals pause until the surplus leaves. Lowering the threshold or enabling **B** can trigger several collapses on the next comet tick.

Each disk has its own tilt, heat and rotation. Hotter inner gas looks paler, the approaching side shines more brightly and the far side arches over the shadow. Without new material, the disk reservoir halves in about 5.5 comet seconds. Stored glow alone halves in about 7.7 comet seconds, and infalling gas continues to heat it. Nearby holes can exchange gas through tidal streams, orbit one another or merge on contact. A merger combines the remaining gas in both disks. Two cold holes can merge in darkness.

Lensing uses a local screen-space approximation that also distorts fireworks. Overlapping lenses are applied in a stable order. In crowded scenes some lenses share the same background snapshot to keep the lens pass within five draw calls.

Deep passes by a black hole can break a comet or merged nucleus into a stream of up to 64 fragments. Shallower passes and encounters with massive aggregates can strip only the outer layers. The surviving core recoils and can shed more mass on a later pass. Bound streams around a black hole lose momentum gradually, leaving more time to trace the orbit. The disk heats as individual fragments cross the smaller capture radius.

Debris inherits the incoming orbit with a spread in position and velocity across the stretched nucleus. Tightly bound fragments can spiral inward. Weakly bound fragments can return after long excursions, while fragments with positive orbital energy relative to the disrupting body can escape with longer tails. Other bodies can still deflect or recapture them.

### Comet count

Hold **C** in fullscreen or windowed mode to change the target count on all displays. These shortcuts enable comets if they are off. The range is **1 to 100**, with **3** by default.

Black holes have a separate count. For example, `comets 3/3  holes 1` in the window title means three active comets and one black hole. Counts include bodies still in flight outside the view. When a comet collapses or a hole consumes one, vacancies refill one at a time at the usual 5–8 comet-second intervals. Merging two holes or losing a hole offscreen creates no comet vacancy.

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
| R | Restore the fixed camera at 1x, enable all effects and black holes, and restore three comets, the default collapse threshold, brightness, speeds and palette rate |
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

The camera starts stationary at 1x, the closest view. Only **T** enables tracking. Eight steps out reach 0.5x and fourteen reach 0.3x. Tracking gives the group room to move before panning, limits speed and acceleration and gently coasts to a stop when switched off. It favors groups containing a merged nucleus. Black holes take priority. Tracking starts with the most massive hole and stays with it as other holes form. Nearby companions pull the framing toward their shared center of mass. Fast objects can still outrun the camera. Zoom is always manual. Comet thickness scales with the fourth root of zoom. Resetting after a pan restarts the comets at the original center.

With **B** on, close pairs stretch as they fill their approximate Roche lobes. When one ordinary comet has more than twice the mass of the other, a close flyby can strip 8–45% of the smaller comet's mass into two streams. Its surviving core becomes smaller and dimmer, recoils and can return for another pass. Similar-mass pairs retain gradual mass transfer and can still graze, merge or break apart on impact.

With a target of three to five, comets start on a loose ring around the current view center. At 1x, each starts 25–35% of the shorter screen dimension from the center. Zooming out widens future formations in world space by `zoom^(-2/3)`. At 0.3x the ring still spans roughly 40% of the shorter dimension. The wider orbits take longer to develop. Changing zoom leaves existing trajectories intact.

With **B** off, each starting comet keeps its own near-tangential motion after the group's common velocity is removed. Close passes are allowed from the start. Only unusually slow or fast starts are rescaled, keeping kinetic energy between 25% and 75% of the magnitude of the group's gravitational potential energy. With **B** on, the initial velocities include 50% shared rotation about the center of mass. If a pair risks an early collision, the simulation also tries 75% shared rotation and keeps the safer start. Initial kinetic energy then stays at 54–62%. Changing **B** leaves existing orbits in place.

Groups of three to five have no reserve comets. An outgoing body frees its slot once its head and tail are completely outside the current view and its path misses the frame. The simulation then checks how the remaining visible bodies move relative to their center of mass, how strongly they attract one another and where their shared motion is taking them.

If the group can stay together in view, a replacement inherits its drift and starts on a near-tangential path around its center of mass. With a fixed camera the starting radius is 0.42–0.64 world units at 1x in landscape. The relative speed is 54–72% of the estimated escape speed. Candidate paths favor enough room to turn in view. Tracking retains the wider 0.56–0.78 launch radius and the 71–83% speed range. Zooming out widens both launch areas.

If the survivors are unbound and spreading apart, or their center is headed out of view, a complete new group forms near the view center. A new group can also start when every head has left. The old bodies keep their momentum, gravity and tails. They can leave, turn back or interact with the new group. This overlap can temporarily bring the comet count to twice the target. Further group launches wait until the count returns to the target or below.

In solo and binary modes, a new group starts when the last head leaves the view. The old tails continue fading at their previous rates.

Groups of six or more start in a ring, a diffuse cloud, local concentrations or a central group with distant satellites. Each comet has a 15% chance of reversing the common rotation direction before drift correction. Initial energy varies less as the group grows.

In binary systems and groups of six or more, individual replacements enter from beyond the screen. With six or more comets, arrivals sample headings around the full circle and vary how far the path passes from the center. This mixes long crossings, diagonal passes and paths that skim the edges. Launch selection favors paths that avoid pointing straight at a black hole and estimates how close gravity will bend each pass to a moving hole. Later encounters can still cause capture.

For pairs and groups of six or more, about 3% of ordinary speed draws reach or exceed the local escape speed relative to the bulk motion of the other bodies.

There is one exception to free arrivals. With tracking on, if the tracked black hole is moving toward the edge and risks leaving the view within a second, a new arrival can make a glancing pass to slow its drift through gravity. This uses an existing launch opportunity. It never schedules a comet or steers a body in flight. Other bodies can perturb the pass, and the hole can still escape the camera.

Merged nuclei rotate and cool. Vacant slots after mergers refill at intervals of 5–8 comet seconds. To bound gravity during continuous replenishment, the model treats incoming mass above 40 units per body as escaping outflow.

At six or more comets, bound bodies keep interacting beyond the widest view. When a comet and its trail leave the screen, a spare can enter if the visible comet count falls below the target. The delay is 2–4 comet seconds for 6–10 comets, 4–6 for 11–25 and 5–8 above 25. A return cancels a pending replacement. Up to two spares are allowed within the 100-comet limit. Returning comets can temporarily bring the count above the target. Further launches wait for a deficit. The gravity multiplier still depends on the target comet count.

With **B** on, glancing impacts transfer some orbital motion into spin and can leave both bodies intact. An oblique impact with enough inward speed can throw a short fan of two to four fragments from the lighter body when space is available. A merging pair scatters up to 24 fragments around a growing nucleus with cooling fissures. Denser sprays divide the ejected mass and light among more fragments. Some debris falls back. Nearby fragments moving at similar speeds can coalesce into tiny satellites with curved trails. Satellites feel the gravity of all comet nuclei and can escape or be captured by another body.

With **B** on, a visible ordinary comet can collect loose debris passing through its coma, up to 1.75 nucleus radii from its center. It gains mass and momentum and brightens as it grows. Fresh fragments have eight comet ticks to separate before this wider pickup applies. Satellites and offscreen bodies still require direct contact. Background stars and firework sparks are unaffected.

Each display has a fixed pool of 256 fragments and satellites, separate from the comet count. Under pressure, nearby fragments of an older stream with similar velocities and the same sign of orbital energy may be combined. If fewer than two slots remain, tidal shedding skips that pass and direct mergers can still proceed. The simulation includes recoil on nuclei and approximates fragment interactions with a local coalescence rule.

Every comet starts with a slowly rotating nucleus inside a translucent coma just over twice its diameter. The tail blends into this glow around the nucleus. At small screen sizes its outline blends into the glow. As it grows, the uneven silhouette, lit rim and surface relief become visible. Tidal stretching follows the companion while the surface keeps rotating. Impacts briefly reveal glowing fissures that fade as the nucleus cools.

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

CMake compiles the HLSL shaders with FXC and embeds each set in its own
standalone executable, `build\Noctilume.exe` or `build\Waves.exe`.

### Adding another animation

The static `ambient_runtime` library owns the Win32 event loop, display selection,
frame pacing and D3D11 presentation. Each executable supplies its own simulation,
controls, renderer and shaders. Waves registers its sources in `CMakeLists.txt`
as follows.

```cmake
add_ambient_app(Waves src/waves/main.cpp src/waves/renderer.cpp src/waves/plants.cpp src/waves/wisps.cpp)
embed_shaders(Waves shaders/waves.hlsl vs_5_0 sky surface plant)
embed_shaders(Waves shaders/waves.hlsl ps_5_0 atmosphere shade foliage)
```

The FXC entry points for the water and terrain are `surfaceMain` and `shadeMain`.
The renderer includes `<waves_surface.h>` and `<waves_shade.h>` alongside the sky
and vegetation shaders from the target's private shader directory.
After configuring, build just that executable with `cmake --build build --target Waves`.

1. Implement [runtime::Application](src/runtime/application.h) and call
   `runtime::run(instance, app, L"Waves", help)` from `wWinMain`. The runtime handles
   help, windowed mode, seed and black benchmarking before passing extra options to the app.
2. In `initialize()`, construct an app-owned [Graphics](src/runtime/graphics.h)
   subclass and return it by reference. Allocate shared drawing resources here.
3. In `createView(seed)`, return a new `runtime::View` with independent simulation
   state for that display. Deselecting a display destroys its view.
4. Update shared values once in `beginFrame(dt)`. The runtime clears and binds
   each surface, calls `View::draw` serially with the display aspect ratio and
   elapsed seconds, then presents. Views can share scratch buffers. Keep drawing
   allocation-free and handle zero elapsed time after a pause.
5. Return true from `idle()` when the animation is disabled. The runtime presents
   black once and waits for input. Use `runtime::syncViews()` to propagate changes
   from input handlers to each view's `syncControls()`.

## Releases

Add a nonempty `## [X.Y.Z] - YYYY-MM-DD` section to [CHANGELOG.md](CHANGELOG.md)
and merge the release PR on GitHub. Create the tag `vX.Y.Z` on the merge commit.
GitHub Actions checks that the commit belongs to `main`, builds on a hosted
Windows runner and publishes both executables with their hashes in `SHA256SUMS.txt`.
The matching changelog section becomes the release description.

## Source guide

| Location | Responsibility |
| --- | --- |
| `src/runtime/application.cpp` | Windows, input dispatch, display selection and frame pacing |
| `src/runtime/graphics.cpp` | D3D11 device, swap chains, render targets and presentation |
| `src/main.cpp` | Noctilume controls, per-display scenes and diagnostics |
| `src/simulation/scene.cpp` | Gravity, camera, comet population and event scheduling |
| `src/simulation/sky.cpp` | Stars, nebulae and drifting auroras |
| `src/simulation/fireworks.cpp` | Firework shapes and trajectories |
| `src/simulation/math.h` | Shared random and color helpers |
| `src/simulation/scene.h` | Scene state and fixed frame buffers |
| `src/renderer/` | Noctilume shaders, batches and drawing |
| `shaders/glow.hlsl` | Light, aurora and nebula shading |
| `src/waves/` | Waves application, flight path, procedural textures, terrain grid, plant geometry and wisp motion |
| `shaders/waves.hlsl` | Sky, coast, water displacement, bioluminescence and local wisp lighting |

The CPU samples the scene into fixed arrays. D3D11 draws curves and instanced glows with maximum and screen blending. The render loop targets 30 FPS, waits for frame deadlines and DXGI back pressure, and caps each render surface at 1920 × 1080. Rendering pauses when the window is minimized, the session is locked or the display turns off.

The Release build has compiled successfully with MSVC and Ninja. Power consumption, average luminance and illuminated area remain unmeasured. Device loss currently exits with a diagnostic. Automatic recovery and external configuration are not implemented.


