# Afterlight VFX GPU Simulation Architecture

Status: engineering design from the 2026-12-08 audit. This document does not claim that GPU simulation is implemented or enabled.

## Audited current state

- `VfxInstance` owns each emitter's particle state as CPU Structure-of-Arrays (SoA) vectors. The runtime mutates those vectors during spawn, update, collision, aging, and swap-remove compaction.
- `VfxWorld` creates and ticks `VfxInstance` objects but has no render-device or compute-system dependency.
- `ParticleRenderBridge::ExtractVfx` walks the CPU arrays and materializes CPU-side sprite, ribbon, mesh, and light batches.
- `IComputeSystem` and the RHI already expose compute programs, storage-buffer bindings, dispatch, buffer updates, and readback. Readback is explicitly a synchronizing cold path.
- `ParticleComputeSimulation` is a separate legacy `Scene::ParticleRuntime` workload. It uploads a packed AoS array, dispatches integration, reads the array back, and writes the result into CPU memory. It is not the VFX backend and must not be reused as if it were resident simulation.
- Vulkan compute dispatch is real in its dynamic-rendering replay path. The classic pre-1.3 path warns and skips compute dispatch. Any VFX backend must query/validate backend capability and preserve CPU fallback.

## Required ownership model

A GPU emitter must have one authoritative simulation owner per frame. It must never run the CPU and GPU simulation against the same live particles in the same step.

- CPU-owned emitters continue to use the existing `VfxInstance` SoA arrays.
- GPU-owned emitters keep persistent device buffers and GPU live-count/indirect-argument state. CPU readback is reserved for explicit inspection, diagnostics, save/debug workflows, or a deliberate backend migration.
- Backend selection is per emitter at initialization/compile time. If any required module, renderer, RHI capability, shader variant, or resource allocation is unavailable, that emitter remains CPU-owned. A failed GPU frame must not silently advance both backends or discard live state.
- Switching an already-running emitter between CPU and GPU requires an explicit, synchronized state migration. It must not happen implicitly on an arbitrary frame.

## First vertical slice

The first real resident slice should target a deterministic Sprite Renderer emitter with a deliberately small supported module set. The compatibility check must reject the whole emitter to CPU when any unsupported module or renderer is present; no partially simulated graph is allowed.

Initial candidate support set, subject to implementation and parity tests:

- Emitter scheduling: Spawn Rate and Spawn Burst.
- Spawn: Point and Sphere shape, constant/random-range scalar and vector inputs, initial velocity, lifetime, color, size, rotation, and deterministic per-particle ID/seed generation.
- Update: Gravity, Drag, Add Velocity, Linear Velocity, Color Over Life, Size Over Life, Rotation Rate, and normalized-age calculation.
- Lifetime: GPU-side age advance, expiration flags, prefix-sum/compaction, stable identity preservation, and GPU live-count update.
- Rendering: GPU-produced sprite instance records consumed by the existing sprite draw path without copying particle state to the CPU.
- CPU-only modules (initially collisions requiring scene/physics queries, event sub-emission, ribbons, mesh and light renderers, unsupported graph wires/parameters, and any unsupported value/module variant) force the entire emitter to CPU.

The candidate set is not a declaration of current support. Each entry becomes supported only when its shader implementation, ABI validation, runtime wiring, and backend tests land.

## GPU data and execution contract

- Define an explicit, versioned host/shader ABI. Use scalar component fields or aligned vector records with `static_assert` checks; never assume C++ `Vector3` layout matches GLSL `std430`.
- Keep persistent particle, spawn-command, alive/dead-index, scan/scratch, parameter, and indirect-draw buffers per GPU emitter. Grow capacity geometrically with checked arithmetic; never destroy a buffer while an in-flight submission can reference it.
- Use deterministic integer hash/seed logic shared by CPU and shader implementations. Preserve particle IDs through compaction and define spawn ordering.
- GPU spawning writes particle attributes directly into device buffers. GPU update stages operate on those buffers. Expiration and compaction remain on GPU; no per-step particle readback.
- Use explicit producer/consumer barriers for compute-to-compute and compute-to-vertex/SSBO/indirect consumers. Dispatches must be recorded outside render-pass markers.
- Render extraction must distinguish CPU batches from GPU batches. The GPU sprite path should bind the resident instance buffer (or a compute-generated render buffer) directly; it must not call `ExtractVfx` to rebuild those GPU particles on the CPU.
- Resource lifetime must follow the RHI retained-command-buffer lease/fence model. A buffer may be resized or retired only after every submission that references it has completed.
- Keep a CPU reference implementation for parity. Compare live counts, IDs, spawn order, expiration, and numeric attributes with documented floating-point tolerances where exact cross-device equality is not portable.

## Backend policy

- OpenGL compute and Vulkan dynamic-rendering compute are eligible only when their reported capabilities and required shader formats are present.
- Vulkan classic pre-1.3 replay is ineligible for GPU VFX simulation because its current replay contract skips compute.
- Null is useful for lifecycle, dispatch-recording, validation, and failure-path tests; it cannot prove shader arithmetic or visual correctness.
- A backend allocation/compile/dispatch failure before ownership transfer keeps the emitter on CPU. A failure after GPU ownership begins must either recover through a completed, validated readback/migration or stop that emitter safely; never run a second CPU copy from stale state.

## Acceptance gates

1. ABI/layout tests and shader reflection checks.
2. RHI capability tests for eligible and ineligible backends.
3. GPU spawn/update/expiration/compaction tests against the CPU reference over repeated frames, awkward floating-point inputs, zero/maximum capacities, and deterministic seeds.
4. Failure-injection tests for program creation, every buffer allocation, dispatch recording, submission, and resource retirement.
5. Renderer tests proving the sprite draw consumes GPU-produced instances without per-frame particle readback.
6. CPU fallback tests proving unsupported modules and unsupported devices preserve existing behavior.
7. CI on OpenGL/llvmpipe and Vulkan-capable runners before enabling `ParticleSimTarget::Gpu` in the editor.

Until every gate passes, `Gpu` remains rejected by the VFX compiler and `Auto` remains CPU fallback.
