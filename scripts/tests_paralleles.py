"""Runs the PC tests (tests/test_*.py) on several processes at once.

V1.9.0 (the user's question: why the tests take longer and longer). The
suite had grown to some 1 430 tests run one after the other, about six
minutes. Each process here works in its own copy of the project, made
outside it in the system's temporary folder: the tests compile the
kernel's C into build/host-tests of their own copy, so two processes never
write the same file, and nothing the tests leave reaches the project. The
longest units are shared out first (their times of the last run, kept in
build/test-durations.json); a process runs its units one after the other,
in name order as discover does, in a single Python (scripts/tests_lot.py),
so the library they share is compiled once a process.

V1.21.1 (the user's "pour les tests et compilation sur le PC on doit
absolument trouver une solution pour accélérer"):
- the copies are brought up to date rather than made again (only the files
  whose size or time changed, all the copies at once), and each starts with
  an empty build/ but for the project's own build files;
- a module longer than a process's fair share is cut into parts, by the
  times of its tests in the last run (build/test-durations-essais.json);
  the first part takes every test not named in the others, so a new test
  is never left out;
- every compile goes through the compilation cache
  (scripts/cache_compilation.py), kept between runs and shared by the
  processes; it is trimmed to 3 GB at the end;
- more processes by default: two thirds of the processor's threads, 16 at
  most.

    python scripts/tests_paralleles.py [--workers N] [module ...]

Everything the tests printed goes to build/test-results.txt, then a summary
in unittest's own words. The verdict is the same as
`python -m unittest discover -s tests`: nothing is skipped, nothing is
counted twice. It says nothing of the console.
"""
import argparse
import concurrent.futures
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig                  # noqa: E402  The copies are elsewhere: they are told where Zig is.
import cache_compilation                    # noqa: E402
BUILD = ROOT / "build"
DURATIONS = BUILD / "test-durations.json"
TEST_TIMES = BUILD / "test-durations-essais.json"
RESULTS = BUILD / "test-results.txt"
# Top-level files of build/ the tests do not read: journals and past results.
SKIPPED_BUILD_FILES = ("journal", "test-")
# Not copied: the project's build, Python's caches, git, and the compiler if the kit fetched one into sdk/
# (V1.18.0: the copies are told where Zig is).
SKIPPED_NAMES = {"build", "__pycache__", ".git", "zig", "zig-download"}
CACHE_MOST = 3 << 30


def same_file(source, target):
    try:
        a, b = source.stat(), target.stat()
    except OSError:
        return False
    return a.st_size == b.st_size and a.st_mtime_ns == b.st_mtime_ns


def sync_tree(source, target, skipped=SKIPPED_NAMES):
    """`target` made the same as `source` (skipped names aside, at any depth): files copied only when their
    size or time differs, files and folders that are no longer in `source` removed. Returns the files copied."""
    copied = 0
    target.mkdir(parents=True, exist_ok=True)
    here = {entry.name: entry for entry in os.scandir(source) if entry.name not in skipped}
    for entry in os.scandir(target):
        if entry.name in skipped:
            continue                            # The copy's own: its build/ (handled apart), its caches.
        if entry.name not in here or here[entry.name].is_dir() != entry.is_dir():
            if entry.is_dir() and not entry.is_symlink():
                shutil.rmtree(entry.path)
            else:
                os.remove(entry.path)
    for name, entry in here.items():
        if entry.is_dir():
            copied += sync_tree(Path(entry.path), target / name, skipped)
        elif not same_file(Path(entry.path), target / name):
            shutil.copy2(entry.path, target / name)
            copied += 1
    return copied


def prepare(worker, trash):
    """The copy brought up to date, and an empty build/ holding the project's build files."""
    copied = sync_tree(ROOT, worker)
    build = worker / "build"
    if build.exists():
        aside = trash / ("%s-%d" % (worker.name, time.time_ns()))
        try:
            build.rename(aside)                 # Deleted meanwhile, while the tests run.
        except OSError:
            shutil.rmtree(build)
    build.mkdir()
    for item in BUILD.iterdir():
        if item.is_file() and not item.name.startswith(SKIPPED_BUILD_FILES):
            shutil.copy2(item, build / item.name)
    return copied


def read_json(path):
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}


def units_of(modules, known, tests, workers):
    """Each module a unit, or several when it is longer than half a process's share and its tests' times are
    known: the tests shared longest first; part 0 is the module but the tests named in the others."""
    def weight(name):
        return known.get(name, (ROOT / "tests" / (name + ".py")).stat().st_size / 2000.0)
    share = sum(weight(m) for m in modules) / max(1, workers)
    limit = max(8.0, share / 2)
    units = []
    for module in modules:
        mine = {test: seconds for test, seconds in tests.items() if test.split(".", 1)[0] == module}
        parts = min(len(mine), math.ceil(weight(module) / limit)) if mine else 1
        if parts <= 1:
            units.append(({"module": module}, weight(module)))
            continue
        bins = [[0.0, []] for _ in range(parts)]
        for test, seconds in sorted(mine.items(), key=lambda item: -item[1]):
            lightest = min(bins, key=lambda b: b[0])
            lightest[0] += seconds
            lightest[1].append(test)
        named = [test for _, names in bins[1:] for test in names]
        units.append(({"module": module, "except": named}, bins[0][0]))
        for seconds, names in bins[1:]:
            if names:
                units.append(({"module": module, "only": names}, seconds))
    return units


def share_out(units, workers):
    """Longest first, each to the process with the least so far."""
    loads = [[0.0, []] for _ in range(workers)]
    for unit, seconds in sorted(units, key=lambda u: -u[1]):
        lightest = min(loads, key=lambda load: load[0])
        lightest[0] += seconds
        lightest[1].append(unit)
    return [names for _, names in loads if names]


def label(unit):
    if "only" in unit:
        return "%s (%d)" % (unit["module"], len(unit["only"]))
    if "except" in unit:
        return "%s (sauf %d)" % (unit["module"], len(unit["except"]))
    return unit["module"]


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--workers", type=int, default=min(16, max(2, (os.cpu_count() or 4) * 2 // 3)))
    parser.add_argument("modules", nargs="*", help="test modules (test_x), all of them by default")
    args = parser.parse_args()
    modules = args.modules or sorted(p.stem for p in (ROOT / "tests").glob("test_*.py"))
    known, tests = read_json(DURATIONS), read_json(TEST_TIMES)
    workers = max(1, args.workers)
    # Inside a process the units keep the name order discover uses: some tests rely on what an earlier one
    # of the same process left (test_smp runs before test_spread), as in the whole suite run at once.
    groups = [sorted(names, key=lambda u: (u["module"], "only" in u))
              for names in share_out(units_of(modules, known, tests, workers), workers)]
    base = Path(tempfile.gettempdir()) / "xenonos-tests"
    trash = base / "corbeille"
    trash.mkdir(parents=True, exist_ok=True)
    started = time.time()
    with concurrent.futures.ThreadPoolExecutor(max_workers=len(groups)) as pool:
        copied = sum(pool.map(lambda i: prepare(base / ("w%d" % i), trash), range(len(groups))))
    prepared = time.time() - started
    cleaner = threading.Thread(target=shutil.rmtree, args=(trash,), kwargs={"ignore_errors": True}, daemon=True)
    cleaner.start()
    environment = dict(os.environ, XENONOS_ZIG=find_zig())
    running = []
    for index, units in enumerate(groups):
        worker = base / ("w%d" % index)
        report = worker / "build" / "lot.json"
        listed = worker / "build" / "lot-unites.json"
        listed.write_text(json.dumps(units), encoding="utf-8")
        output = open(worker / "build" / "lot.txt", "w", encoding="utf-8", errors="replace")
        process = subprocess.Popen([sys.executable, "-X", "faulthandler", str(worker / "scripts" / "tests_lot.py"),
                                    str(report), str(listed)], cwd=worker, stdout=output, stderr=subprocess.STDOUT,
                                   env=environment)
        running.append((worker, units, report, output, process))
    totals = {"run": 0, "failures": 0, "errors": 0, "skipped": 0, "expected": 0, "unexpected": 0}
    durations, cache = {}, {}
    lost = []
    with open(RESULTS, "w", encoding="utf-8", errors="replace") as results:
        for worker, units, report, output, process in running:
            process.wait()
            output.close()
            results.write("===== %s : %s\n" % (worker.name, " ".join(label(u) for u in units)))
            results.write((worker / "build" / "lot.txt").read_text(encoding="utf-8", errors="replace"))
            if not report.exists():                 # The process itself fell: its units count as errors.
                lost.extend(label(u) for u in units)
                continue
            done = json.loads(report.read_text(encoding="utf-8"))
            for key in totals:
                totals[key] += done["totals"][key]
            for unit, seconds in done["durations"].items():
                durations[unit] = durations.get(unit, 0.0) + seconds
            tests.update(done.get("tests", {}))
            for key, count in done.get("cache", {}).items():
                cache[key] = cache.get(key, 0) + count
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
    known.update(durations)
    DURATIONS.write_text(json.dumps(known, indent=1, sort_keys=True), encoding="utf-8")
    TEST_TIMES.write_text(json.dumps(tests, indent=1, sort_keys=True), encoding="utf-8")
    cache_compilation.trim(CACHE_MOST)
    cleaner.join()
    print("Ran %d tests in %.0f s, %d processes: %s" % (totals["run"], seconds, len(running), verdict))
    print("Copies prêtes en %.1f s (%d fichiers copiés) ; compilations reprises du cache : %d, faites : %d"
          % (prepared, copied, cache.get("repris", 0), cache.get("compiles", 0)))
    return 0 if not problems else 1


if __name__ == "__main__":
    sys.exit(main())
