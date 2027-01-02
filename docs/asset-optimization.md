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

## Native-only new external file drops (separate from the previous release checkpoint)

The new native-first route is used by the editor's individual file import and drop entry points.
Supported FBX/glTF/GLB models import directly into a native `.amodel` in the selected Content
folder; a skeletal rig remains embedded, and embedded takes use the lossless binary representation.
Animation-only FBX and GLB/glTF inputs publish all successfully converted takes as native `.acast`
without a raw source copy. Newly imported animation clips use lossless binary storage that tool reads
expand on demand. Both paths retain external originals. Existing authoring sources, native file/name
collisions and folder imports are protected; the editor exposes Import Files (Keep Source) for the
original reimportable source-tree path. Native-only fresh drops do not silently overwrite a native
asset (explicit source provenance/reimport workflow remains future work). Unsupported incomplete
models fail rather than claiming every dependency was converted. A shared GLB external image used
as color and as linear normal data generates correctly distinct role textures; same-role usages share
one GUID. Strict reimport refuses missing referenced resources, preserving the previous native model
and GUIDs. The current glTF mesh importer does not combine multiple separate meshes: strict native
mode rejects such a document instead of presenting a partial import as complete. Temporary picker
copies are retained when conversion fails or cancellation occurs, rather than deleting unprocessed
input. No existing project file is automatically removed. The native-only editor path saves the
registry before considering a picker copy complete.

Focused native tests: 337 passed, zero failed, including original FBX/GLB source retention, exact
binary animation-only take data, standalone rig handling, multiple animation takes, external resource
role separation, incomplete reimport rollback, and previous asset regressions. Four changed editor
translation units and an isolated new headless editor entry-point test pass syntax checking; actual
full editor/test link and manual GUI Play are not verified in this environment. Full CI for this
separate change remains necessary. No new APK, no production source migration, and no quality cuts.

## Dormant GPU texture residency and mip-tail candidate (not yet release-verified)

The previous renderer's texture-residency planner recorded a `residentMip` that did not actually
change the GPU texture allocation; every request used the maximum viewport size rather than actual
screen coverage. CPU AssetManager already collects unreferenced handles, and mesh distance LOD runs
before loading. No physical streaming speedup is attributed to the old planner. This candidate marks
planned choices separately from real mip updates, retires dormant material/texture cache entries
with the existing textureStreamingEnabled setting and a configurable 600-present grace period,
limits sweeps to 8 entries per category and protects active standard material references, graph slot
texture handles, sky/LUT, VFX and recent direct uses. Present epochs prevent retirement between
panes of one presentation; the backend manages fence-delayed Vulkan resource destruction. Erased
textures also release their metadata entries. Mesh cache retirement is deliberately deferred because
skinned resources can share the base index buffer. No resolution downgrade is enabled.

`SelectTextureMipTailUpload` validates a packed 2D source chain and creates a correctly sized tail
view preserving original format, color space and exact mip bytes. The 1024 to 256 first-mip test
allocates only the tail (less than 1/15 the source chain byte count) through the actual Null RHI;
block-compressed, non-power-of-two and malformed input cases also pass. These 2 focused Null RHI
checks validate allocation contract, not measured physical VRAM or FPS. Native material-cache
retirement/recovery renderer integration regression is added and syntax checked, but not linked/run
in this cloud. The tail helper is not yet connected to automatic scene-driven mip reallocation:
that must use real per-material projected coverage, hysteresis, budget and guarded lifetime.

The existing pure residency policy also undercounted the rest of each allocated mip chain and
waited until coverage was greater than twice the current mip extent before promoting. The local
candidate now budgets the complete tail in texels, requests an earlier promotion, handles non-finite
importance and invalid extreme dimensions, and uses bounded mip counts and saturated arithmetic.
All 14 focused planner tests pass, including the three new regressions. Byte budgets by actual
format and scene-driven allocations still require separate runtime verification.

The next local diagnostic replaces the fictitious full-screen request for each cached texture
on every frame with an infrequent sample of visible static-mesh receivers. It projects all eight
bounds corners and preserves off-screen extent; malformed / near-plane-crossing bounds produce
no estimate. Shared texture GUIDs use the maximum observed footprint. The reusable scratch
vectors and map sample once per 30 presentation epochs (not each editor view). These estimates
do not represent UV derivatives, primitive/special-pass consumers or full residency eligibility;
they remain diagnostics and cannot drive GPU mip changes. The pure planner has 16 passing tests
including perspective distance, near-plane refusal and orthographic out-of-screen bounds.
The two changed renderer translation units and added renderer integration test pass syntax
checking; the actual renderer regression is not linked/run here.

## Dormant imported mesh GPU buffer candidate

The static imported mesh cache previously retained GPU vertex/index buffers until reload or
renderer destruction. The candidate timestamps every lookup/creation using the existing
presentation epoch. It scans at most once per 60 presents, retires at most eight valid dormant
entries per sweep after 600 presents (configurable through Release Idle Mesh Buffers), and
uses the same backend destruction path as hot reload. The actual index handles borrowed by
skinned meshes are protected, including between views. Primitive, terrain, VFX and skinned
vertex caches retain their existing ownership policies; this does not alter geometry, CPU
asset ownership or mesh LOD selection. Failed-upload memo entries remain unchanged.
The static mesh test captures real bound buffer handles, checks repeated views do not age them,
checks retirement after idle presents, then reuploads and verifies active handles. The existing
skinned pose regression additionally exercises active shared index retention and eventual
retirement. Four changed engine/renderer units and the integrated regression test source
syntax-check successfully. Native Null renderer integration and device measurements remain
pending; no measured VRAM or FPS improvement is claimed yet.

## Linked local renderer validation

The four focused renderer regressions now run against the actual Renderer3D implementation and
NullRenderDevice, not merely syntax checking. A separately linked executable also runs the entire
existing renderer_3d_tests.cpp suite: 164/164 tests passed before and after the test-only reliability
fix. The first 30-round shuffled focused stress run had one pre-existing yield-count timeout
while waiting for a worker to load a skinned mesh under concurrent compilation, before any
eviction assertion. The test now uses a bounded five-second real-time deadline and fails if the
asset handle reports failure. After recompilation, 30/30 shuffled rounds (120/120 checks) passed.
Existing focused asset, Null mip-tail and pure planner checks remain 337/337, 2/2, and 16/16.
These are separate executables; no physical GPU VRAM or frame latency claim follows from them.
No Vulkan ICD was available on the host. Before enabling automatic mip-tail streaming, compare
visible → dormant beyond grace → return to the same view, with the policy disabled and enabled;
include the active shared skin index and a texture used in two views. Measure actual allocated
and retired bytes, peak old+new+staging while in flight, return-frame upload and timing percentiles,
and output equality. Preserve full quality for untracked consumers and unknown UV sampling.

## Incremental streaming and scene pass

The starting ZIP was Afterlight-Assets-consolidated-native-import-residency-tested.zip,
SHA256 ab6d92d0f862db32c587a16643ad89b40dbcc4e2971ed43fbc9a3a12b340ded3.
Its changes.patch matched the working diff byte for byte. It was reapplied to a separate
checkout of the base at the top of this document. The incremental patch in evidence/pass
applies to that prior candidate. Use only changes.patch on a fresh base checkout.

### What was measured

The renderer and scene tests use GCC 14 C++23 and the linked local Null backend. The renderer
and scene translation units used -O0. Existing reusable dependency objects include -O2 builds.
These short synthetic timings identify hotspots, with no prediction of shipping frame times.
The reference shader and UI build instructions remain in evidence. Run evidence/pass/reproduce-pass.sh
after the earlier native and renderer build steps. The comparison logs use the identical new test
inputs with the prior implementation, before editing the relevant translation units.

| Probe | Prior median | Candidate median | Scope |
| --- | ---: | ---: | --- |
| Single raw 2048² RGBA level | 1384 µs | 3.09 µs | Prepare bytes and call Null CreateTexture, 12 trials |
| Full 12-level chain | 1726 µs | 1697 µs | Same probe, full packing retained |
| Scene Load, 100 entities | 4.36 ms | 0.59 ms | 3 disk reads of a reverse chain |
| Scene Load, 300 entities | 69.09 ms | 2.17 ms | Same |
| Scene Load, 600 entities | 502.22 ms | 5.08 ms | Same |
| Cull 4096 candidates 100 times | 97.37 ms | 65.65 ms | 5 trials using repeated placements |
| Native staged search, 256 queries | 249.36 ms | 169.90 ms | 5 paired -O3 trials, 8192 rows, 64 dimensions |

* The existing background import queue and manager already schedule work. Mesh visibility
  refreshes pending handles on each walk. A renderer texture request that lost its last
  consumer during load could instead keep a completed payload indefinitely. The added test
  failed on the prior candidate with 4,194,304 bytes still held. The new sweep drops up to
  32 expired request handles per sweep after the configured idle interval. Active requests
  refresh their present epoch. AssetManager retains jobs and other owners independently.
  The test observes zero counted bytes after collection and a valid upload on reuse.
* Single raw levels now borrow the immutable pinned payload through CreateTexture, removing
  16,777,216 temporary bytes in the probe. The full chain still stages 22,369,620 bytes.
  UploadProbe compared every byte. Null validates the descriptor and span and discards the
  upload. Its handles prove resource lifetime only. These byte counts describe CPU data.
* SceneSerializer already prepares JSON independently from restore. Restore now borrows the
  parsed entity records, indexes sparse local IDs and walks parent edges iteratively. The
  former repeated linear searches scaled poorly with depth. Cycles fail before ECS creation.
  A single root with parent -1 is accepted. Missing external parents remain roots.
* MeshRenderer already resolves authored distance LOD before load and uses spatial clusters.
  Fully interior clusters now bypass redundant per-item plane tests with a floating point
  margin. Boundary clusters retain individual checks. The test compares emitted transforms
  and depths against unclustered culling. LOD distances, shadow rules and skinning are unchanged.
* PoseDrive's native node also calls a staged scorer separate from the Rust linear, KD and VP
  searches. The staged path now computes the ordered continuity dimension list once per query.
  No ranking weights, callbacks, search indexes or keys changed. All five winning rows and
  score bits, and priority, matched for 256 synthetic queries covering 32 headings, steady and
  changing motion, previous winners and signed penalties. The Rust 1.97 toolchain was absent.
  The full plugin, Rust backends and gameplay were not exercised.

### Remaining release gates

The existing static coverage sample misses other views and consumers. Vulkan CreateTexture
in vulkan_render_device_resources.cpp still calls vkQueueWaitIdle on upload. Enabling active
mip exchanges there would add a queue stall and could downgrade shared data. This pass
keeps full-quality uploads and the existing deferred destruction route. It adds no GPU wait.
Active mip streaming, device allocation and completion measurements, GPU budgets and visual
quality on hardware are still open. This host had no display or /dev/dri. No manual editor
Play, physical FPS, mobile test, APK, remote publication or QA44 changes were made.

### Final checks

The final linked run passed 408 tests across 11 suites in 30.659 seconds, including the
standalone upload probe. All 20 shuffled repeats of six renderer checks passed (120 checks).
The median six-test run was 385.5 ms and the slowest was 486 ms. The deliberate prior-version
failure is recorded in red.log. See final.log and final-stress.log for the candidate.
