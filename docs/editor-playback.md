# Entity selection and Live Trace during playback

The Entity Editor now updates selection on the existing PRISM tree when its structure and labels match. A preorder pass collects the exact selected IDs. It borrows nonempty names during hashing and keeps the existing fallback for unnamed entities. Reordering, generation changes, renames and document switches still invalidate the tree. The full tree traversal remains because runtime and authoring changes can occur independently. No new time throttle or stale document cache was introduced.

Live Trace copies one complete decision into an immutable shared object when recording. The inspector and replay take references under the capture lock. Eviction cannot change a pinned decision. Repeated reviews of that decision skip deep equality checks. The original 256 decisions and 1,440 replay entries remain bounded. The graph retains its own history. No winner, continuation, candidate, timing or trajectory fields are removed.

## Audit

Entity refresh already skips inactive documents and gates the asset drawer. Visible component refresh used to include every selection bit in its rebuild signature, clearing all nodes on a change. Details, structural collider checks, graph panels, sequencer and designer remain separate costs. They were not instrumented end to end. Live Trace already stops capture when leaving its workspace, throttles the unfocused inspector, gates recording on the endpoint, and uses the last decision rather than serializing the entire ring. Reading that decision previously copied the full nested payload even for a frozen inspection or repeated replay frame. This increment changes neither the runtime search nor graph stepping, focus policy, timeline cadence or editor layout.

## Measurements

Headless Linux x86-64 GCC 14.2 C++23 O2. Three runs each in old/new/new/old/old/new order. Numbers below are microseconds, with the median of each run's median and p95, then the single worst observed sample. New calls count instrumented ordinary C++ operator new per operation. See summary.csv and stress.log for bytes, RSS and smaller cases.

|Operation|Prior median / p95 / worst|Candidate median / p95 / worst|New calls before / after|
|---|---|---|---|
|First 4,096-node tree, one sample per process|597 / 597 / 1151|509 / 509 / 591|12336 / 8240|
|Forced warm rebuild|715 / 1026 / 1089|641 / 947 / 1015|12309 / 8212|
|Unchanged refresh|329 / 521 / 1197|267 / 389 / 860|4099 / 3|
|Selection change|721 / 1160 / 45901|291 / 484 / 4458|12309 / 4|
|Rename and check|768 / 1120 / 2089|688 / 1051 / 1376|12311 / 8214|
|Capture, replay and inspector read|14.39 / 65.71 / 3203|6.31 / 8.88 / 2636|302 / 101|
|Frozen read and equality check|3.64 / 5.36 / 1392|0.54 / 0.57 / 3174|100 / 0|

Process peak through trace review reached 24,816 versus 21,868 KiB. Capture alone rose from 2.802 to 2.825 microseconds median and used about 13 extra bytes per decision. Stopped recording allocated nothing in both cases. Frozen read worst time increased despite lower typical time. Wall-clock tails vary substantially. The unchanged 4,096-entry document workload had identical allocation counts and first-open medians of 9.75 and 8.54 ms. No document parsing improvement is attributed to this patch.

## Coverage and limits

The harness extracts the checkout's actual RefreshComponents, Hash and RememberReplayDecision bodies and runs them against linked PRISM TreeView and actual PoseDrive capture, replay and document code. The scene facade supplies synthetic flat hierarchies, selection, labels, adjacency, empty icons and no widget mode. The native serialized library contains 4,096 authored rules with deferred inspection. Synthetic decisions draw IDs and names from this library with 96 channel costs and three 32-point paths. The timed trace case includes exact frame comparisons. It excludes graph search, SDK widget formatting, replay rendering and frame presentation. First use is process-local without filesystem cache flushing.

Tests check selected rows and labels, cleared and multiple selections, reordered mapping, library edit/undo/redo, exact selected/continuing/candidate payloads, duplicate inputs, eviction, pinned old frames, disconnect, stop and concurrent reads during 50,000 writes. All six stress processes passed. All three affected translation units compiled to native objects including the graph consumer. The existing 372-test regression binary and 700 shuffled checks passed separately and do not exercise the new window wiring.

No graphical desktop was available. Manual Play, actual window opening and switching during motion, keyboard, drag, rename focus, actual gameplay winner sequences, GPU costs and physical frame latency remain unverified. On a desktop, record a graph during Play, scrub and freeze decisions, switch entity selection and undo renames, check collapsed and filtered trees and toggle hidden panels while comparing the displayed paths, winner and continuation against the baseline.

## Replay

Apply changes.patch at the commit in BASE.txt. The increment under evidence/playback applies only to the previous tree in trees.txt. The previous source archive is Afterlight-Assets-visible-editor.zip, SHA256 109c9968d55f8603bca7b646fb358ffbad0d63d64367358a3e2b7702ca566edf. Alternatively reverse only the playback increment in a copy of the cumulative candidate to obtain the prior tree.

Use sibling directories virt for the prior checkout, playperf for the candidate and ppass for extracted evidence/playback. Use fresh object directories, the Linux dependencies described in evidence/visible and the same ThirdParty headers in both checkouts. From playperf run bash ../ppass/replay.sh. The original run reused the unchanged PoseDrive document objects from the preceding pass and reused unchanged PRISM objects for the candidate. The wrapper rebuilds those dependencies. For the separate regression suite see evidence/visible/replay.sh. The paths files list incremental and cumulative changes respectively. All changes are local.
