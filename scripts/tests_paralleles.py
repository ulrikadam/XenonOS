"""Runs the PC tests (tests/test_*.py) on several processes at once.

V1.9.0 (the user's question: why the tests take longer and longer). The
suite had grown to some 1 430 tests run one after the other, about six
minutes. Each process here works in its own copy of the project, made
outside it in the system's temporary folder: the tests compile the
kernel's C into build/host-tests of their own copy, so two processes never
write the same file, and nothing the tests leave reaches the project. The
longest modules are shared out first (their times of the last run, kept
in build/test-durations.json); a process runs its modules one after the
other, in name order as discover does, in a single Python
(scripts/tests_lot.py), so the library they share is compiled once a
process.

    python scripts/tests_paralleles.py [--workers N] [module ...]

Everything the tests printed goes to build/test-results.txt, then a summary
in unittest's own words. The verdict is the same as
`python -m unittest discover -s tests`: nothing is skipped, nothing is
counted twice. It says nothing of the console.
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig                  # noqa: E402  The copies are elsewhere: they are told where Zig is.
BUILD = ROOT / "build"
DURATIONS = BUILD / "test-durations.json"
RESULTS = BUILD / "test-results.txt"
# Top-level files of build/ the tests do not read: journals and past results.
SKIPPED_BUILD_FILES = ("journal", "test-")


def copy_tree(worker):
    """The project without build/, then build/'s own files (the kernel, the loader, the programs)."""
    if worker.exists():
        shutil.rmtree(worker)
    # V1.18.0: not the compiler either, if the kit fetched one into sdk/ (the copies are told where Zig is).
    shutil.copytree(ROOT, worker, ignore=shutil.ignore_patterns("build", "__pycache__", ".git", "zig", "zig-download"))
    (worker / "build").mkdir()
    for item in BUILD.iterdir():
        if item.is_file() and not item.name.startswith(SKIPPED_BUILD_FILES):
            shutil.copy2(item, worker / "build" / item.name)


def share(modules, known, workers):
    """Longest first, each to the process with the least so far (sizes stand in for unknown times)."""
    def weight(name):
        return known.get(name, (ROOT / "tests" / (name + ".py")).stat().st_size / 2000.0)
    loads = [[0.0, []] for _ in range(workers)]
    for name in sorted(modules, key=weight, reverse=True):
        lightest = min(loads, key=lambda load: load[0])
        lightest[0] += weight(name)
        lightest[1].append(name)
    return [names for _, names in loads if names]


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--workers", type=int, default=min(8, max(2, (os.cpu_count() or 4) // 3)))
    parser.add_argument("modules", nargs="*", help="test modules (test_x), all of them by default")
    args = parser.parse_args()
    modules = args.modules or sorted(p.stem for p in (ROOT / "tests").glob("test_*.py"))
    known = json.loads(DURATIONS.read_text(encoding="utf-8")) if DURATIONS.exists() else {}
    # Inside a process the modules keep the name order discover uses: some tests rely on what an earlier one
    # of the same process left (test_smp runs before test_spread), as in the whole suite run at once.
    groups = [sorted(names) for names in share(modules, known, max(1, args.workers))]
    base = Path(tempfile.gettempdir()) / "xenonos-tests"
    base.mkdir(exist_ok=True)
    started = time.time()
    environment = dict(os.environ, XENONOS_ZIG=find_zig())
    running = []
    for index, names in enumerate(groups):
        worker = base / ("w%d" % index)
        copy_tree(worker)
        report = worker / "build" / "lot.json"
        output = open(worker / "build" / "lot.txt", "w", encoding="utf-8", errors="replace")
        process = subprocess.Popen([sys.executable, "-X", "faulthandler", str(worker / "scripts" / "tests_lot.py"),
                                    str(report), *names], cwd=worker, stdout=output, stderr=subprocess.STDOUT,
                                   env=environment)
        running.append((worker, names, report, output, process))
    totals = {"run": 0, "failures": 0, "errors": 0, "skipped": 0, "expected": 0, "unexpected": 0}
    durations = dict(known)
    lost = []
    with open(RESULTS, "w", encoding="utf-8", errors="replace") as results:
        for worker, names, report, output, process in running:
            process.wait()
            output.close()
            results.write("===== %s : %s\n" % (worker.name, " ".join(names)))
            results.write((worker / "build" / "lot.txt").read_text(encoding="utf-8", errors="replace"))
            if not report.exists():                 # The process itself fell: its modules count as errors.
                lost.extend(names)
                continue
            done = json.loads(report.read_text(encoding="utf-8"))
            for key in totals:
                totals[key] += done["totals"][key]
            durations.update(done["durations"])
            lost.extend(done["lost"])
        seconds = time.time() - started
        results.write("\n" + "-" * 70 + "\n")
        results.write("Ran %d tests in %.3fs (%d processes)\n\n" % (totals["run"], seconds, len(running)))
        problems = ["%s=%d" % (key, totals[key]) for key in ("failures", "errors") if totals[key]]
        if lost:
            problems.append("lost=%d (%s)" % (len(lost), " ".join(lost)))
        if totals["unexpected"]:
            problems.append("unexpected successes=%d" % totals["unexpected"])
        extra = ["%s=%d" % (key, totals[key]) for key in ("skipped",) if totals[key]]
        if totals["expected"]:
            extra.append("expected failures=%d" % totals["expected"])
        verdict = ("FAILED (%s)" % ", ".join(problems + extra)) if problems else \
                  ("OK (%s)" % ", ".join(extra) if extra else "OK")
        results.write(verdict + "\n")
    DURATIONS.write_text(json.dumps(durations, indent=1, sort_keys=True), encoding="utf-8")
    print("Ran %d tests in %.0f s, %d processes: %s" % (totals["run"], seconds, len(running), verdict))
    return 0 if not problems else 1


if __name__ == "__main__":
    sys.exit(main())
