# Afterlight asset optimization plan

Starting point is chitaa12/Afterlight_Engine master at b170b017d8c9c7e0027434dffde9358119dd877c.
The goal is a smaller install and faster first play with the same close-up movement and materials.
A source file, an imported project asset and a cooked copy have different owners. Keep the first two
intact during cooking. Keep existing GUIDs and support reopening older projects.

## What is already there

* The Asset module reads JSON animation versions 1–4 in an Animation envelope. Other envelope kinds
  can also use the .acast extension. The JSON summary reader scans every byte. ModelInput already
  skips take bytes when listing names or reading geometry. References can point to model.amodel#take
  and older model.asset#take. Both paths must work after export.
* The optional animation_clip_compression codec reduces keys and quantizes transform channels. Its
  normalized linear rotation interpolation differs from the graph's spherical interpolation. Its
  clip structure omits child-object and morph tracks. No normal cooker or graph call site uses it.
  The sequencer and graph already binary-search ordinary keys, but build bone lookup tables each step.
* Pack/asset_cooker validates native assets and GUIDs in a fresh staging directory, copies animations
  and models, builds mip chains and can encode portable textures. It retains all native content.
  It reads whole envelopes again to check for textures, including large models.
* EditorCore/editor_model_pipeline queues external sources, imports derived .amodel files, and
  extracts animation-only clips or embeds takes in models. FBX already keeps the rig in the mesh.
  The inspector also reads authored .arig siblings. Hiding by filename would hide real user assets.
  The FBX and glTF importers write .astd materials and register dependencies before the final mesh.
  glTF reuses images by index alone, even when the usage differs. Atomic writes of a single file do not
  guarantee that every dependency survived a failed batch.
* EngineCore registers async mesh, texture, material and clip loaders with AssetManager. Handles pin
  payloads. The manager counts CPU capacities, omitting child-object tracks in clips. SyncAnimation
  keeps up to 64 previously requested clips unconditionally, then protects entire libraries.
  The plugin animation service has a separate file load path. A database entry alone is metadata.
* MeshRenderer calls ResolveLodGroup3DLevel with hysteresis. Renderer3D already calls PlanTextureResidency.
  Directional shadows support distance fade. VFX already receives the frustum and camera. A policy
  decision is different from observed GPU deallocation. Measure both separately.

## Delivery order and acceptance

1. Measure the untouched loader, summary, catalog, active playback and retained capacities at
   100, 1000 and 3000 clips with model and texture catalogs. Repeat on the same host and fixture.
   Separate first process load from warm reads. Track peak RSS and avoid calling it VRAM.
2. Cook lossless, versioned binary animation in the existing envelope, including embedded takes.
   Keep the JSON authoring path. Compare every field, repeated times, arbitrary seeks, events,
   contacts, root displacement, world poses, transitions and loops. Reject malformed records before
   publication. Prefer exact constant channels and fast bracket access over unproven quantization.
3. Preserve the editor import flow and GUIDs. Stage and validate native output groups, test failure
   and reimport, and retain source files for reimport. Only explicitly generated rig dependencies
   may be hidden. Share textures only with matching color space, usage and content.
4. Measure idle, churn and active loads through the actual manager. Count nested allocations,
   release stale pins with a grace period, preserve active handles and keep prefetch bounded.
   Profile the PoseDrive search path before any separate integration. No trajectory changes.
5. Profile real scenes before altering mesh, MultiMesh, animation update rates, texture mips, shader
   variants, skinning, lights, shadows, fog or VFX. Protect nearby detail. Require hysteresis,
   capability fallbacks and safe GPU completion before recycling allocations. Keep QA44 separate.

## Release checks

Use the editor's Import, reopen, Play, loop, blend, seek and export workflow. Compare the same
camera, rig and movement on desktop and mobile. Record frame percentiles, GPU timestamps, peak
allocations and contact drift. A headless CPU test cannot certify these checks. Do not publish or
package a mobile build as part of this local review.

## Baseline before engine changes

Three fresh Linux processes per size, GCC 14.2, C++23, -O2. The generated fixture has 32 bones,
61 keys per bone, 2 events, 2 seconds of motion, 256 triangle models and 256 128-square raw textures.
Each clip file has a different GUID and repeats the same motion. Filesystem cache was not flushed.
The workload opens the real AssetDatabase, loads eight clips, one model and one texture, scans all
summaries, loads all clips one at a time and measures 60,000 looping StepSkeletalAnimationSequencer
updates with root extraction. Timings below are medians in milliseconds except where labeled.

| Clips | Clip bytes | Catalog | First 8 | Summaries | Load sweep | Step µs | Peak RSS KiB |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 100 | 32,167,300 | 7.59 | 58.58 | 412.46 | 724.89 | 8.88 | 5900 |
| 1000 | 321,673,000 | 16.02 | 59.76 | 4061.39 | 7470.33 | 8.72 | 6348 |
| 3000 | 965,019,000 | 61.44 | 90.47 | 14312.41 | 25772.87 | 9.07 | 7744 |

Eight clips accounted for 795,136 bytes at all sizes. The active model and texture accounted
for another 66,052 bytes. The catalog run does not ask for any payload before that step.
This tests CPU asset paths with a synthetic rig. Disk throughput, actual production motion,
GPU residency, physical Android performance and interactive editor Play remain separate checks.
Background compilation overlapped baseline collection. Use paired rechecks before interpreting
small timing differences. The accompanying evidence includes raw trials and a reproduction script.

## Cooked ACast comparison

The paired pass alternated the original and patched executables on matching fixtures.
Each row is the median of three fresh processes. Cache state is uncontrolled. The catalog
measurement includes path checks and metadata. The sweep reads every file one at a time.
A single update is one 32-bone character, with no rendering or search work.

| Clips | Format | Clip bytes | Catalog ms | First 8 ms | Summaries ms | Sweep ms | Active 8 bytes | Step µs | Peak RSS KiB |
| ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 100 | JSON | 32,167,300 | 10.01 | 76.77 | 427.29 | 708.32 | 795,136 | 10.40 | 5,888 |
| 100 | Binary | 5,152,800 | 11.07 | 2.43 | 2.15 | 16.37 | 450,112 | 6.03 | 3,424 |
| 1000 | JSON | 321,673,000 | 25.62 | 62.20 | 4,280.81 | 7,362.84 | 795,136 | 8.79 | 6,352 |
| 1000 | Binary | 51,528,000 | 24.03 | 1.53 | 18.91 | 177.93 | 450,112 | 4.92 | 4,352 |
| 3000 | JSON | 965,019,000 | 70.04 | 59.50 | 14,615.90 | 23,207.03 | 795,136 | 10.72 | 7,756 |
| 3000 | Binary | 154,584,000 | 62.88 | 1.72 | 29.92 | 473.31 | 450,112 | 4.92 | 7,008 |

Catalog-only times varied. There is no claim that catalog open became faster. Median RSS and
the engine's capacity counters measure different things. Results depend on constant position
and scale channels. A fully animated translation and scale track keeps all its keys.

The binary payload retains the AE Animation envelope. Its ACB v1 header carries total length,
flags, duration, counts and clip id. The metadata reader reads at most 180 payload bytes.
Full reads validate CRC, sizes, strides, times, IDs, parents, finite values and stream end
before publishing. The playback loader compacts constant position and scale at load time.
Editable loads return the original arrays. The graph and sequencer verify an estimated bracket
before falling back to binary search. They skip the per-frame name map only for matching ordered
rigs. The optional lossy reducer remains off for cooked output because its interpolation differs.
No SIMD, skinning, shader or LOD tuning is justified by this CPU-only fixture.

The tests compare local and world transforms, root displacement and event lists across seeks,
duplicate key times, reverse play, loops and two transition styles. They cover a synthetic contact
event and end-bone world transforms. Real foot sliding and visual continuity still require Play.
For reproduction, use evidence/reproduce.sh with a fresh output path on each revision. On the base
copy evidence/baseline-workload.cpp to Engine/Tools/performance/animation_workload.cpp first.
The focused tests use evidence/tests.sh with the source list in evidence/test-files.txt.

## Playback residency and Asset Table probes

The next matched run uses three fresh processes per case. The comparison executable links the
base graph, sequencer, icon worker and plugin service against the current asset ABI. It models
the original single-GUID handle map and uses the JSON files. Thus its accounting includes the
new rotation vector's empty object and the corrected size estimator. The updated executable
uses the registered playback loader with a 16 MiB test budget, two workers and the new pins.
Both use the actual manager, GC, graph evaluator and CPU PRISM drawing. These are subsystem
measurements. There was no desktop display, editor frame timing or manual Play.

| Clip count | Idle RSS KiB before / after | 32 graphs active RSS KiB | After stop RSS KiB | Process high water KiB | µs per graph step |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 100 | 4904 / 4944 | 7244 / 5408 | 7280 / 5420 | 7280 / 5420 | 10.54 / 4.32 |
| 1000 | 5532 / 5616 | 7824 / 6016 | 7860 / 6064 | 7860 / 6064 | 8.52 / 4.29 |
| 3000 | 7228 / 7344 | 9348 / 7592 | 9384 / 7636 | 9384 / 7636 | 7.09 / 4.81 |

* Idle manager payload was zero for each catalog. Catalog memory still grows with metadata.
  One graph and 32 graphs both held one clip, 100,160 bytes before and 56,264 after. We
  destroyed all graph instances after 1,200 updates and ran 60 idle frames. The old small map
  retained 100,160 bytes. The new map retained zero. The allocator kept pages in process RSS.
  The 30-frame, 16 MiB warm allowance excludes active clips. Pending search results can use
  two async requests per frame. This does not predict additional PoseDrive candidates.
* Plugin service payload plus track maps for 32 handles fell from 3,209,216 bytes in 32 entries
  to 56,392 bytes in one. Open time went from 352.33 ms to 9.03 ms with JSON and 0.53 ms cooked.
  Last-handle release expired the shared entry. These bytes remain separate from AssetManager.
  Reuse is scoped to a plugin and a file path, size and modification time. Writers preserving both
  size and timestamp can evade invalidation until all old handles close.
* 48 uncached visible icons in the 3,000-file fixture took 406 ms before and 28 ms cooked.
  Pixel storage halved from 7,471,104 to 3,735,552 bytes before any tile copies. Hashes matched.
  Warm reads took 2.56 and 2.30 ms. JSON still needs a full decode on a miss and its 516 ms
  median with the new worker was slower here. No JSON speedup is claimed. The paint path now
  requests visible tiles only and borrows the LRU pixels through paint. The probe times the
  worker and disk cache serially, excluding folder layout, scrolling and scheduling.

Run evidence/tests.sh, then evidence/resbuild.sh and evidence/resrun.sh with the matching
JSON and cooked fixture path prefixes produced by the two reproduce.sh runs. FreeType headers
and libfreetype.so.6 are needed. The 20 rows per trial in resident.csv include the two JSON
controls last. Graph columns after path are instance count, idle KiB, first load ms, µs per
step, live payload bytes, active KiB, stopped bytes, stopped KiB and peak KiB. Icon columns
are cold ms, warm ms, bytes, current KiB, peak KiB and pixel hash. Plugin columns are load ms,
entries, bytes, current KiB, released KiB, peak KiB and sampled rotation component.

## Native model import transaction checkpoint

FBX and glTF/GLB registry import now stage new model/texture/material/hierarchy artifacts as
one batch, validate output and referenced identities before publishing and preserve registered
GUIDs on reimport. Embedded animation takes are registered as model paths; the model owns its
skeletal rig, and no generated standalone rig is needed. Authored independent rigs and loose
clips are retained. Legacy `.asset` texture paths remain valid. The model cache rejects missing
materials, missing or wrong-kind texture headers, and missing embedded-take registry identities.
An import queue regression covers recovery of a deleted generated material without changing
its GUID. The existing caller normalizes queued inputs to absolute paths; the new FBX queue
fixture was corrected to match this contract (the take was already published with the right GUID).

Focused native tests: 334 passed, zero failed, including cooked playback, importer queue,
FBX/glTF, asset database, and cooker suites. Full engine build and graphical Play remain
unverified because the development environment lacks X11 development support/display.
The editor source pipeline still retains original copies of sources for existing reimport and
project-index behavior. A deliberate, provenance-aware Keep Source/discard-staged-source
workflow is still required; do not delete existing Content files or originals by filename.
Additional LOD policies, texture/model GPU residency and physical device measurements remain
future stages. No renderer or PoseDrive changes are included.
