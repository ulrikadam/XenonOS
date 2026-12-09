"""The compilation cache of the project's PC work (7 December 2026, the user's "pour les tests et
compilation sur le PC on doit absolument trouver une solution pour accélérer").

A compiler run that makes an object (`zig clang ... -c SOURCE -o OBJECT`, or `zig cc`) is looked up
first: the same command (the object's own name set aside, the project's folder written <RACINE> so that
the test processes' copies share it), the same compiler, and every file it read the same (the source and
each header, by their SHA-256, as the compiler's own list of them says, `-MD`): the object kept from that
run is copied in its place, with what the compiler printed then, instead of compiling again. Anything else
(a link, a failed compile, a command it does not understand) runs as it is and is not kept. The objects
are the compiler's own bytes: a build from the cache is the same, byte for byte, as one without.

The cache lives outside the project, in %LOCALAPPDATA%\\XenonOS\\cache-compilation (XENONOS_CACHE to put
it elsewhere; XENONOS_CACHE=0 to go without); `python scripts/cache_compilation.py` says how big it is,
`--vider` empties it. scripts/build.py uses it for every compile; scripts/tests_lot.py, for every compile
the tests ask for (subprocess.run).
"""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
VERSION = "2"                                   # Changed when the way of keying changes.
_lock = threading.Lock()
_hashes = {}                                    # (path, size, mtime_ns) -> sha256: a file read once a process.
counts = {"repris": 0, "compiles": 0, "autres": 0}


def folder():
    """Where the cache lives, or None when it is switched off."""
    chosen = os.environ.get("XENONOS_CACHE")
    if chosen == "0":
        return None
    if chosen:
        return Path(chosen)
    base = os.environ.get("LOCALAPPDATA") or tempfile.gettempdir()
    return Path(base) / "XenonOS" / "cache-compilation"


def _norm(path):
    return os.path.normcase(os.path.abspath(path))


_ROOT_FORMS = sorted({str(ROOT), ROOT.as_posix(), _norm(ROOT), _norm(ROOT).replace("\\", "/")}, key=len, reverse=True)


def _neutral(text):
    """The project's folder written <RACINE>, whatever its spelling (case, separators)."""
    for form in _ROOT_FORMS:
        text = re.sub(re.escape(form), "<RACINE>", text, flags=re.IGNORECASE)
    return text


RECENT = 3.0                                    # Seconds: a file written since is read again every time.


def _file_hash(path):
    """Its SHA-256, remembered by its size and time, except for a file written in the last seconds: the
    file system's clock moves by steps, and a test that writes a source again at once (FAULTS) could keep
    the same size and time with other bytes."""
    try:
        st = os.stat(path)
    except OSError:
        return None
    key = (path, st.st_size, st.st_mtime_ns)
    fresh = time.time() - st.st_mtime < RECENT
    with _lock:
        known = None if fresh else _hashes.get(key)
    if known:
        return known
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for piece in iter(lambda: f.read(1 << 20), b""):
            h.update(piece)
    digest = h.hexdigest()
    if not fresh:
        with _lock:
            _hashes[key] = digest
    return digest


def _compile(command, cwd):
    """(source, output index) of a compiler run that makes one object (-c) or one listing (-S), else None."""
    if not isinstance(command, (list, tuple)) or len(command) < 5:
        return None
    words = [str(w) for w in command]
    if Path(words[0]).stem.lower() not in ("zig", "zig-wrapper") or words[1] not in ("clang", "cc"):
        return None
    if ("-c" not in words and "-S" not in words) or words.count("-o") != 1 or any(w in ("-E", "-M", "-MM", "-MD", "-MMD", "-MF", "-")
                                                           for w in words):
        return None
    out = words.index("-o") + 1
    sources = [w for i, w in enumerate(words[2:], start=2)
               if i != out and Path(w).suffix.lower() in (".c", ".s") and not w.startswith("-")]
    if out >= len(words) or len(sources) != 1:
        return None
    return sources[0], out


def _zig_identity(zig):
    try:
        st = os.stat(zig)
        return "%s %d %d" % (Path(zig).name, st.st_size, st.st_mtime_ns)
    except OSError:
        return None


def _key(words, out, cwd, source):
    """The command, the compiler and the source's own bytes: a test that compiles each of its faults under
    one name (tests/test_*.py, FAULTS) keeps one object for each."""
    zig = _zig_identity(words[0])
    digest = _file_hash(_norm(os.path.join(cwd or os.getcwd(), source)))
    if not zig or not digest:
        return None
    rest = [_neutral(w) for i, w in enumerate(words[1:], start=1) if i != out]
    text = json.dumps([VERSION, zig, _neutral(str(cwd or "")), rest, digest])
    return hashlib.sha256(text.encode("utf-8")).hexdigest()


def _read_deps(depfile, cwd):
    text = Path(depfile).read_text(encoding="utf-8", errors="replace").replace("\\\r\n", " ").replace("\\\n", " ")
    at = text.find(": ")
    if at < 0:
        return []
    deps, word, i, body = [], [], 0, text[at + 2:]
    while i < len(body):
        c = body[i]
        if c == "\\" and i + 1 < len(body) and body[i + 1] == " ":
            word.append(" ")
            i += 2
            continue
        if c in " \t\r\n":
            if word:
                deps.append("".join(word))
                word = []
        else:
            word.append(c)
        i += 1
    if word:
        deps.append("".join(word))
    return [_norm(os.path.join(cwd or os.getcwd(), d)) for d in deps]


def _result(command, code, out, err, text):
    if not text:
        out, err = out.encode("utf-8"), err.encode("utf-8")
    return subprocess.CompletedProcess(command, code, out, err)


def run(command, real_run=subprocess.run, **options):
    """subprocess.run(command, **options), from the cache when it can be."""
    base = folder()
    cwd = options.get("cwd")
    found = _compile(command, cwd) if base else None
    if not found:
        with _lock:
            counts["autres"] += 1
        return real_run(command, **options)
    words = [str(w) for w in command]
    source, out = found
    key = _key(words, out, cwd, source)
    if not key:
        return real_run(command, **options)
    text = bool(options.get("text") or options.get("universal_newlines") or options.get("encoding"))
    manifest = base / key[:2] / (key + ".json")
    target = Path(cwd or os.getcwd()) / words[out]
    try:
        kept = json.loads(manifest.read_text(encoding="utf-8"))
        same = all(_file_hash(_neutral_back(path)) == digest for path, digest in kept["deps"])
        stored = base / "objets" / kept["objet"][:2] / kept["objet"]
        if same and stored.exists():
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(stored, target)
            os.utime(stored)                    # Used: kept longest when the cache is trimmed.
            with _lock:
                counts["repris"] += 1
            return _result(command, 0, kept.get("sortie", ""), kept.get("erreurs", ""), text)
    except (OSError, ValueError, KeyError):
        pass
    # Compiled now, with the list of what it reads.
    handle, depfile = tempfile.mkstemp(suffix=".d", prefix="cache-")
    os.close(handle)
    try:
        options_text = dict(options)
        options_text.pop("check", None)
        done = real_run(list(command) + ["-MD", "-MF", depfile], **options_text)
        with _lock:
            counts["compiles"] += 1
        if done.returncode == 0 and target.exists():
            try:
                deps = _read_deps(depfile, cwd)
                listed = []
                for path in deps:
                    digest = _file_hash(path)
                    if digest is None:
                        listed = None
                        break
                    listed.append([_neutral(path), digest])
                if listed is not None:
                    data = target.read_bytes()
                    objet = hashlib.sha256(data).hexdigest()
                    stored = base / "objets" / objet[:2] / objet
                    if not stored.exists():
                        stored.parent.mkdir(parents=True, exist_ok=True)
                        _write_atomic(stored, data)
                    sortie, erreurs = done.stdout or "", done.stderr or ""
                    if isinstance(sortie, bytes): sortie = sortie.decode("utf-8", "replace")
                    if isinstance(erreurs, bytes): erreurs = erreurs.decode("utf-8", "replace")
                    manifest.parent.mkdir(parents=True, exist_ok=True)
                    _write_atomic(manifest, json.dumps({"deps": listed, "objet": objet, "sortie": sortie,
                                                        "erreurs": erreurs}).encode("utf-8"))
            except OSError:
                pass
        if options.get("check") and done.returncode:
            raise subprocess.CalledProcessError(done.returncode, command, done.stdout, done.stderr)
        return done
    finally:
        try:
            os.remove(depfile)
        except OSError:
            pass


def _neutral_back(path):
    return path.replace("<RACINE>", _norm(ROOT))


def _write_atomic(path, data):
    handle, temporary = tempfile.mkstemp(dir=str(path.parent), prefix=".tmp-")
    with os.fdopen(handle, "wb") as f:
        f.write(data)
    os.replace(temporary, path)


def install():
    """subprocess.run goes through the cache, for every compile asked in this process (the tests)."""
    if getattr(subprocess.run, "_cache_compilation", False):
        return
    real = subprocess.run

    def through_cache(command, *args, **options):
        if args:
            return real(command, *args, **options)
        return run(command, real, **options)
    through_cache._cache_compilation = True
    subprocess.run = through_cache


def size():
    base = folder()
    total = files = 0
    if base and base.exists():
        for root, _, names in os.walk(base):
            for n in names:
                files += 1
                total += os.path.getsize(os.path.join(root, n))
    return total, files


def trim(most=3 << 30):
    """Down to `most` bytes: the objects used longest ago go first (their lists stay, and miss)."""
    base = folder()
    if not base or not (base / "objets").exists():
        return 0
    objects = []
    for root, _, names in os.walk(base / "objets"):
        for n in names:
            p = os.path.join(root, n)
            st = os.stat(p)
            objects.append((st.st_mtime, st.st_size, p))
    total = sum(s for _, s, _ in objects)
    gone = 0
    for _, s, p in sorted(objects):
        if total <= most:
            break
        try:
            os.remove(p)
            total -= s
            gone += 1
        except OSError:
            pass
    return gone


if __name__ == "__main__":
    if "--vider" in sys.argv:
        base = folder()
        if base and base.exists():
            shutil.rmtree(base)
        print("Cache de compilation vidé.")
    else:
        total, files = size()
        print("Cache de compilation : %s, %d fichiers, %.1f Mo" % (folder(), files, total / 1e6))
