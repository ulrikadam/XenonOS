"""One process of scripts/tests_paralleles.py: the modules it was given, one
after the other in this Python, from the project's root (the copy it runs
in), each timed; then a report in JSON (totals, times, modules that could
not be loaded). Run with -X faulthandler, as the whole suite is.

    python -X faulthandler scripts/tests_lot.py report.json test_a test_b ...
"""
import json
import sys
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))     # As discover -s tests does.


def main():
    report, names = Path(sys.argv[1]), sys.argv[2:]
    totals = {"run": 0, "failures": 0, "errors": 0, "skipped": 0, "expected": 0, "unexpected": 0}
    durations, lost = {}, []
    runner = unittest.TextTestRunner(stream=sys.stdout, verbosity=1)
    for name in names:
        print("----- %s" % name, flush=True)
        started = time.time()
        try:
            suite = unittest.defaultTestLoader.loadTestsFromName(name)
        except Exception as problem:            # Counted, as discover counts a module it cannot import.
            print("NOT LOADED: %r" % problem, flush=True)
            lost.append(name)
            continue
        result = runner.run(suite)
        durations[name] = round(time.time() - started, 2)
        totals["run"] += result.testsRun
        totals["failures"] += len(result.failures)
        totals["errors"] += len(result.errors)
        totals["skipped"] += len(result.skipped)
        totals["expected"] += len(result.expectedFailures)
        totals["unexpected"] += len(result.unexpectedSuccesses)
        sys.stdout.flush()
    report.write_text(json.dumps({"totals": totals, "durations": durations, "lost": lost}), encoding="utf-8")


if __name__ == "__main__":
    main()
