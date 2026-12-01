# ZeroLag design notes

## Premise check

The original idea was: "don't load or simulate all objects, only the ones on screen, like chunks."

Three findings changed the plan:

1. **GD is already chunked for gameplay.** `GJBaseGameLayer` has `m_sections`, `m_nonEffectObjects`,
   `m_collisionBlockSections`, `m_activeObjects`, `m_leftSectionIndex`, `m_rightSectionIndex`,
   `m_sectionXFactor`, `m_sectionYFactor`. Collision and updates are windowed by section, not
   brute-forced over the whole level.
2. **GD already batches sprites.** There are 24+ `CCSpriteBatchNode` layers (`m_gameLayerT1` …
   `m_game2BlendingLayerB5`) for z-order and blending.
3. **Triggers are global.** Move/rotate/follow/color/spawn triggers can affect objects that are
   currently off-screen. Skipping them breaks levels in subtle ways, and rewriting simulation
   invalidates runs.

So the leverage is not "simulate less" — it is "render less, and render cheaper." That is exactly
what an adaptive quality governor does.

## Architecture

```
PlayLayer::setupHasCompleted ──► Optimizer::attach
                                   ├─ capture original engine state
                                   └─ create HUD label

PlayLayer::postUpdate ─────────► Optimizer::tick
                                   ├─ sample wall-clock frame time (EMA)
                                   ├─ pick tier (hysteresis)
                                   ├─ apply tier only on change
                                   ├─ update HUD (5 Hz)
                                   └─ audit objects (optional, 0.33 Hz)

PlayLayer::onExit ─────────────► Optimizer::detach
                                   ├─ restore original engine state
                                   └─ remove HUD
```

`postUpdate` is used instead of `update` because it is declared directly on `PlayLayer`, fires once
per rendered frame, and is not multiplied by the physics substep loop. Frame time is therefore real
render frame time, not the fixed simulation delta.

## Fields touched

All on `PlayLayer` / `GJBaseGameLayer`:

| Field | Type | Use |
| ----- | ---- | --- |
| `m_lowDetailMode` | `bool` | LDM |
| `m_extraLDM` | `bool` | extra LDM |
| `m_disableCustomParticles` | `bool` | custom particle systems |
| `m_particleSystemLimit` | `int` | hard cap on active particles (0 = unlimited) |
| `m_background` | `CCSprite*` | hidden at tier 3 |
| `m_middleground` | `GJMGLayer*` | hidden at tier 3 |
| `m_groundLayer2` | `GJGroundLayer*` | hidden at tier 3 |
| `m_shaderLayer` | `ShaderLayer*` | hidden at tier 3 |

Read-only telemetry: `m_objects`, `m_player1`, `m_halfCameraWidth`, `m_particleCount`,
`m_particleSystemLimit`.

Nothing in `m_objects`, `m_sections`, `m_collisionBlocks`, group dictionaries or trigger state is
written.

## Tier policy

- Budget = `1000 / target-fps` ms.
- Degrade one tier when the 90/10 EMA exceeds `1.12 × budget` for 0.7 s.
- Upgrade one tier after 3 s below `0.85 × budget`.
- `min-tier` / `max-tier` clamp the range.
- Frames longer than 200 ms are treated as pauses and excluded from the EMA.

## Diagnostics

With `diagnostics` on, once every 3 s:

```
fps=58.4 ms=17.12 tier=1 objects=214553 sampled=4000 visible=1980 near=1644 particles=37 limit=400
```

`near` counts sampled objects within `halfCameraWidth + 480 px` of the player. Compare `visible` and
`near`:

- `visible ≈ near` → the engine is already culling; draw-culling would add cost, not remove it.
- `visible ≫ near` → there is real draw work to cut. Next step: cull draw calls, not simulation.

## Roadmap

1. **v0.1 (this build)** — adaptive quality + telemetry. Safe, reversible, shippable.
2. **v0.2 — draw culling.** If diagnostics show `visible ≫ near`, intercept drawing for objects far
   from the camera. Must skip only the sprite, never `GameObject::update` or trigger logic. Needs a
   cheap per-object check (cached section index, not `sqrt`).
3. **v0.3 — texture quality / resolution.** `CCDirector::updateContentScale(TextureQuality)` and
   `CCDirector::setContentScaleFactor` exist in the bindings, but changing them mid-level causes a
   texture reload. Best applied at level load, driven by a device benchmark or last-session stats.
4. **v0.4 — lazy sprite creation.** The actual "chunk loading" idea: keep trigger-bearing objects
   alive but defer sprite/texture child creation until near the camera. Biggest load-time and memory
   win, biggest engineering risk (moving objects entering view).
5. **v1.0 — device profiles.** Persist observed throughput per device level and start at the right
   tier instead of discovering it every level.

## Risks

- Some low-detail flags are read at object creation time, so mid-level toggles may not affect
  already-created objects. Particle and layer changes are the reliable runtime knobs.
- Hiding the background at tier 3 is visually drastic; it is opt-out via `hide-visuals`.
- Any future culling must preserve trigger evaluation exactly. If in doubt, cull rendering only.
