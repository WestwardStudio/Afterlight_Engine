# Engine/Runtime/VFX

The visual effects module loads and validates `.aefx` particle-system assets, compiles
their emitter graphs into runtime programs, and simulates effect instances. The current
`.aefx` simulation path is CPU-based.

| Piece | Role |
|---|---|
| `vfx_program` | Validates and compiles an effect asset into the program an instance runs. |
| `vfx_instance` | One playing effect: emitter state, simulation step, parameters, stop / kill, and emitter-to-emitter sub-emission. |
| `vfx_world` | Owns playing instances; path-keyed asset cache, hot reload, quality level, global particle budget, distance culling, and reduced-rate stepping out of view. |
| `vfx_shapes`, `vfx_values`, `vfx_templates` | Spawn shapes, value inputs, and built-in starter effects. |

## Rendering support

The VFX render bridge extracts sprite, ribbon, and mesh-particle draw data from
`VfxWorld`. Sprite and ribbon geometry use the dedicated VFX RHI renderer. Mesh particles
are converted into world-space transforms and submitted as frame-local `RenderItem` entries
through Renderer3D's standard mesh, material, batching, and culling pipeline.

| Renderer | Current status |
|---|---|
| Sprite | Extracted, prepared, and drawn. |
| Ribbon | Trail geometry extracted, uploaded, and drawn through the VFX sprite renderer. |
| Mesh | Static mesh particles extracted and submitted through Renderer3D; per-particle transform, size, rotation/orientation, and alpha are applied. |
| Light | Particle color, radius, and intensity are extracted into bounded point-light candidates and merged with authored lights before the standard clustered-light upload. |

Particle light candidates use a separate 256-candidate extraction ceiling per frame. They compete with authored scene lights using the same view-contribution ranking and the existing 16-slot light budget; they do not create extra shader slots or cast shadows. Particle alpha scales light intensity, and invalid/non-finite candidates are discarded. Mesh particles use a separate 100,000-instance extraction ceiling per frame. Asset loading
is asynchronous; pending or failed mesh/material assets are skipped and reported through
Renderer3D frame diagnostics. Static meshes are supported; skinned mesh assets are currently
rejected by the VFX mesh submission path. A material must be assigned on the Mesh Renderer
or supplied by the mesh's imported surface material slots. The standard mesh pipeline keeps
its normal per-material instancing rules; materials without an instancing contract use the
existing per-item fallback. Particle alpha is applied as surface opacity; particle RGB tint
is not yet forwarded into the mesh material. VFX mesh particles are not currently included
in shadow-cascade extraction.

A renderer should only be described as fully supported when its asset validation,
compilation, runtime extraction, RHI submission, resource lifetime, and visible output
are all verified.

## Events

`EventOnDeath` and `EventOnCollision` can target a different emitter in the same
system. The runtime creates sub-emission records containing the target emitter, spawn
count, and world-space spawn position, then spawns particles in the target emitter while
respecting its enabled state and capacity.

This is emitter-to-emitter sub-emission, not a general event-payload or data-interface
system. Collision event generation depends on the supported collision update paths.

## Simulation target

The asset model exposes `Cpu`, `Gpu`, and `Auto` simulation-target values, but only
the CPU backend is currently implemented. Explicit `Gpu` requests fail compilation with
a diagnostic instead of silently running on the CPU. `Auto` currently resolves to CPU and
emits a warning. A production GPU VFX backend requires its own execution, memory,
synchronization, renderer-integration, and test path.

## Editor inspection

The VFX Editor exposes a read-only Particle Debugger alongside Compile Results.
It reads the selected emitter's live CPU preview state and displays particle identity,
position, velocity, age, lifetime, normalized age, size, rotation, spin, flipbook frame,
mass, and color channels. Attributes that the compiled program does not populate are
shown as unavailable rather than synthesized.

The PRISM table is virtualized and caps its visible model at the first 512 live particles
for predictable editor responsiveness. Selecting a row opens a live detail readout for
that particle. Selection is tracked by the runtime particle ID rather than its current
structure-of-arrays slot, so swap-remove compaction does not silently change which
particle is being inspected. A particle that dies is reported as no longer alive; a
particle outside the visible 512-row window remains identified but cannot be selected
from the current table view.

This is a runtime inspection view, not an asset authoring surface; inspecting the table
does not mutate the `.aefx` document.


## VFX profiling

The VFX Editor's Profiler tab reuses the PRISM frame-history and timeline widget. Profiling
is opt-in and enabled only while that tab is active. The preview records the complete
VfxWorld tick duration and measures each enabled emitter's actual StepEmitter CPU slices;
per-emitter costs are not estimated from particle counts. The emitter table reports live
particles, compiled capacity, measured CPU milliseconds, and each emitter's share of the
measured emitter CPU total.

The PRISM timeline contains CPU scopes for the VFX world tick and the measured emitter
updates. GPU timing, draw-call counts, and triangle counts are marked unavailable rather
than reported as zero because the current CPU VFX preview does not expose those metrics.
Profiling samples are transient editor data and are not serialized into the `.aefx` asset.
## Handles

`VfxWorld` hands out a generational `VfxHandle` for every effect it plays. A handle that
has ended (finished, stopped and drained, or killed) never reaches the effect that later
takes its slot. `VfxHandle::ToPackedInt64()` is the effect id a script holds.

## Starting effects from a game

An effect on a level object's ParticleEmitter is the engine's own
(`EngineCore::SyncVfxRuntime`). The effects a game starts by hand - a hit spark where a
bullet landed, a muzzle flash on a weapon bone, a trail behind a hand - go through
`Core::EffectAttachments` and these script functions (the Blueprint nodes in the
**Effects** category call the same ones):

| Function | Does |
|---|---|
| `effect.spawn(path, position, rotation)` | Starts the effect at a world place (rotation in degrees). Answers the effect id, 0 when it cannot start. |
| `effect.spawn_attached(path, object, bone, offset, rotation, follow)` | Starts it on an object, or on a bone of the skeleton at or under it when `bone` is named. The offset is in metres and turns with what it rides; the anchor's scale never stretches it. With `follow` it keeps moving with it. 0 when the file cannot be loaded or the object / bone does not resolve. |
| `effect.stop(id)` | Stops it emitting; what is already in the air finishes. |
| `effect.kill(id)` | Removes it at once. |
| `effect.is_playing(id)` | False once it has ended. An old id is stale, never another effect. |
| `effect.set_float / set_vec3 / set_color(id, name, value)` | Sets one of the effect's own parameters by name. False when the effect has no such parameter. |

Rules that hold for all of them:

- A **looping** effect plays until something stops it: keep the id, or use a non-looping
  effect for fire-and-forget.
- When the object an effect rides is destroyed, the effect stops emitting and stays where
  the object last was; when only the bone stops resolving (the skeleton is switched off)
  it keeps its last place and picks up again when the bone returns.
- Everything started by hand ends when Play ends and when the level is swapped.
- Every call fails closed (0 / false) without the game's services, on an empty path, on a
  non-finite number, or on an id that is not a live effect.

## Current limitations

- VFX simulation for `.aefx` is CPU-based. Explicit `Gpu` targets fail compilation;
  `Auto` selects CPU with a warning.
- Mesh particles currently support static meshes only. Skinned mesh assets are rejected;
  particle RGB tint is not forwarded into mesh materials, and VFX mesh particles do not
  cast shadow-cascade shadows.
- Particle Light Renderer candidates enter the standard clustered-light path, but share
  the existing fixed 16-light shader budget with authored lights and do not cast shadows.
- Events currently provide same-system emitter sub-emission with count and world position;
  they are not a general-purpose event payload system.
- A general reusable custom-module/Scratch Pad authoring and data-interface system
  is not established by the current asset/runtime model.
- No sample `.aefx` ships besides the starter templates.
