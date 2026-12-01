# v0.1.1

- Fixed the governor sometimes staying at tier 0: integer settings that fail to load now fall
  back to safe defaults instead of freezing adaptation.
- Added a hard-drop path: more than 1.6x over budget for 0.3 s jumps straight to the cheapest
  allowed tier instead of stepping down once per second.
- HUD now shows `T<tier>/<max-tier>`, adaptive/fixed mode, and a sampled `vis/near` object count
  so draw-call culling can be evaluated on-device.
- Tier changes and loaded settings are logged at info level.

# v0.1.0

- Adaptive quality governor with four tiers and hysteresis.
- Frame-time HUD showing fps, ms, tier, object visibility and particle count.
- On-screen and log diagnostics for measuring what actually costs frame time.
- Automatic restore of all modified engine fields when leaving a level or disabling the mod.
