#!/usr/bin/env python3
"""The benchmark gate of PoseDrive's search: compares a benchmark report with the recorded baseline.

The benchmark (`Tests/posedrive_search_benchmark.cpp`, run as in `Documentation/Benchmarks.md`) writes a Markdown table.
This reads it and fails when something got worse, with the rules chosen so a shared CI machine does not cry wolf:

  exact     rows evaluated per query and the image size do not depend on the machine: they may grow by 5 % / 3 % only.
            This is what catches a pruning or layout regression with no noise at all.
  relative  inside one report, so the machine cancels out: the AVX2 scan must beat the scalar scan, and the VP-tree must
            beat the AVX2 scan on manifold data (the data real motion looks like), from 100k samples up.
  absolute  p50 latency, load time and call overhead may be at most `tolerance` times the baseline plus a small slack, and
            p99 (which a shared host spikes at random) at most 2 x `tolerance` times plus a wider slack: a wide net for a
            real slow-down (a lost kernel, an accidental copy), not a 10 % comparison.

A case in the report with no baseline is an error (record it with --update); a baseline case the report lacks is only
noted, so a run over fewer sizes (POSEDRIVE_BENCHMARK_SIZES) can be gated.

Usage:
  check_benchmark_gate.py <report.md> [--baseline search_baseline.json] [--summary out.md]
  check_benchmark_gate.py <report.md> --update          write the report as the new baseline
Exit status: 0 passed, 1 a rule failed, 2 the report or the baseline could not be read.
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys

DEFAULT_BASELINE = pathlib.Path(__file__).with_name("search_baseline.json")
COLUMNS = ("samples", "dims", "data", "quant", "backend", "kernel", "p50", "p95", "p99", "rows", "image_mb", "index_s", "load_ms")
OVERHEAD = re.compile(r"call overhead.*nanoseconds:\s*p50\s*(\d+(?:\.\d+)?),\s*p95\s*(\d+(?:\.\d+)?),\s*p99\s*(\d+(?:\.\d+)?)")

ROWS_GROWTH = 1.05
IMAGE_GROWTH = 1.03
LATENCY_SLACK_US = 100.0
TAIL_FACTOR = 2.0
TAIL_SLACK_US = 1000.0
LOAD_SLACK_MS = 20.0
OVERHEAD_SLACK_NS = 500.0
RELATIVE_FROM_SAMPLES = 100000
# The scan over f32 rows is memory bound, so SIMD only has to win; narrower rows (f16, u8) are compute bound and win by far.
SIMD_MUST_BE_BELOW = {"f32": 1.0}
SIMD_NARROW_MUST_BE_BELOW = 0.5
TREE_MUST_BE_BELOW = 0.5


class GateError(Exception):
    pass


def key_of(row: dict) -> str:
    return "|".join(str(row[name]) for name in COLUMNS[:6])


def parse_report(text: str) -> dict:
    """The table rows and the call-overhead line of a report, by case."""
    cases: dict[str, dict] = {}
    for line in text.splitlines():
        cells = [cell.strip() for cell in line.strip().strip("|").split("|")]
        if len(cells) != len(COLUMNS) or not cells[0].isdigit():
            continue
        row = dict(zip(COLUMNS, cells))
        try:
            for name in COLUMNS[6:]:
                row[name] = float(row[name])
            row["samples"] = int(row["samples"])
            row["dims"] = int(row["dims"])
        except ValueError as error:
            raise GateError(f"a report row is not numbers: {line.strip()!r} ({error})") from error
        key = key_of(row)
        if key in cases:
            raise GateError(f"the report has the case {key} twice")
        cases[key] = row
    overhead = OVERHEAD.search(text)
    if not cases:
        raise GateError("the report has no table rows (was the benchmark run with POSEDRIVE_BENCHMARK=1?)")
    return {"cases": cases, "overhead_ns": {"p50": float(overhead[1]), "p95": float(overhead[2]), "p99": float(overhead[3])} if overhead else None}


def check(report: dict, baseline: dict, tolerance: float | None = None) -> tuple[list[str], list[str], list[str]]:
    """(failures, notes, passes). `tolerance` overrides the baseline's own factor."""
    factor = tolerance if tolerance is not None else float(baseline.get("tolerance", 3.0))
    base_cases = baseline["cases"]
    failures: list[str] = []
    notes: list[str] = []
    checked = 0
    for key, row in sorted(report["cases"].items()):
        base = base_cases.get(key)
        if base is None:
            failures.append(f"{key}: no baseline for this case (record it with --update)")
            continue
        checked += 1
        if row["rows"] > base["rows"] * ROWS_GROWTH + 1.0:
            failures.append(f"{key}: evaluates {row['rows']:.1f} rows per query, the baseline {base['rows']:.1f} (limit +5 %)")
        if row["image_mb"] > base["image_mb"] * IMAGE_GROWTH + 0.1:
            failures.append(f"{key}: the image is {row['image_mb']:.1f} MB, the baseline {base['image_mb']:.1f} MB (limit +3 %)")
        limit = base["p50"] * factor + LATENCY_SLACK_US
        if row["p50"] > limit:
            failures.append(f"{key}: p50 {row['p50']:.1f} us, over {limit:.1f} us ({factor:g} x the baseline {base['p50']:.1f} us + {LATENCY_SLACK_US:g})")
        limit = base["p99"] * factor * TAIL_FACTOR + TAIL_SLACK_US
        if row["p99"] > limit:
            failures.append(f"{key}: p99 {row['p99']:.1f} us, over {limit:.1f} us ({factor * TAIL_FACTOR:g} x the baseline {base['p99']:.1f} us + {TAIL_SLACK_US:g})")
        limit = base["load_ms"] * factor + LOAD_SLACK_MS
        if row["load_ms"] > limit:
            failures.append(f"{key}: load {row['load_ms']:.1f} ms, over {limit:.1f} ms")
    for key in sorted(set(base_cases) - set(report["cases"])):
        notes.append(f"{key}: in the baseline, not in this report")

    for row in report["cases"].values():
        if row["samples"] < RELATIVE_FROM_SAMPLES or row["backend"] != "linear" or row["kernel"] != "avx2":
            continue
        scalar = report["cases"].get("|".join(str(row[n]) for n in COLUMNS[:5]) + "|scalar")
        simd_limit = SIMD_MUST_BE_BELOW.get(row["quant"], SIMD_NARROW_MUST_BE_BELOW)
        if scalar is not None and row["p50"] > scalar["p50"] * simd_limit:
            failures.append(f"{key_of(row)}: the AVX2 scan ({row['p50']:.1f} us) is not faster than {simd_limit:g} x the scalar scan ({scalar['p50']:.1f} us)")
        if row["data"] != "manifold":
            continue
        tree = report["cases"].get("|".join(str(row[n]) for n in COLUMNS[:4]) + "|vp-tree|avx2")
        if tree is not None and tree["p50"] > row["p50"] * TREE_MUST_BE_BELOW:
            failures.append(f"{key_of(tree)}: the VP-tree ({tree['p50']:.1f} us) is not at least 2x faster than the AVX2 scan ({row['p50']:.1f} us) on manifold data")

    overhead, base_overhead = report["overhead_ns"], baseline.get("overhead_ns")
    if overhead and base_overhead:
        limit = base_overhead["p50"] * factor + OVERHEAD_SLACK_NS
        if overhead["p50"] > limit:
            failures.append(f"call overhead p50 {overhead['p50']:.0f} ns, over {limit:.0f} ns")
    return failures, notes, [f"{checked} cases checked"]


def summary(failures: list[str], notes: list[str], passes: list[str]) -> str:
    lines = ["## PoseDrive search benchmark gate", "", "**FAILED**" if failures else "**passed**", ""]
    lines += [f"- {text}" for text in passes]
    lines += [f"- FAIL {text}" for text in failures]
    lines += [f"- note {text}" for text in notes]
    return "\n".join(lines) + "\n"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("report", type=pathlib.Path)
    parser.add_argument("--baseline", type=pathlib.Path, default=DEFAULT_BASELINE)
    parser.add_argument("--summary", type=pathlib.Path, help="also write the verdict as Markdown (for the job summary)")
    parser.add_argument("--tolerance", type=float, help="override the baseline's factor for p99, load and call overhead")
    parser.add_argument("--update", action="store_true", help="write the report as the baseline instead of checking it")
    args = parser.parse_args(argv)
    try:
        report = parse_report(args.report.read_text(encoding="utf-8"))
        if args.update:
            previous = 3.0
            if args.baseline.exists():
                previous = float(json.loads(args.baseline.read_text(encoding="utf-8")).get("tolerance", 3.0))
            baseline = {"tolerance": previous, "cases": {k: {n: v[n] for n in ("p50", "p99", "rows", "image_mb", "load_ms")} for k, v in sorted(report["cases"].items())},
                        "overhead_ns": report["overhead_ns"]}
            args.baseline.write_text(json.dumps(baseline, indent=1) + "\n", encoding="utf-8")
            print(f"baseline written: {len(report['cases'])} cases -> {args.baseline}")
            return 0
        baseline = json.loads(args.baseline.read_text(encoding="utf-8"))
        if "cases" not in baseline:
            raise GateError(f"{args.baseline} has no cases")
    except (OSError, ValueError, GateError) as error:
        print(f"check_benchmark_gate: {error}", file=sys.stderr)
        return 2
    failures, notes, passes = check(report, baseline, args.tolerance)
    text = summary(failures, notes, passes)
    print(text)
    if args.summary:
        args.summary.write_text(text, encoding="utf-8")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
