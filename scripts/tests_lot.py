"""One process of scripts/tests_paralleles.py: the units it was given, one
after the other in this Python, from the project's root (the copy it runs
in), each timed; then a report in JSON (totals, times, units that could not
be loaded). Run with -X faulthandler, as the whole suite is.

    python -X faulthandler scripts/tests_lot.py report.json test_a test_b ...
    python -X faulthandler scripts/tests_lot.py report.json units.json

A unit is a module (test_a), or, since V1.21.1, a part of one, given in a
JSON list: {"module": "test_a", "only": [ids]} (those of its tests, in the
module's order) or {"module": "test_a", "except": [ids]} (all the others,
a test added since included). Every test is timed too, for the next
sharing. Every compile the
tests ask for goes through the compilation cache
(scripts/cache_compilation.py): the same object back for the same command,
source and headers, shared by every process and every run.
"""
import json
import sys
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))     # As discover -s tests does.
sys.path.insert(0, str(ROOT / "scripts"))
import cache_compilation                    # noqa: E402

cache_compilation.install()


class TimedResult(unittest.TextTestResult):
    """unittest's own result, each test's time kept by its id."""
    times = {}

    def startTest(self, test):
        self._started = time.perf_counter()
        super().startTest(test)

    def stopTest(self, test):
        super().stopTest(test)
        TimedResult.times[test.id()] = round(time.perf_counter() - self._started, 3)


def flat(suite):
    for item in suite:
        if isinstance(item, unittest.TestSuite):
            yield from flat(item)
        else:
            yield item


def load(unit):
    """The unit's tests, in the module's own order (setUpClass and setUpModule run as for the whole)."""
    suite = unittest.defaultTestLoader.loadTestsFromName(unit["module"])
    if "only" in unit:
        keep = set(unit["only"])
        return unittest.TestSuite([test for test in flat(suite) if test.id() in keep])
    if "except" in unit:
        drop = set(unit["except"])
        return unittest.TestSuite([test for test in flat(suite) if test.id() not in drop])
    return suite


def main():
    report, units = Path(sys.argv[1]), sys.argv[2:]
    if len(units) == 1 and units[0].endswith(".json"):
        units = json.loads(Path(units[0]).read_text(encoding="utf-8"))
    units = [{"module": unit} if isinstance(unit, str) else unit for unit in units]
    totals = {"run": 0, "failures": 0, "errors": 0, "skipped": 0, "expected": 0, "unexpected": 0}
    durations, lost = {}, []
    runner = unittest.TextTestRunner(stream=sys.stdout, verbosity=1, resultclass=TimedResult)
    for unit in units:
        name = unit["module"]
        print("----- %s%s" % (name, " (%d)" % len(unit["only"]) if "only" in unit else
                                    " (sauf %d)" % len(unit["except"]) if "except" in unit else ""), flush=True)
        started = time.time()
        try:
            suite = load(unit)
        except Exception as problem:            # Counted, as discover counts a module it cannot import.
            print("NOT LOADED: %r" % problem, flush=True)
            lost.append(name)
            continue
        result = runner.run(suite)
        durations[name] = round(durations.get(name, 0.0) + time.time() - started, 2)
        totals["run"] += result.testsRun
        totals["failures"] += len(result.failures)
        totals["errors"] += len(result.errors)
        totals["skipped"] += len(result.skipped)
        totals["expected"] += len(result.expectedFailures)
        totals["unexpected"] += len(result.unexpectedSuccesses)
        sys.stdout.flush()
    report.write_text(json.dumps({"totals": totals, "durations": durations, "lost": lost,
                                  "tests": TimedResult.times, "cache": cache_compilation.counts}), encoding="utf-8")


if __name__ == "__main__":
    main()
