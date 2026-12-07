# PoseDrive Phase 2 Benchmarks

Search backends compared on the same databases: linear scan (scalar and AVX2 kernels), KD-tree and VP-tree. Every
backend returns exactly the same neighbours as brute force (verified in `Tests/posedrive_search_tests.cpp`); these
numbers are only about speed.

## How to reproduce

Build a release binary of the PoseDrive tests (a Debug build gives meaningless numbers) and run:

```bash
POSEDRIVE_BENCHMARK=1 POSEDRIVE_BENCHMARK_OUT=bench.md POSEDRIVE_BENCHMARK_QUERIES=200 <test binary> --gtest_filter='*Benchmark*'
```

`POSEDRIVE_BENCHMARK_SIZES=a,b` overrides the sample counts (default 10k, 100k, 1M). Queries are k = 8 nearest
neighbours, no tag filter, single thread.

## Machine

4 vCPU Intel Xeon @ 2.10 GHz (virtual machine, AVX2 available, shared host so expect noise), Linux, release build.

## Results

Latency is per query in microseconds. "rows evaluated" is the mean number of rows whose distance was computed.

| samples | dims | data | quant | backend | kernel | p50 us | p95 us | p99 us | rows evaluated | image MB | index build s | load ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 10000 | 32 | manifold | f32 | linear | scalar | 154.5 | 205.0 | 271.7 | 10000.0 | 1.4 | 0.0 | 3.1 |
| 10000 | 32 | manifold | f32 | linear | avx2 | 62.2 | 86.3 | 112.9 | 10000.0 | 1.4 | 0.0 | 3.1 |
| 10000 | 32 | manifold | f32 | kd-tree | avx2 | 177.0 | 358.5 | 481.0 | 9378.7 | 1.4 | 0.0 | 2.5 |
| 10000 | 32 | manifold | f32 | vp-tree | avx2 | 74.6 | 154.8 | 230.2 | 3942.0 | 1.5 | 0.0 | 2.7 |
| 10000 | 64 | manifold | f32 | linear | scalar | 228.0 | 279.5 | 362.6 | 10000.0 | 2.6 | 0.0 | 5.9 |
| 10000 | 64 | manifold | f32 | linear | avx2 | 124.9 | 171.2 | 343.0 | 10000.0 | 2.6 | 0.0 | 5.9 |
| 10000 | 64 | manifold | f32 | kd-tree | avx2 | 327.4 | 378.8 | 406.0 | 9983.5 | 2.6 | 0.0 | 4.5 |
| 10000 | 64 | manifold | f32 | vp-tree | avx2 | 113.6 | 176.5 | 217.9 | 4105.8 | 2.7 | 0.0 | 4.5 |
| 10000 | 64 | uniform | f32 | linear | scalar | 357.1 | 458.3 | 1153.6 | 10000.0 | 2.6 | 0.0 | 5.4 |
| 10000 | 64 | uniform | f32 | linear | avx2 | 130.6 | 177.1 | 212.7 | 10000.0 | 2.6 | 0.0 | 5.4 |
| 10000 | 64 | uniform | f32 | kd-tree | avx2 | 433.7 | 720.8 | 1340.6 | 10000.0 | 2.6 | 0.0 | 3.8 |
| 10000 | 64 | uniform | f32 | vp-tree | avx2 | 448.3 | 862.3 | 1609.1 | 9996.0 | 2.7 | 0.0 | 4.6 |
| 10000 | 64 | manifold | u8 | linear | scalar | 407.7 | 669.6 | 725.1 | 10000.0 | 0.8 | 0.0 | 1.7 |
| 10000 | 64 | manifold | u8 | linear | avx2 | 86.3 | 139.7 | 174.5 | 10000.0 | 0.8 | 0.0 | 1.7 |
| 10000 | 64 | manifold | u8 | kd-tree | avx2 | 143.6 | 257.0 | 331.9 | 9984.9 | 0.8 | 0.0 | 1.1 |
| 10000 | 64 | manifold | u8 | vp-tree | avx2 | 75.8 | 132.6 | 167.6 | 4228.4 | 0.8 | 0.0 | 1.2 |
| 100000 | 32 | manifold | f32 | linear | scalar | 1712.9 | 2365.0 | 2427.8 | 100000.0 | 13.7 | 0.0 | 31.7 |
| 100000 | 32 | manifold | f32 | linear | avx2 | 899.4 | 954.8 | 986.3 | 100000.0 | 13.7 | 0.0 | 31.7 |
| 100000 | 32 | manifold | f32 | kd-tree | avx2 | 2060.8 | 3160.3 | 3433.1 | 46826.5 | 14.2 | 0.4 | 23.9 |
| 100000 | 32 | manifold | f32 | vp-tree | avx2 | 334.1 | 632.0 | 745.0 | 7457.5 | 14.5 | 0.0 | 25.2 |
| 100000 | 64 | manifold | f32 | linear | scalar | 1937.1 | 2004.6 | 2163.7 | 100000.0 | 25.9 | 0.0 | 49.6 |
| 100000 | 64 | manifold | f32 | linear | avx2 | 1337.8 | 1473.7 | 1738.6 | 100000.0 | 25.9 | 0.0 | 49.6 |
| 100000 | 64 | manifold | f32 | kd-tree | avx2 | 2992.3 | 4221.5 | 4691.5 | 86854.4 | 26.4 | 0.8 | 40.7 |
| 100000 | 64 | manifold | f32 | vp-tree | avx2 | 358.0 | 624.5 | 804.6 | 7223.1 | 26.7 | 0.1 | 54.5 |
| 100000 | 64 | uniform | f32 | linear | scalar | 3190.8 | 5186.5 | 6184.5 | 100000.0 | 25.9 | 0.0 | 54.1 |
| 100000 | 64 | uniform | f32 | linear | avx2 | 1907.7 | 2120.3 | 2174.7 | 100000.0 | 25.9 | 0.0 | 54.1 |
| 100000 | 64 | uniform | f32 | kd-tree | avx2 | 5848.0 | 6064.4 | 6203.4 | 100000.0 | 26.4 | 0.8 | 49.6 |
| 100000 | 64 | uniform | f32 | vp-tree | avx2 | 5385.5 | 7652.1 | 10403.9 | 99997.3 | 26.7 | 0.1 | 46.9 |
| 100000 | 64 | manifold | u8 | linear | scalar | 3689.7 | 4280.5 | 4934.1 | 100000.0 | 7.6 | 0.0 | 13.6 |
| 100000 | 64 | manifold | u8 | linear | avx2 | 1059.2 | 1152.0 | 1194.7 | 100000.0 | 7.6 | 0.0 | 13.6 |
| 100000 | 64 | manifold | u8 | kd-tree | avx2 | 3838.7 | 5129.7 | 7173.3 | 86736.2 | 8.1 | 0.8 | 11.1 |
| 100000 | 64 | manifold | u8 | vp-tree | avx2 | 263.9 | 462.7 | 519.3 | 7085.4 | 8.4 | 0.1 | 11.6 |
| 1000000 | 32 | manifold | f32 | linear | scalar | 26938.7 | 39477.3 | 47430.8 | 1000000.0 | 137.3 | 0.0 | 359.8 |
| 1000000 | 32 | manifold | f32 | linear | avx2 | 17014.8 | 25013.5 | 25757.2 | 1000000.0 | 137.3 | 0.0 | 359.8 |
| 1000000 | 32 | manifold | f32 | kd-tree | avx2 | 9895.6 | 23876.6 | 37624.1 | 87389.7 | 142.1 | 7.0 | 343.3 |
| 1000000 | 32 | manifold | f32 | vp-tree | avx2 | 723.3 | 1428.5 | 1931.2 | 8566.2 | 145.0 | 1.2 | 431.2 |
| 1000000 | 64 | manifold | f32 | linear | scalar | 47529.8 | 53386.7 | 68757.4 | 1000000.0 | 259.4 | 0.0 | 656.1 |
| 1000000 | 64 | manifold | f32 | linear | avx2 | 36132.8 | 48722.3 | 53035.5 | 1000000.0 | 259.4 | 0.0 | 656.1 |
| 1000000 | 64 | manifold | f32 | kd-tree | avx2 | 33938.1 | 55059.2 | 66346.4 | 304056.7 | 264.2 | 16.7 | 628.7 |
| 1000000 | 64 | manifold | f32 | vp-tree | avx2 | 729.0 | 1394.6 | 1828.2 | 7407.3 | 267.0 | 1.2 | 711.0 |
| 1000000 | 64 | uniform | f32 | linear | scalar | 53625.3 | 70151.8 | 91641.8 | 1000000.0 | 259.4 | 0.0 | 527.4 |
| 1000000 | 64 | uniform | f32 | linear | avx2 | 37100.8 | 46016.7 | 47579.2 | 1000000.0 | 259.4 | 0.0 | 527.4 |
| 1000000 | 64 | uniform | f32 | kd-tree | avx2 | 147928.5 | 218989.9 | 241838.2 | 1000000.0 | 264.2 | 16.4 | 677.4 |
| 1000000 | 64 | uniform | f32 | vp-tree | avx2 | 145551.5 | 199671.1 | 233911.2 | 999998.1 | 267.0 | 1.7 | 812.8 |
| 1000000 | 64 | manifold | u8 | linear | scalar | 42112.3 | 48009.9 | 68646.5 | 1000000.0 | 76.3 | 0.0 | 370.4 |
| 1000000 | 64 | manifold | u8 | linear | avx2 | 19127.2 | 28650.1 | 30347.7 | 1000000.0 | 76.3 | 0.0 | 370.4 |
| 1000000 | 64 | manifold | u8 | kd-tree | avx2 | 20721.8 | 33685.4 | 43654.2 | 305548.0 | 81.1 | 11.5 | 255.4 |
| 1000000 | 64 | manifold | u8 | vp-tree | avx2 | 572.4 | 969.0 | 1085.2 | 7303.2 | 83.9 | 1.0 | 263.5 |

One search call over 8 samples (call overhead plus a trivial scan), nanoseconds: p50 171.0, p95 203.0, p99 287.0.

## Reading the results

- The AVX2 kernel is about 1.5x to 4x faster than the scalar kernel; the gain is largest for u8 rows.
- On manifold-like data (poses that lie near a low-dimensional surface, as real motion does) the VP-tree wins by a
  wide margin at 100k and above: at 1M samples it is about 24x to 50x faster than the AVX2 linear scan.
- On uniform random data in 64 dimensions both trees evaluate nearly every row and lose to the linear scan (about 4x
  slower at 1M). This is the expected curse of dimensionality.
- The KD-tree is never the best choice in this data set. It is kept because the builder picks by measurement, not by
  assumption, and other databases may differ.
- At 10k samples the linear AVX2 scan and the VP-tree are close; the choice is made per database at build time.
- Index build time at 1M samples is 1 to 2 seconds for the VP-tree and 7 to 17 seconds for the KD-tree.

## Caveats

- The data is synthetic. The repository holds no motion capture or authored clips, so a benchmark over a database
  built from real clips was not possible here. The builder-made path is covered by tests, not by timings.
- The manifold data is a model of real motion, not real motion. Real databases may sit anywhere between the manifold
  and uniform rows above.
- Only AVX2 and the scalar fallback were run. The NEON kernel compiles for aarch64 but has not been executed on
  hardware.
- Single thread only. Scaling across threads comes from the engine scheduler and was not measured.
- Timings were taken on a shared virtual machine; treat differences under about 20 percent as noise.

## Half-float rows (added after the first run)

AVX2 now reads half-float rows directly through F16C instead of decoding each row into a scratch buffer first. One
extra run at 100k samples, 64 dimensions, manifold data, same machine and method as above:

| samples | dims | data | quant | backend | kernel | p50 us | p95 us | p99 us | rows evaluated |
|---|---|---|---|---|---|---|---|---|---|
| 100000 | 64 | manifold | f16 | linear | scalar | 21254.2 | 21552.9 | 25011.0 | 100000.0 |
| 100000 | 64 | manifold | f16 | linear | avx2 | 945.1 | 995.6 | 1009.3 | 100000.0 |
| 100000 | 64 | manifold | f16 | kd-tree | avx2 | 3937.1 | 6580.9 | 8337.5 | 86837.1 |
| 100000 | 64 | manifold | f16 | vp-tree | avx2 | 358.4 | 600.8 | 733.5 | 7323.3 |

The scalar f16 row is slow because it decodes every value in software; the AVX2 figure is 22x faster than that. The
older AVX2 path for f16 (decode to scratch, then the f32 kernel) was not re-measured, so no claim is made against it.
The NEON build still decodes f16 rows to scratch (the half-float intrinsics are unstable in stable Rust); that path is
untested on hardware.


## Real clips (2026-12-05)

Source: 1,879 FBX animation files (`animations.zip`, 5.85 GB, a 162-bone mannequin: walk, run, sprint, crouch, jump, idle, slide and others), read with the engine's own `ReadFbxAnimations`. Test: `PoseDriveRealClips.ReadsBuildsAndSearchesTheFolder` (off unless `POSEDRIVE_CLIP_DIR` names the folder; `POSEDRIVE_BENCHMARK_OUT` writes the report). Machine: 4 cores, Intel Xeon 2.1 GHz, Release build (AVX2 kernels). The schema is the starter schema with its joints renamed to the mannequin's (`pelvis`, `foot_l`, `foot_r`, `head`); clips with "Loop" in the name are looping; one-frame poses and clips of another skeleton are left out. The pelvis's facing axis was worked out from the feet at the first frame, not guessed.

```
Real clips (1879 FBX files): 1875 clips used, 0 unreadable, 4 skipped (one-frame poses or another skeleton).
Read: 40.4621 s (21.5339 ms per file); 7476 s of animation.
Skeleton: 162 bones; facing axis of the pelvis: (0, -1, 0).

Build float32: 3.08445 s, 194447 poses (31615 left out at clip ends), 30 dimensions, 28 MiB, index chosen: vp-tree.
  backend linear: median 1486.93 us, 194447 rows evaluated per search, index build 1.31e-07 s, exact.
  backend kd-tree: median 1540.8 us, 50312.4 rows evaluated per search, index build 0.805265 s, exact.
  backend vp-tree: median 199.92 us, 5002.5 rows evaluated per search, index build 0.186511 s, exact.

Build float16: 2.84925 s, 194447 poses (31615 left out at clip ends), 30 dimensions, 16 MiB, index chosen: vp-tree.
  backend linear: median 1279.78 us, 194447 rows evaluated per search, index build 4.5e-08 s, exact.
  backend kd-tree: median 1650.77 us, 50418.9 rows evaluated per search, index build 0.782829 s, exact.
  backend vp-tree: median 178.45 us, 4863.47 rows evaluated per search, index build 0.18142 s, exact.

Build uint8: 2.90212 s, 194447 poses (31615 left out at clip ends), 30 dimensions, 10 MiB, index chosen: vp-tree.
  backend linear: median 2122.11 us, 194447 rows evaluated per search, index build 9.1e-08 s, exact.
  backend kd-tree: median 2443.63 us, 64887.2 rows evaluated per search, index build 0.771376 s, exact.
  backend vp-tree: median 188.887 us, 6233.16 rows evaluated per search, index build 0.159598 s, exact.
Search float16 (k = 8, 2000 queries from the database's own poses): p50 35.033 us, p95 257.181 us, p99 465.426 us; 0 queries whose best hit was not the pose itself.
Search float32 (k = 8, 2000 queries from the database's own poses): p50 40.132 us, p95 333.938 us, p99 643.018 us; 0 queries whose best hit was not the pose itself.
Search uint8 (k = 8, 2000 queries from the database's own poses): p50 40.44 us, p95 340.604 us, p99 574.998 us; 0 queries whose best hit was not the pose itself.
```

What it says:
- 1,875 clips (7,476 s of animation) make 194,447 poses; reading the files takes 40 s, the build 3 s, in every quantization.
- The database is 28 MiB (float32), 16 MiB (float16) or 10 MiB (uint8).
- Auto picks the VP-tree for this data: a median search takes 180-200 us against 1.3-2.1 ms for a linear scan (7-10x), with the same answers (exact). The KD-tree does not beat the linear scan here, as with the 30-dimension synthetic data.
- Searching with a database's own poses always finds the pose itself first, in all three quantizations.
- A Debug build is 10-30x slower in the C++ and Rust parts; these numbers are Release only.

## The gate (Phase 10)

`Benchmarks/check_benchmark_gate.py` compares a report with `Benchmarks/search_baseline.json` (40 cases: 10k and 100k samples, every quantization and backend, recorded 2026-12-06 from a Release build on the 4 vCPU shared machine above). Run the benchmark over the sizes of the baseline and gate it:

```bash
./aebt build AETests Linux Release
POSEDRIVE_BENCHMARK=1 POSEDRIVE_BENCHMARK_SIZES=10000,100000 POSEDRIVE_BENCHMARK_OUT=bench.md .aebt/bin/Linux/Release/AETests --gtest_filter='*SearchBenchmark*'
python3 Engine/Plugins/Animation/PoseDrive/Benchmarks/check_benchmark_gate.py bench.md --summary gate.md
```

Exit 0 passed, 1 a rule failed (the reasons are printed and written to `gate.md`), 2 the report or baseline could not be read. The rules, chosen after a second run on the same machine showed a 4x p99 spike on one case with a steady p50:

- exact (no noise): rows evaluated per query may grow 5 %, the image size 3 %. This is the pruning and layout guard.
- relative (the machine cancels): from 100k samples, the AVX2 scan must beat the scalar scan (f32 rows are memory bound, so only "faster"; f16 and u8 must be at least 2x faster) and the VP-tree must be at least 2x faster than the AVX2 scan on manifold data.
- absolute: p50, load time and call overhead at most 3x the baseline plus a slack; p99 at most 6x plus 1 ms.

After an intended change (a faster kernel, a new case, another machine class) record the new numbers with `check_benchmark_gate.py bench.md --update` and commit the baseline with the reason. The script's own tests: `python3 -m unittest test_check_benchmark_gate` in `Benchmarks/`.
