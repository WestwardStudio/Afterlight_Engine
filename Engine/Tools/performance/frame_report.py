#!/usr/bin/env python3
"""Frame-time percentiles from the engine's AE_FRAME_TRACE CSV.

The engine writes one row per frame when AE_FRAME_TRACE names a path (see
Engine/Runtime/Engine/Internal/frame_trace.cpp). This tool runs a command a number of times,
collects those rows and reports p50/p95/p99, 1% low FPS and hitches, optionally against a
baseline so a regression fails the run.
"""
import argparse
import json
import math
import os
from pathlib import Path
import platform
import statistics
import subprocess
import tempfile
import time

LEGACY_COLUMNS = ('frame', 'frame_ms', 'delta_ms', 'fps', 'update_ms', 'lateupdate_ms', 'render_ms')
COLUMNS = (*LEGACY_COLUMNS, 'interval_ms')
PHASES = ('update_ms', 'lateupdate_ms', 'render_ms')


def percentile(values, fraction):
    """Linear-interpolated percentile, fraction in [0, 1]. Empty input yields 0.0."""
    if not values:
        return 0.0
    ordered = sorted(values)
    if len(ordered) == 1:
        return ordered[0]
    position = fraction * (len(ordered) - 1)
    lower = math.floor(position)
    upper = math.ceil(position)
    if lower == upper:
        return ordered[int(position)]
    weight = position - lower
    return ordered[lower] * (1.0 - weight) + ordered[upper] * weight


def parse_trace(path, warmup_frames=0):
    """Reads the CSV, dropping the first `warmup_frames` rows (startup and shader compilation)."""
    rows = []
    text = Path(path).read_text()
    lines = [line for line in text.splitlines() if line.strip()]
    if not lines:
        return rows
    header = tuple(lines[0].split(','))
    if header not in (COLUMNS, LEGACY_COLUMNS):
        raise ValueError(f'unexpected trace header: {header}')
    previous_frame = -1
    for index, line in enumerate(lines[1:]):
        fields = line.split(',')
        if len(fields) != len(header):
            raise ValueError(f'malformed trace row: {line}')
        row = {name: int(field) if name == 'frame' else float(field)
               for name, field in zip(header, fields)}
        if (row['frame'] <= previous_frame or
                any(not math.isfinite(row[c]) or row[c] < 0.0 for c in header[1:]) or
                (index > 0 and 'interval_ms' in row and row['interval_ms'] <= 0.0)):
            raise ValueError(f'invalid frame sequence or timing: {line}')
        previous_frame = row['frame']
        if index >= warmup_frames:
            rows.append(row)
    return rows


def summarize(rows):
    frame_ms = [row['frame_ms'] for row in rows]
    # Frames with no previous sample (first frame of each run) have no interval.
    intervals = [row['interval_ms'] for row in rows if row.get('interval_ms', 0.0) > 0.0]
    p95, p99 = percentile(intervals, 0.95), percentile(intervals, 0.99)
    hitch_threshold_ms = percentile(intervals, 0.5) * 2.0
    hitches = sum(1 for value in intervals if value > hitch_threshold_ms)
    summary = {
        'frames': len(frame_ms),
        'frame_ms': {
            'mean': statistics.fmean(frame_ms) if frame_ms else 0.0,
            'min': min(frame_ms) if frame_ms else 0.0,
            'p50': percentile(frame_ms, 0.5),
            'p90': percentile(frame_ms, 0.90),
            'p95': percentile(frame_ms, 0.95),
            'p99': percentile(frame_ms, 0.99),
            'p99_9': percentile(frame_ms, 0.999),
            'max': max(frame_ms) if frame_ms else 0.0,
            'stddev': statistics.pstdev(frame_ms) if len(frame_ms) > 1 else 0.0,
        },
        'interval_ms': {'samples': len(intervals), 'p50': percentile(intervals, 0.5),
                        'p95': p95, 'p99': p99} if intervals else None,
        'fps': {
            'mean': 1000.0 / statistics.fmean(intervals),
            'median': 1000.0 / percentile(intervals, 0.5),
            'p95_low': 1000.0 / p95,
            'one_percent_low': 1000.0 / p99,
        } if intervals else None,
        'hitches': {
            'threshold_ms': hitch_threshold_ms,
            'count': hitches,
            'ratio': hitches / len(intervals),
        } if intervals else None,
    }
    summary['phase_ms'] = {}
    for phase in PHASES:
        values = [row[phase] for row in rows]
        summary['phase_ms'][phase[:-3]] = {
            'mean': statistics.fmean(values) if values else 0.0,
            'p95': percentile(values, 0.95),
        }
    return summary


def run_once(command, timeout, trace_path, maximum_frames, warmup_frames):
    environment = dict(os.environ)
    environment['AE_FRAME_TRACE'] = str(trace_path)
    environment['AE_FRAME_TRACE_MAX'] = str(maximum_frames)
    started = time.monotonic()
    timed_out = False
    with tempfile.TemporaryFile() as output:
        process = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=output,
                                   stderr=subprocess.STDOUT, env=environment)
        try:
            code = process.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            timed_out = True
            process.kill()
            code = process.wait()
        output.seek(0)
        tail = output.read().decode('utf-8', 'replace').splitlines()[-20:]
    trace_error = None
    try:
        rows = parse_trace(trace_path, warmup_frames) if trace_path.exists() else []
    except (OSError, ValueError) as error:
        trace_error = str(error)
        rows = []
    return {
        'exit_code': code,
        'timed_out': timed_out,
        'elapsed_seconds': time.monotonic() - started,
        'output_tail': tail,
        'rows': rows,
        'trace_error': trace_error,
    }


def compare_baseline(report, baseline, maximum_regression_percent):
    reference = baseline.get('interval_ms') if isinstance(baseline, dict) else None
    current = report.get('interval_ms')
    if (not current or not isinstance(reference, dict) or baseline.get('passed') is not True or
            any(type(reference.get(key)) not in (int, float) or
                not math.isfinite(reference[key]) or reference[key] <= 0.0
                for key in ('p95', 'p99')) or reference['p99'] < reference['p95'] or
            baseline.get('schema_version') != report['schema_version'] or
            baseline.get('platform') != report['platform'] or
            baseline.get('workload') != report['workload']):
        return {'passed': False, 'error': 'baseline must be a passing interval report from the same platform and workload'}
    comparison = {}
    for key in ('p95', 'p99'):
        previous = reference[key]
        comparison[f'baseline_{key}_ms'] = previous
        comparison[f'{key}_regression_percent'] = (current[key] - previous) / previous * 100.0
    comparison['passed'] = all(comparison[f'{key}_regression_percent'] <= maximum_regression_percent
                               for key in ('p95', 'p99'))
    return comparison


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--runs', type=int, default=3)
    parser.add_argument('--timeout', type=float, default=120.0)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--warmup-frames', type=int, default=0,
                        help='frames dropped from the start of each run (default: 0)')
    parser.add_argument('--maximum-frames', type=int, default=20000)
    parser.add_argument('--min-fps', type=float, help='fail when the 1%% low FPS is below this')
    parser.add_argument('--max-hitch-ratio', type=float,
                        help='fail when the share of frames over 2x the median exceeds this')
    parser.add_argument('--workload',
                        help='fixed test identity including scene, effective profile, backend and viewport size')
    parser.add_argument('--baseline', type=Path, help='previous report to compare against')
    parser.add_argument('--max-regression-percent', type=float, default=10.0)
    parser.add_argument('command', nargs=argparse.REMAINDER)
    args = parser.parse_args()
    command = args.command[1:] if args.command[:1] == ['--'] else args.command
    if (not command or args.runs < 1 or not math.isfinite(args.timeout) or args.timeout <= 0
            or args.warmup_frames < 0 or args.maximum_frames <= 0):
        parser.error('command, positive runs, a positive timeout and a positive frame bound are required')

    if args.min_fps is not None and (not math.isfinite(args.min_fps) or args.min_fps <= 0):
        parser.error('--min-fps must be positive and finite')
    if args.max_hitch_ratio is not None and not 0 <= args.max_hitch_ratio <= 1:
        parser.error('--max-hitch-ratio must be between 0 and 1')
    if (not math.isfinite(args.max_regression_percent) or args.max_regression_percent < 0 or
            (args.baseline is not None and not (args.workload or '').strip())):
        parser.error('baseline comparison requires --workload and a finite, nonnegative regression budget')

    failed = False
    runs = []
    rows = []
    interval_format = None
    with tempfile.TemporaryDirectory(prefix='ae-frame-trace-') as temporary:
        for index in range(args.runs):
            trace_path = Path(temporary) / f'run-{index}.csv'
            result = run_once(command, args.timeout, trace_path, args.maximum_frames,
                              args.warmup_frames)
            run_rows = result.pop('rows')
            has_intervals = bool(run_rows and 'interval_ms' in run_rows[0])
            if run_rows and interval_format is not None and interval_format != has_intervals:
                result['trace_error'] = 'trace format changed between runs'
                run_rows = []
            if run_rows:
                interval_format = has_intervals
            rows.extend(run_rows)
            runs.append(result)
            if result['timed_out'] or result['exit_code'] != 0 or not run_rows:
                failed = True
                break

    report = {
        'schema_version': 2,
        'measurement': 'frame-time-percentiles',
        'platform': platform.platform(),
        'command': command,
        'workload': args.workload,
        'runs': runs,
    }
    if rows:
        report.update(summarize(rows))
    else:
        report['error'] = 'the command produced no frame trace rows'
        failed = True

    if rows and report['interval_ms'] is None and any(
            value is not None for value in (args.min_fps, args.max_hitch_ratio, args.baseline)):
        report['error'] = 'interval gates require a trace with raw frame intervals, not CPU work or simulation delta'
        failed = True
    elif rows:
        if args.min_fps is not None:
            report['min_fps_passed'] = report['fps']['one_percent_low'] >= args.min_fps
            failed |= not report['min_fps_passed']
        if args.max_hitch_ratio is not None:
            report['hitch_budget_passed'] = report['hitches']['ratio'] <= args.max_hitch_ratio
            failed |= not report['hitch_budget_passed']
        if args.baseline is not None:
            try:
                baseline = json.loads(args.baseline.read_text())
                report['baseline'] = compare_baseline(report, baseline, args.max_regression_percent)
            except (OSError, ValueError) as error:
                report['baseline'] = {'passed': False, 'error': f'invalid baseline: {error}'}
            failed |= not report['baseline']['passed']

    report['passed'] = not failed
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2, allow_nan=False) + '\n')
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
