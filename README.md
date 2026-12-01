# ZeroLag

An adaptive quality governor for Geometry Dash, built as a Geode mod.

The goal: **keep the game smooth on weak hardware, on any level, without changing gameplay.**
ZeroLag measures real frame time while you play and trades visual detail for frame rate only when
it has to, then gives the detail back when the frame budget allows it.

```
ZEROLAG  31 fps   31.0 ms  T3/3 A LDM | obj 147422 vis 5/1003 near 49 p0
```

The `vis`/`near` sample tells you whether the engine is already culling objects before drawing
them: if `vis` is close to `near`, draw-culling would be wasted work. `LDM` appears when load-time
low detail was forced on a heavy level.

## What it does

Every rendered frame the mod measures the wall-clock delta. It picks one of four quality tiers and
applies it to the running `PlayLayer`:

| Tier | What changes |
| ---- | ------------ |
| 0 | Everything at the game's own settings. |
| 1 | Particle system limit capped at 400 (only if the game's own limit is higher). |
| 2 | Low-detail mode on, custom particles off, particle limit 150. |
| 3 | Extra low-detail on, particle limit 48, and optionally hide background / middleground / second ground layer / shader layer. |

Adaptive mode starts at the best allowed tier and degrades within ~0.7 s of sustained over-budget
frames. It only climbs back after ~3 s of clear headroom, so it doesn't oscillate.

All engine fields are captured when the level starts and restored exactly when you leave the level
or turn the mod off.

## What it deliberately does *not* do

- **No object removal, no geometry changes, no trigger changes.** Runs stay deterministic.
- **No "unload off-screen objects".** See below for why that was not the first move.

## Why not start with chunk loading?

Geometry Dash 2.2 is already sectioned internally. The bindings expose, on `GJBaseGameLayer`:

```cpp
std::vector<std::vector<std::vector<GameObject*>*>*> m_sections;
std::vector<std::vector<std::vector<GameObject*>*>*> m_nonEffectObjects;
std::vector<GameObject*> m_activeObjects;
int m_leftSectionIndex, m_rightSectionIndex;
float m_sectionXFactor, m_sectionYFactor;
```

That is a spatial grid with an active-object window — the "load only what's on screen" idea is
partly the engine's existing design. Meanwhile the real frame cost on weak devices is usually
GPU-side: particles, blended layers, transparent overdraw, shaders and texture bandwidth.

So the correct order is: **measure, then attack the measured cost.** That is what this build does.
The HUD and the diagnostics log give you the numbers (`fps`, `ms`, `tier`, object count, particle
count) needed to decide whether the next step is draw culling, lazy sprite creation, or resolution
scaling.

## Build

Requires the [Geode SDK](https://docs.geode-sdk.org/) (v6.1) and GD 2.2091.

CI builds Android arm32 + arm64 on every push and publishes a universal `.geode` to
[Releases](https://github.com/Exodi-dio/zerolag/releases) for every `v*` tag.

```bash
export GEODE_SDK=/path/to/geode-sdk
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Or with the Geode CLI:

```bash
geode build
```

The resulting `.geode` file goes in the game's `geode/mods` folder.

> This machine has no Geode SDK or GD install, so the project has not been compiled here. The API
> surface was checked against the Geode bindings for GD 2.2091 (`GJBaseGameLayer`, `PlayLayer`,
> `CCDirector`, `CCLabelBMFont`). Field names used here also exist in 2.2081; if your SDK differs,
> the first build will tell you.

## Settings

| Key | Default | Meaning |
| --- | ------- | ------- |
| `enabled` | on | Master switch; disabling restores everything immediately. |
| `adaptive` | on | Automatic tier changes. Off = fixed tier. |
| `target-fps` | 60 | Frame budget the governor aims for. |
| `min-tier` | 0 | Best (highest-quality) tier it may use. |
| `max-tier` | 3 | Worst (lowest-quality) tier it may use. |
| `fixed-tier` | 1 | Tier used when adaptive mode is off. |
| `hide-visuals` | on | Allow tier 3 to hide background layers. |
| `load-ldm` | on | Force low-detail mode while heavy levels (25k+ objects) are being built. |
| `show-hud` | on | Frame-time overlay. |
| `diagnostics` | off | Periodic log line with object visibility estimate. |

## Honest limits

- This cannot make a device simulate faster than the game's fixed physics step allows. It targets
  rendering cost, which is where most "lag" on weak phones actually comes from.
- Toggling low-detail flags mid-level is a no-op for objects that were already created; GD applies
  low detail while objects are being built. ZeroLag therefore forces low-detail mode at load time on
  levels above 25 000 objects (when `load-ldm` is on and your tier ceiling allows it). The particle
  limit and layer-visibility changes still take effect immediately during the run.
- "Virtually no lag on *any* level on *any* device" is not something a mod can promise. This mod's
  job is to degrade gracefully instead of dropping frames.

See [docs/DESIGN.md](docs/DESIGN.md) for the architecture, the measured fields, and the roadmap
(chunk streaming, draw culling, texture quality, dynamic resolution).
