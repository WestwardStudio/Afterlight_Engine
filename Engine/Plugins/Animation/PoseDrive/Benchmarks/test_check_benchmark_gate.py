import copy
import json
import pathlib
import tempfile
import unittest

import check_benchmark_gate as gate

HEADER = "| samples | dims | data | quant | backend | kernel | p50 us | p95 us | p99 us | rows evaluated | image MB | index build s | load ms |\n|---|---|---|---|---|---|---|---|---|---|---|---|---|\n"
GOOD = (
    HEADER
    + "| 100000 | 32 | manifold | f32 | linear | scalar | 1700.0 | 2300.0 | 2400.0 | 100000.0 | 13.7 | 0.0 | 31.7 |\n"
    + "| 100000 | 32 | manifold | f32 | linear | avx2 | 900.0 | 950.0 | 980.0 | 100000.0 | 13.7 | 0.0 | 31.7 |\n"
    + "| 100000 | 32 | manifold | f32 | vp-tree | avx2 | 330.0 | 630.0 | 740.0 | 7400.0 | 14.5 | 0.0 | 25.2 |\n"
    + "\nOne search call over 8 samples (call overhead plus a trivial scan), nanoseconds: p50 171.0, p95 203.0, p99 287.0.\n"
)


def baseline_of(text: str) -> dict:
    report = gate.parse_report(text)
    return {"tolerance": 3.0, "cases": {k: {n: v[n] for n in ("p50", "p99", "rows", "image_mb", "load_ms")} for k, v in report["cases"].items()},
            "overhead_ns": report["overhead_ns"]}


class ParseTest(unittest.TestCase):
    def test_reads_rows_and_the_overhead_line(self):
        report = gate.parse_report(GOOD)
        self.assertEqual(len(report["cases"]), 3)
        self.assertEqual(report["cases"]["100000|32|manifold|f32|vp-tree|avx2"]["rows"], 7400.0)
        self.assertEqual(report["overhead_ns"]["p50"], 171.0)

    def test_a_report_with_no_table_or_bad_numbers_is_an_error(self):
        with self.assertRaises(gate.GateError):
            gate.parse_report("nothing here")
        with self.assertRaises(gate.GateError):
            gate.parse_report(HEADER + "| 1 | 32 | manifold | f32 | linear | avx2 | x | 1 | 1 | 1 | 1 | 1 | 1 |\n")
        with self.assertRaises(gate.GateError):
            gate.parse_report(GOOD + GOOD.splitlines()[2] + "\n")


class CheckTest(unittest.TestCase):
    def setUp(self):
        self.baseline = baseline_of(GOOD)

    def run_check(self, text: str):
        return gate.check(gate.parse_report(text), self.baseline)[0]

    def test_the_baseline_itself_passes(self):
        self.assertEqual(self.run_check(GOOD), [])

    def test_noise_inside_the_tolerance_passes(self):
        noisy = GOOD.replace("| 740.0 |", "| 1500.0 |").replace("| 980.0 |", "| 1900.0 |")
        self.assertEqual(self.run_check(noisy), [])

    def test_a_slow_p50_fails(self):
        slow = GOOD.replace("| 330.0 |", "| 1200.0 |")
        self.assertTrue(any("p50" in f for f in self.run_check(slow)))

    def test_a_random_tail_spike_is_forgiven_but_a_huge_one_is_not(self):
        spike = GOOD.replace("| 740.0 |", "| 3500.0 |")
        self.assertEqual(self.run_check(spike), [])
        huge = GOOD.replace("| 740.0 |", "| 60000.0 |")
        self.assertTrue(any("p99" in f for f in self.run_check(huge)))

    def test_more_rows_evaluated_fails_without_any_noise_allowance(self):
        worse = GOOD.replace("| 7400.0 |", "| 8000.0 |")
        self.assertTrue(any("rows per query" in f for f in self.run_check(worse)))

    def test_a_bigger_image_fails(self):
        bigger = GOOD.replace("| 14.5 |", "| 16.0 |")
        self.assertTrue(any("image" in f for f in self.run_check(bigger)))

    def test_a_simd_scan_that_lost_its_edge_fails(self):
        flat = GOOD.replace("| 900.0 |", "| 1800.0 |")
        self.assertTrue(any("AVX2 scan" in f for f in self.run_check(flat)))

    def test_a_narrow_row_must_win_by_far_but_an_f32_scan_only_has_to_win(self):
        narrow = GOOD.replace("f32", "u8")
        self.assertTrue(any("AVX2 scan" in f for f in gate.check(gate.parse_report(narrow.replace("| 900.0 |", "| 1000.0 |")), baseline_of(narrow))[0]))
        self.assertEqual(gate.check(gate.parse_report(GOOD.replace("| 900.0 |", "| 1650.0 |")), baseline_of(GOOD))[0], [])

    def test_a_tree_that_stopped_pruning_fails_on_manifold_data(self):
        tree = GOOD.replace("| 330.0 |", "| 800.0 |")
        self.assertTrue(any("VP-tree" in f for f in self.run_check(tree)))

    def test_the_relative_rules_do_not_apply_to_small_databases(self):
        small = GOOD.replace("100000", "10000").replace("| 900.0 |", "| 1800.0 |")
        baseline = baseline_of(small)
        self.assertEqual(gate.check(gate.parse_report(small), baseline)[0], [])

    def test_a_case_without_a_baseline_fails_and_a_missing_one_is_a_note(self):
        extra = GOOD.replace("| 32 |", "| 48 |", 1)
        failures, notes, _ = gate.check(gate.parse_report(extra), self.baseline)
        self.assertTrue(any("no baseline" in f for f in failures))
        self.assertTrue(any("not in this report" in n for n in notes))

    def test_call_overhead_is_gated(self):
        slow = GOOD.replace("p50 171.0", "p50 9000.0")
        self.assertTrue(any("overhead" in f for f in self.run_check(slow)))

    def test_the_tolerance_can_be_overridden(self):
        slow = GOOD.replace("| 1700.0 |", "| 3000.0 |")
        self.assertEqual(gate.check(gate.parse_report(slow), self.baseline)[0], [])
        self.assertTrue(gate.check(gate.parse_report(slow), self.baseline, 1.0)[0])


class MainTest(unittest.TestCase):
    def test_update_then_check_then_regress(self):
        with tempfile.TemporaryDirectory() as folder:
            root = pathlib.Path(folder)
            report, baseline = root / "report.md", root / "baseline.json"
            report.write_text(GOOD, encoding="utf-8")
            self.assertEqual(gate.main([str(report), "--baseline", str(baseline), "--update"]), 0)
            self.assertEqual(json.loads(baseline.read_text())["tolerance"], 3.0)
            self.assertEqual(gate.main([str(report), "--baseline", str(baseline), "--summary", str(root / "s.md")]), 0)
            self.assertIn("passed", (root / "s.md").read_text())
            report.write_text(GOOD.replace("| 7400.0 |", "| 9000.0 |"), encoding="utf-8")
            self.assertEqual(gate.main([str(report), "--baseline", str(baseline)]), 1)

    def test_unreadable_inputs_exit_with_two(self):
        with tempfile.TemporaryDirectory() as folder:
            root = pathlib.Path(folder)
            (root / "report.md").write_text(GOOD, encoding="utf-8")
            self.assertEqual(gate.main([str(root / "report.md"), "--baseline", str(root / "missing.json")]), 2)
            self.assertEqual(gate.main([str(root / "nope.md"), "--baseline", str(root / "missing.json")]), 2)


if __name__ == "__main__":
    unittest.main()
