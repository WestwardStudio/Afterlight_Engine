# Editor responsiveness and visible assets

## Scope

The Asset Table grid now computes the full scroll extent immediately. It realizes viewport rows with a one-line margin and retains focused or captured tiles. Overlapping tiles keep their identity. The original complete path order, selection model, drag handlers and keyboard handler remain in place. The scroll offset survives a refresh within the same folder, filter and shelf. Mesh and material readbacks run in the editor update with a cooperative two millisecond budget. One readback may exceed that. Tiles pin shared pictures independently of the 96-entry readback cache. Animation and texture icons still use the existing visible paint path.

Pose Database and Pose Search opt into deferred clip inspection. Other document callers keep synchronous behavior. Database cells request metadata in batches of up to 32. The editor resolves GUIDs and checks the path again at publication. New document generations invalidate outstanding results, including undo and redo. Name and tag searches can skip inspection when metadata cannot match. Metadata-dependent filters finish in batches with a progress label while the previous list stays available. A filter can require every summary. The table still holds the complete matching ID order.

Selected previews and the automatic Schema reference use one plugin reader. Superseded slots discard late results. Closing a window cancels publication and drops its preview. Plugin shutdown joins the reader. An in-flight file read can finish before the next request runs. The Statistics pane reports file size on open. Choose **Inspect saved index** for full validation and counts. A build or search still loads and validates the index. Explicit schema reference changes, match playback and search can still do synchronous work. Search algorithms, motion data, source assets and QA44 are unchanged in this increment.

## Native evidence

Linux x86-64 cloud Xeon Platinum 8573C, GCC 14.2, C++23, O2. No display or Wayland session. All times below are milliseconds. These are native component timings. They exclude display, full editor event dispatch, rendering, GPU and frame presentation.

### Asset grid

Real PRISM ScrollView, Widget and original versus new TileGrid with named lightweight test cells. Six open and close cycles, 480 scroll layouts per case. The old grid appends batches of 256 without idle time or the editor time cutoff. Measurements exclude catalog enumeration, filtering, sorting, icon rendering and actual editor tile creation. Peak RSS is the entire benchmark process. Max live counts sample scroll layouts.

|Entries|First layout old / new|Scroll p95 old / new|Worst old / new|Max live old / new|Peak KiB old / new|
|---|---|---|---|---|---|
|1,000|0.136 / 0.076|0.036 / 0.020|0.250 / 0.162|1,000 / 80|2,448 / 1,936|
|10,000|0.696 / 0.198|0.511 / 0.020|31.234 / 0.163|10,000 / 80|6,672 / 1,936|
|36,000|0.272 / 0.037|2.169 / 0.041|9.159 / 0.609|36,000 / 80|19,316 / 1,936|

At 36k the first layout held 256 versus 60 cells. Median time to full scroll extent was 130.486 versus 0.009. Warm first layout was 0.033 versus 0.009. The paired pane test alternated between a 36k tile grid and 10k list. Across 480 switches and scrolls, p95 fell from 2.387 to 0.013 and worst from 6.928 to 0.268. Maximum combined cells fell from 46,000 to 109. The 32 whole-grid replacements took 22.829 versus 0.012 at p95. Checks cover hit targets, reverse scroll, resize, retention with a simulated capture predicate, release, and replacement at the same offset.

### Pose documents

The native harness opens serialized synthetic libraries at 1,000 and 4,096 rows using the eager default and deferred option of the same document implementation. Every ID resolves to the included 51,528-byte cooked stride fixture from the previous native workload. Its SHA256 is 5bd45410bfd344763ba61e0964937ebc9dc3e74aafd90558e10599f195387949. This exercises real summary reads and playback decoding with strong file-cache reuse. No production motion bank was available. First open means first document open in the harness, without flushing OS caches. Summary and selection polling is continuous. Editor frames can add latency.

Across three repeat processes the 4,096-row first open took 27.00–51.38 eager versus 8.69–8.75 deferred, with 4,096 versus zero initial file inspections. First 24 summaries completed by 9.06–9.21 from open. In repeat one, warm reopen median/p95/max over 31 cycles was 24.35/31.03/31.81 versus 9.08/13.07/13.60. The whole-bank summary pass took 55.35 with a worst pump of 2.05. Selected playback decode through completion took 0.125/0.306/0.355, including queueing. Peak process RSS for both modes together was 10,600 KiB. See doc-final.log for the separate build-run sample including a slower 1k deferred reopen maximum of 44.48 versus 21.10 eager. No frame-time guarantee follows from these results.

Assertions cover untouched offscreen rows, stale generations, all-row completion, edit/undo/redo and dirty state, a blocked worker followed by 1,000 superseding selections and an independent slot, playback decoding, stopped trace capture, the 256-frame ring and inactive endpoint. The test uses native document callbacks and the reader with the asset decoder. It does not instantiate the plugin host, render bones or simulate manual Play.

## Audit and remaining validation

Entity refresh skips inactive documents and refreshes its asset drawer only when shown. Components, details and blueprint refresh still run for active documents. The montage path checks the selected file and library periodically and can synchronously load those files. Live Trace recording belongs to the graph. An inactive endpoint exits via its recording flag. The hidden inspector skips trace refresh and the unfocused desktop inspector has a 250 ms throttle outside replay. Schema still opens and parses its own document synchronously. Full-list fact construction, folders, column mode, filter application and sorting can still cost time. No tuning changes were made to Entity or graph recording.

Manual Editor Play remains pending. On a graphical system open the Asset Table, Pose Database, Entity Editor, Live Trace and Pose Schema together. Repeat open, close, switch, drag, keyboard selection, rapid scrolling, resize, filter, edit, save, undo, reimport and project switch. Verify selected and missing clips, the bone picker, trace off/on, schema links, search and index inspection, rendered thumbnails, focus and capture. Measure actual first paint, content ready, frame percentiles, GPU resources and working set. No desktop or device FPS result is claimed.

## Reproduction

Apply changes.patch at the base in BASE.txt. The incremental patch is relative to the prior verified tree in evidence/visible/trees.txt. Use one patch only. Extract evidence/visible into a clean sibling directory named vpass. Use the engine Linux ThirdParty checkout, .aebt/tp_lib/Linux static libraries, JPEG and FreeType headers and runtimes and the sibling build include paths from extra.sh. Run bash ../vpass/replay.sh from the checkout. The scripts describe the build layout and dependencies used here. This run reused existing unchanged native regression objects and their linked test binary. The clean replay wrapper is provided for reproduction. The new document and PRISM harnesses were compiled and linked separately. All seven changed translation units passed syntax checks with warnings logged. The existing native binary passed 372 tests plus 25 shuffled runs of 28 selected tests. Those suites do not cover the newly wired window callbacks. Refer to grid.log, panes.log, doc-final.log, doc-repeat.log, finalsyntax.log, tests.log and shuffle.log.
