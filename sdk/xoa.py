#!/usr/bin/env python3
"""xoa.py: make XenonOS programs (.XOA) without building the kernel.

    python xoa.py zig                 get the compiler, Zig 0.14.1 (once)
    python xoa.py new NAME            a new program's folder, from the template
    python xoa.py build FOLDER        FOLDER/main.c and the rest -> build/NAME.XOA
    python xoa.py save NAME           a blank save file, build/NAME.SAV
    python xoa.py info FILE.XOA       what a program is: rights, services, size
    python xoa.py where NAME ADDRESS  the function at the address a fault screen gave

In French: nouveau, compiler, sauvegarde, infos, adresse. The guide: README.md
(English) or LISEZMOI.md (French), beside this file.

The flags and the link are those of scripts/build.py, the build of XenonOS
itself: the same sources and the same Zig give the same bytes
(tests/test_sdk.py checks it for every program of apps/). Needs Python 3.8
or later and nothing else.
"""
import argparse
import concurrent.futures
import hashlib
import locale
import os
from pathlib import Path
import platform
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
import zipfile

SDK_VERSION = "1.36.0"                  # The XenonOS release this kit comes with (include/version.h).
HERE = Path(__file__).resolve().parent
EXE = ".exe" if sys.platform == "win32" else ""

# Zig 0.14.1, the compiler XenonOS is built with: the official archives and
# their SHA-256, from https://ziglang.org/download/index.json.
ZIG_VERSION = "0.14.1"
ZIG_URL = "https://ziglang.org/download/0.14.1/"
ZIG_ARCHIVES = {
    ("windows", "x86_64"): ("zig-x86_64-windows-0.14.1.zip",
                            "554f5378228923ffd558eac35e21af020c73789d87afeabf4bfd16f2e6feed2c", 82229343),
    ("windows", "aarch64"): ("zig-aarch64-windows-0.14.1.zip",
                             "b5aac0ccc40dd91e8311b1f257717d8e3903b5fefb8f659de6d65a840ad1d0e7", 78125379),
    ("linux", "x86_64"): ("zig-x86_64-linux-0.14.1.tar.xz",
                          "24aeeec8af16c381934a6cd7d95c807a8cb2cf7df9fa40d359aa884195c4716c", 49086504),
    ("linux", "aarch64"): ("zig-aarch64-linux-0.14.1.tar.xz",
                           "f7a654acc967864f7a050ddacfaa778c7504a0eca8d2b678839c21eea47c992b", 44954692),
    ("macos", "x86_64"): ("zig-x86_64-macos-0.14.1.tar.xz",
                          "b0f8bdfb9035783db58dd6c19d7dea89892acc3814421853e5752fe4573e5f43", 51044512),
    ("macos", "aarch64"): ("zig-aarch64-macos-0.14.1.tar.xz",
                           "39f3dc5e79c22088ce878edc821dedb4ca5a1cd9f5ef915e9b3cc3053e8faefa", 45903552),
}

# scripts/build.py's flags, word for word (tests/test_sdk.py compares them).
COMMON = ["--target=powerpc-none-elf", "-mbig-endian", "-m32", "-ffreestanding", "-fno-builtin",
          "-fno-stack-protector", "-fno-pic", "-fno-pie", "-fno-unwind-tables",
          "-fno-asynchronous-unwind-tables", "-nostdinc"]
C_FLAGS = ["-mcpu=powerpc", "-msoft-float", "-mno-altivec", "-std=c11", "-O2", "-Wall", "-Wextra", "-Wshadow",
           "-Werror"]
WARNINGS = ("-Wall", "-Wextra", "-Wshadow", "-Werror")
LINK = ["-m", "elf32ppc", "--build-id=none", "--no-undefined", "--fatal-warnings", "--strip-all", "-z",
        "max-page-size=4096"]

# Where a program lives (include/xo_app.h, apps/app_user.ld, apps/app.ld): 4 MiB, the last 64 KiB its stack.
USER_MAGIC, ALL_RIGHTS_MAGIC = 0x584F4155, 0x584F4150      # "XOAU", "XOAP"
AREA = {USER_MAGIC: (0x30400000, 0x307F0000), ALL_RIGHTS_MAGIC: (0x00400000, 0x007F0000)}
# The first release of XenonOS that offers each version of the services.
SINCE = [(16, "V1.32.0"), (15, "V1.25.0"), (14, "V1.21.0"), (13, "V1.20.0"), (12, "V1.17.0"), (11, "V1.15.0"), (10, "V1.14.0"), (0, "V1.0.0")]
NAME = re.compile(r"^[A-Za-z0-9_-]{1,8}$")


# ---------------------------------------------------------------- messages

def french():
    """French when the user's language is French (XOA_LANG, LANG, then the system's)."""
    for value in (os.environ.get("XOA_LANG"), os.environ.get("LC_ALL"), os.environ.get("LC_MESSAGES"),
                  os.environ.get("LANG")):
        if value:
            return value.lower().startswith("fr")
    try:
        found = locale.getlocale()[0] or ""
    except ValueError:
        found = ""
    return found.lower().startswith(("fr", "french"))


FR = french()


def say(english, francais):
    print(francais if FR else english, flush=True)


class Refused(Exception):
    """A clear reason to stop, shown without a traceback."""

    def __init__(self, english, francais):
        super().__init__(francais if FR else english)


def shown(path):
    """A path as the user would type it: relative to where they are, when it is below."""
    try:
        return str(Path(path).resolve().relative_to(Path.cwd().resolve()))
    except ValueError:
        return str(path)


# ---------------------------------------------------------------- the kit's files

def source_tree():
    """The XenonOS source tree this file sits in (sdk/ beside include/ and apps/), or None."""
    root = HERE.parent
    return root if (root / "scripts/build.py").is_file() and (root / "include/xo_app.h").is_file() else None


def kit_files():
    """The headers' folder and the link scripts' folder: the kit's own, or the source tree's."""
    for include, scripts in ((HERE / "include", HERE / "ld"), (HERE.parent / "include", HERE.parent / "apps")):
        if (include / "xo_app.h").is_file() and (scripts / "app_user.ld").is_file() and (scripts / "app.ld").is_file():
            return include, scripts
    raise Refused("The kit is incomplete: include/xo_app.h or ld/app_user.ld is missing beside xoa.py.",
                  "Le kit est incomplet : include/xo_app.h ou ld/app_user.ld manque à côté de xoa.py.")


# ---------------------------------------------------------------- Zig

def host():
    system = "windows" if sys.platform == "win32" else "macos" if sys.platform == "darwin" else \
        "linux" if sys.platform.startswith("linux") else sys.platform
    machine = platform.machine().lower()
    machine = {"amd64": "x86_64", "x64": "x86_64", "arm64": "aarch64"}.get(machine, machine)
    return system, machine


def zig_version(zig):
    try:
        return subprocess.run([str(zig), "version"], check=True, capture_output=True, text=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return None


def find_zig(explicit=None):
    """--zig, then XENONOS_ZIG, then the kit's zig/ folder, then the source tree's, then the PATH."""
    if explicit:
        candidates, told = [Path(explicit)], True
    elif os.environ.get("XENONOS_ZIG"):
        candidates, told = [Path(os.environ["XENONOS_ZIG"])], True
    else:
        candidates, told = [HERE / "zig" / ("zig" + EXE)], False
        root = source_tree()
        if root:                                    # As scripts/build.py looks for it.
            candidates += [root / "tools/zig/zig.exe", root.parents[1] / "work/zig/zig-x86_64-windows-0.14.1/zig.exe"]
        on_path = shutil.which("zig")
        if on_path:
            candidates.append(Path(on_path))
    for candidate in candidates:
        if candidate.is_file():
            version = zig_version(candidate)
            if version is None:
                continue
            if version != ZIG_VERSION:
                say("Warning: %s is Zig %s; XenonOS is built with Zig %s. The program will probably work, "
                    "but its bytes may differ from the official build's." % (candidate, version, ZIG_VERSION),
                    "Attention : %s est Zig %s ; XenonOS est compilé avec Zig %s. Le programme marchera "
                    "sans doute, mais ses octets peuvent différer de la compilation officielle."
                    % (candidate, version, ZIG_VERSION))
            return str(candidate.resolve())
        if told:
            break
    raise Refused("Zig %s was not found. Get it once with:  python xoa.py zig\n"
                  "(or install Zig %s yourself and give its path with --zig or XENONOS_ZIG)." % (ZIG_VERSION, ZIG_VERSION),
                  "Zig %s est introuvable. Récupérez-le une fois avec :  python xoa.py zig\n"
                  "(ou installez Zig %s vous-même et donnez son chemin par --zig ou XENONOS_ZIG)." % (ZIG_VERSION, ZIG_VERSION))


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def inside(base, target):
    base, target = os.path.abspath(base), os.path.abspath(target)
    return os.path.commonpath([base, target]) == base


def unpack(archive, into):
    """The archive's files into `into`, refusing any name that would land outside it."""
    if archive.name.endswith(".zip"):
        with zipfile.ZipFile(archive) as zipped:
            for member in zipped.namelist():
                if not inside(into, os.path.join(into, member)):
                    raise Refused("Unsafe name in the archive: " + member, "Nom dangereux dans l'archive : " + member)
            zipped.extractall(into)
    else:
        with tarfile.open(archive, "r:xz") as tarred:
            for member in tarred.getmembers():
                if not inside(into, os.path.join(into, member.name)) or member.isdev():
                    raise Refused("Unsafe name in the archive: " + member.name,
                                  "Nom dangereux dans l'archive : " + member.name)
                if (member.issym() or member.islnk()) and not inside(
                        into, os.path.join(into, os.path.dirname(member.name), member.linkname)):
                    raise Refused("Unsafe link in the archive: " + member.name,
                                  "Lien dangereux dans l'archive : " + member.name)
            if hasattr(tarfile, "data_filter"):
                tarred.extractall(into, filter="data")
            else:
                tarred.extractall(into)


def get_zig(args):
    """Zig 0.14.1 into the kit's zig/ folder: the official archive, its SHA-256 checked before anything is
    unpacked. Nothing is installed elsewhere; deleting the folder takes it away."""
    target = HERE / "zig"
    zig = target / ("zig" + EXE)
    if zig.is_file() and zig_version(zig) == ZIG_VERSION:
        say("Zig %s is already here: %s" % (ZIG_VERSION, shown(zig)), "Zig %s est déjà là : %s" % (ZIG_VERSION, shown(zig)))
        return 0
    wanted = ZIG_ARCHIVES.get(host())
    if not wanted:
        raise Refused("No official Zig %s archive is known here for %s %s: install Zig %s yourself "
                      "(https://ziglang.org/download/) and give its path with --zig." % ((ZIG_VERSION,) + host() + (ZIG_VERSION,)),
                      "Aucune archive officielle de Zig %s n'est connue ici pour %s %s : installez Zig %s vous-même "
                      "(https://ziglang.org/download/) et donnez son chemin par --zig." % ((ZIG_VERSION,) + host() + (ZIG_VERSION,)))
    name, digest, size = wanted
    archive = Path(args.archive) if args.archive else HERE / "zig-download" / name
    if not archive.is_file():
        if args.archive:
            raise Refused("Archive not found: " + str(archive), "Archive introuvable : " + str(archive))
        archive.parent.mkdir(exist_ok=True)
        partial = archive.with_name(archive.name + ".partial")
        say("Downloading %s from ziglang.org (%d MB)..." % (name, size // 1000000),
            "Téléchargement de %s depuis ziglang.org (%d Mo)..." % (name, size // 1000000))
        with urllib.request.urlopen(ZIG_URL + name) as answer, open(partial, "wb") as output:
            got, step = 0, 0
            for block in iter(lambda: answer.read(1 << 20), b""):
                output.write(block)
                got += len(block)
                if got * 10 // size > step:
                    step = got * 10 // size
                    print("  %d %%" % min(100, step * 10), flush=True)
        partial.replace(archive)
    if sha256(archive) != digest:
        raise Refused("The archive's SHA-256 is not the official one: nothing was unpacked. Delete %s and try again."
                      % archive, "L'empreinte SHA-256 de l'archive n'est pas l'officielle : rien n'a été extrait. "
                      "Supprimez %s et recommencez." % archive)
    say("SHA-256 checked. Unpacking...", "Empreinte SHA-256 vérifiée. Extraction...")
    work = Path(tempfile.mkdtemp(prefix="zig-", dir=HERE))
    try:
        unpack(archive, work)
        tops = [p for p in work.iterdir()]
        if len(tops) != 1 or not (tops[0] / ("zig" + EXE)).is_file():
            raise Refused("The archive does not hold zig%s where expected." % EXE,
                          "L'archive ne contient pas zig%s là où il est attendu." % EXE)
        if target.exists():
            shutil.rmtree(target)
        tops[0].replace(target)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    (target / "PROVENANCE.txt").write_text(ZIG_URL + name + "\nSHA256 " + digest + "\n", encoding="utf-8")
    version = zig_version(zig)
    if version != ZIG_VERSION:
        raise Refused("Zig was unpacked but does not run here (%s)." % version,
                      "Zig a été extrait mais ne fonctionne pas ici (%s)." % version)
    if not args.archive:
        shutil.rmtree(HERE / "zig-download", ignore_errors=True)
    say("Zig %s is ready: %s" % (ZIG_VERSION, shown(zig)), "Zig %s est prêt : %s" % (ZIG_VERSION, shown(zig)))
    return 0


# ---------------------------------------------------------------- building

def app_sources(folder):
    """A program's C files, as scripts/build.py's app_sources: main.c, the other .c files of its folder, then
    those its sources.txt names, (path, extra flags, its own code or not). "noyau" lines are built with every
    warning, "tiers" lines (code of others, kept as it is) without, with the flags of the last "options" line."""
    found = [(folder / "main.c", [], True)] + [(p, [], True) for p in sorted(folder.glob("*.c")) if p.name != "main.c"]
    listed = folder / "sources.txt"
    options, searched = [], []
    if listed.is_file():
        for line in listed.read_text(encoding="utf-8").splitlines():
            words = shlex.split(line, comments=True, posix=True)
            if not words:
                continue
            if words[0] == "options":
                options = [("-I" + str((folder / w[2:]).resolve())) if w.startswith("-I") else w for w in words[1:]]
            elif words[0] in ("noyau", "tiers") and len(words) == 2:
                found.append(((folder / words[1]).resolve(), list(options) if words[0] == "tiers" else [],
                              words[0] == "noyau"))
            elif words[0] == "inclure" and len(words) == 2:
                # A folder of headers for every file, the program's own too, searched as the system's.
                searched += ["-isystem", str((folder / words[1]).resolve())]
            elif words[0] in ("lien", "nom"):
                pass                                # app_link's, program_name's.
            else:
                raise Refused("%s: line not understood: %s" % (listed, line), "%s : ligne incomprise : %s" % (listed, line))
    if searched:
        found = [(source, searched + extra, own) for source, extra, own in found]
    for source, _, _ in found:
        if not source.is_file():
            raise Refused("%s names a file that is missing: %s" % (listed, source),
                          "%s nomme un fichier absent : %s" % (listed, source))
    return found


# V1.20.0: the AltiVec instructions the Xenon's vector unit (VMX128) does not have: the integer
# multiplications and the sums across, whose encodings VMX128 took for its own (libxenon's GCC patch of
# 2007 takes them out of the compiler), and the data streams, which neither VMX128 nor Cell kept.
# A program that asks for the vector unit is refused when it holds one.
NO_VA = {32: "vmhaddshs", 33: "vmhraddshs", 34: "vmladduhm", 36: "vmsumubm", 37: "vmsummbm", 38: "vmsumuhm",
         39: "vmsumuhs", 40: "vmsumshm", 41: "vmsumshs"}
NO_VX = {8: "vmuloub", 72: "vmulouh", 264: "vmulosb", 328: "vmulosh", 520: "vmuleub", 584: "vmuleuh",
         776: "vmulesb", 840: "vmulesh", 1544: "vsum4ubs", 1608: "vsum4shs", 1672: "vsum2sws", 1800: "vsum4sbs",
         1928: "vsumsws"}
NO_X31 = {342: "dst", 374: "dstst", 822: "dss"}


def missing_on_xenon(word):
    """The name of the instruction `word` when the Xenon does not have it, else None."""
    op = word >> 26
    if op == 4:
        return NO_VA.get(word & 0x3f) or NO_VX.get(word & 0x7ff)
    if op == 31:
        return NO_X31.get((word >> 1) & 0x3ff)
    return None


def vector_problems(data):
    """[(address, name)] of every instruction of a program (ELF32, big-endian) that the Xenon does not have:
    the words of its sections of code."""
    import struct
    shoff, = struct.unpack(">I", data[32:36])
    size, count = struct.unpack(">HH", data[46:50])
    found = []
    for i in range(count):
        _, kind, flags, address, offset, length = struct.unpack(">6I", data[shoff + i * size: shoff + i * size + 24])
        if kind != 1 or not flags & 4:                  # SHT_PROGBITS, SHF_EXECINSTR.
            continue
        for at in range(0, length - length % 4, 4):
            name = missing_on_xenon(struct.unpack(">I", data[offset + at: offset + at + 4])[0])
            if name:
                found.append((address + at, name))
    return found


def app_link(folder):
    """The words of a program's "lien" lines (sources.txt), added to its link, as scripts/build.py's app_link."""
    listed, words = folder / "sources.txt", []
    if listed.is_file():
        for line in listed.read_text(encoding="utf-8").splitlines():
            parts = shlex.split(line, comments=True, posix=True)
            if parts and parts[0] == "lien":
                words += parts[1:]
    return words


def program_name(folder):
    """The program's file name: its sources.txt's "nom" line (V1.22.0), else its folder's name."""
    name = folder.name.upper()
    listed = folder / "sources.txt"
    if listed.is_file():
        for line in listed.read_text(encoding="utf-8").splitlines():
            parts = shlex.split(line, comments=True, posix=True)
            if parts and parts[0] == "nom" and len(parts) == 2:
                name = parts[1].upper()
    if not NAME.match(name):
        raise Refused("The folder's name gives the program's: 1 to 8 letters, digits, - or _ (here \"%s\")."
                      % folder.name, "Le nom du dossier donne celui du programme : 1 à 8 lettres, chiffres, - ou _ "
                      "(ici « %s »)." % folder.name)
    return name


def compile_program(folder, out, zig, quiet=False):
    """FOLDER -> OUT/NAME.XOA, as scripts/build.py builds apps/NAME. Returns the file's path."""
    folder = Path(folder).resolve()
    main = folder / "main.c"
    if not main.is_file():
        raise Refused("%s has no main.c." % shown(folder), "%s n'a pas de main.c." % shown(folder))
    name = program_name(folder)
    include, scripts = kit_files()
    text = main.read_text(encoding="utf-8")
    flags = C_FLAGS
    # A program that computes with floating point numbers says so (include/xo_app.h, version 7).
    if "#define XO_APP_FLOAT" in text:
        flags = [f for f in C_FLAGS if f != "-msoft-float"] + ["-mhard-float"]
    # The vector unit (version 13): its own files built with it, without the compiler's own vectorizing (it
    # would use the integer multiplications the Xenon lacks); those of others when their options say so;
    # altivec.h is the compiler's, in Zig's folder.
    vector = "#define XO_APP_VECTOR" in text
    own_flags = flags
    if vector:
        flags = flags + ["-idirafter", str(Path(zig).parent / "lib" / "include")]
        own_flags = [{"-mno-altivec": "-maltivec", "-msoft-float": "-mhard-float"}.get(f, f) for f in flags]
        own_flags = own_flags + ["-fno-vectorize", "-fno-slp-vectorize"]   # And the processor's floating point.
    includes = ["-isystem", str(folder / "libc")] if (folder / "libc").is_dir() else []
    # The file names a program keeps (__FILE__) start at its folder's name, never at the PC's folders.
    includes += ["-ffile-prefix-map=%s=%s" % (folder, folder.name)]
    # Without rights unless it asks for all of them (docs/PROTECTION.md).
    protected = "#define XO_APP_ALL_RIGHTS" not in text
    sources = app_sources(folder)
    out = Path(out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    target = out / (name + ".XOA")
    clang = [zig, "clang", *COMMON, "-I", str(include)]
    with tempfile.TemporaryDirectory(prefix="xoa-") as work:
        commands = []
        for number, (source, extra, own) in enumerate(sources):
            obj = Path(work) / ("%03d-%s.o" % (number, source.stem))
            used = own_flags if own else [f for f in flags if f not in WARNINGS] + ["-w"]
            commands.append((source, obj, [*clang, *used, *includes, *extra, "-DXO_APP_BUILD=1", "-c", str(source),
                                           "-o", str(obj)]))
        with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 2) as pool:
            done = list(pool.map(lambda c: subprocess.run(c[2], capture_output=True, text=True), commands))
        failed = False
        for (source, _, _), result in zip(commands, done):
            if result.stdout or result.stderr:
                sys.stderr.write(result.stdout + result.stderr)
            failed = failed or result.returncode != 0
        if failed:
            raise Refused("Compilation failed: see the messages above (file:line: error).",
                          "La compilation a échoué : voir les messages ci-dessus (fichier:ligne: error).")
        script = scripts / ("app_user.ld" if protected else "app.ld")
        # The map beside it says where each function is (command "where"); it changes nothing in the .XOA.
        chart = out / (name + ".map")
        result = subprocess.run([zig, "ld.lld", *LINK, *app_link(folder), "-T", str(script), "-Map=" + str(chart),
                                 "-o", str(target),
                                 *[str(c[1]) for c in commands]], capture_output=True, text=True)
        if result.returncode != 0:
            sys.stderr.write(result.stdout + result.stderr)
            raise Refused("The link failed: see the message above (%s)." % hint(result.stderr),
                          "L'édition des liens a échoué : voir le message ci-dessus (%s)." % hint(result.stderr, True))
        # Its objects were in a folder now gone: each is named by its source instead.
        text_map = chart.read_text(encoding="utf-8", errors="replace")
        for source, obj, _ in commands:
            for spelling in {str(obj), str(obj).replace("\\", "/")}:
                text_map = text_map.replace(spelling, shown(source))
        chart.write_text(text_map, encoding="utf-8")
    problems = vector_problems(target.read_bytes()) if vector else []
    if problems:
        named = functions(chart)
        said = []
        for address, instruction in problems[:3]:
            where = [f for f in named if f[0] <= address < f[0] + max(f[1], 4)]
            said.append("%s (%08X, %s)" % (instruction, address, where[0][2] if where else "?"))
        target.unlink()
        raise Refused("%d AltiVec instruction(s) the Xenon does not have: %s. Its vector unit has no integer "
                      "multiplication (vec_mladd, vec_msum, vec_mule, vec_mulo, vec_madds, vec_mradds) and no "
                      "sum across (vec_sums, vec_sum4s): see LISEZMOI.md." % (len(problems), ", ".join(said)),
                      "%d instruction(s) AltiVec que le Xenon n'a pas : %s. Son unité vectorielle n'a pas de "
                      "multiplication entière (vec_mladd, vec_msum, vec_mule, vec_mulo, vec_madds, vec_mradds) ni "
                      "de somme en travers (vec_sums, vec_sum4s) : voir LISEZMOI.md." % (len(problems), ", ".join(said)))
    if not quiet:
        say("Built: %s" % shown(target), "Compilé : %s" % shown(target))
        print(describe(target.read_bytes()), flush=True)
        if ("save_write" in text or "save_read" in text) and not (out / (name + ".SAV")).exists():
            say("It uses a save: make its blank file once with  python %s save %s" % (shown(Path(__file__)), name),
                "Il utilise une sauvegarde : créez son fichier vierge une fois avec  python %s sauvegarde %s"
                % (shown(Path(__file__)), name))
    return target


def hint(message, in_french=False):
    """The usual reasons of a failed link, in plain words (sdk/README.md, section 8)."""
    reasons = []

    def add(english, francais):
        reason = francais if in_french else english
        if reason not in reasons:
            reasons.append(reason)

    for symbol in re.findall(r"undefined symbol: (\S+)", message):
        if symbol in ("memcpy", "memset", "memmove"):
            add("the compiler called %s: see \"No C library\" in the guide" % symbol,
                "le compilateur a appelé %s : voir « Pas de bibliothèque C » dans le guide" % symbol)
        elif re.match(r"^__u?(div|mod)di3$", symbol):
            add("a division of 64-bit numbers: divide on 32 bits", "une division de nombres de 64 bits : divisez sur 32 bits")
        elif re.match(r"^__(\w+[sdt]f[23]|float\w+|fix\w+|extend\w+|trunc\w+)$", symbol):
            add("floating point: write #define XO_APP_FLOAT 1 before the #include",
                "des nombres à virgule : écrivez #define XO_APP_FLOAT 1 avant le #include")
        else:
            add("%s is used but written nowhere" % symbol, "%s est utilisé mais écrit nulle part" % symbol)
    for key, english, francais in [
            ("too large", "the program does not fit its 4 MiB: take memory with memory_take",
             "le programme ne tient pas dans ses 4 Mio : prenez de la mémoire avec memory_take"),
            ("exactly one XO_APP", "XO_APP(function); must be written once, in one file",
             "XO_APP(fonction); doit être écrit une fois, dans un seul fichier"),
            ("unsupported ABI section", "a global variable went into a small data section",
             "une variable globale est allée dans une petite section de données")]:
        if key in message:
            add(english, francais)
    if not reasons:
        add("see the guide's section 8", "voir la section 8 du guide")
    return "; ".join(reasons)


def describe(data, in_french=None):
    """What a .XOA is, read from its bytes as XenonOS's loader reads it (kernel/app.c)."""
    in_french = FR if in_french is None else in_french
    if len(data) < 52 or data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 2 or struct.unpack(">H", data[18:20])[0] != 20:
        return "Not a XenonOS program (not a 32-bit big-endian PowerPC ELF file)." if not in_french else \
            "Ce n'est pas un programme XenonOS (pas un fichier ELF PowerPC 32 bits gros-boutiste)."
    phoff, = struct.unpack(">I", data[28:32])
    phentsize, phnum = struct.unpack(">HH", data[42:46])
    loads = []
    for i in range(phnum):
        at = phoff + i * phentsize
        if at + 32 > len(data):
            break
        kind, offset, vaddr, _, filesz, memsz = struct.unpack(">6I", data[at:at + 24])
        if kind == 1:
            loads.append((vaddr, offset, filesz, memsz))
    if not loads:
        return "No loadable segment: not a XenonOS program." if not in_french else \
            "Aucun segment à charger : ce n'est pas un programme XenonOS."
    loads.sort()
    first = loads[0]
    if first[2] < 16 or first[1] + 16 > len(data):
        return "No XenonOS header." if not in_french else "Pas d'en-tête XenonOS."
    magic, version, _, tasks = struct.unpack(">4I", data[first[1]:first[1] + 16])
    if magic not in AREA:
        return "No XenonOS header (XOAU or XOAP)." if not in_french else "Pas d'en-tête XenonOS (XOAU ou XOAP)."
    base, end = AREA[magic]
    used = max(v + m for v, _, _, m in loads) - base
    since = next(release for least, release in SINCE if version >= least)
    if in_french:
        lines = ["  %s octets ; %s" % (format(len(data), ",").replace(",", " "),
                                       "sans droits (protégé)" if magic == USER_MAGIC else
                                       "À TOUS LES DROITS : le noyau demandera une confirmation"),
                 "  services version %d : XenonOS %s ou plus récent" % (version, since),
                 "  mémoire : %d Kio sur %d Kio (la pile de 64 Kio en plus)" % ((used + 1023) // 1024, (end - base) // 1024)]
        if tasks:
            lines.append("  tâches demandées : %d" % tasks)
    else:
        lines = ["  %s bytes; %s" % (format(len(data), ","), "without rights (protected)" if magic == USER_MAGIC else
                                     "WITH ALL RIGHTS: the kernel will ask for a confirmation"),
                 "  services version %d: XenonOS %s or later" % (version, since),
                 "  memory: %d KiB of %d KiB (the 64 KiB stack besides)" % ((used + 1023) // 1024, (end - base) // 1024)]
        if tasks:
            lines.append("  tasks asked for: %d" % tasks)
    return "\n".join(lines)


# ---------------------------------------------------------------- the commands

def command_build(args):
    zig = find_zig(args.zig)
    for folder in args.folders:
        compile_program(folder, args.out, zig)
    return 0


def command_new(args):
    name = args.name.upper()
    if not NAME.match(name):
        raise Refused("A program's name: 1 to 8 letters, digits, - or _ (the key's files keep short names).",
                      "Le nom d'un programme : 1 à 8 lettres, chiffres, - ou _ (la clé garde des noms courts).")
    template = HERE / "modele" / "main.c"
    if not template.is_file():
        raise Refused("The template modele/main.c is missing beside xoa.py.", "Le modèle modele/main.c manque à côté de xoa.py.")
    folder = Path(args.into) / name.lower()
    if folder.exists():
        raise Refused("%s already exists: nothing was changed." % shown(folder),
                      "%s existe déjà : rien n'a été changé." % shown(folder))
    folder.mkdir(parents=True)
    text = template.read_text(encoding="utf-8").replace("MODELE", name)
    (folder / "main.c").write_text(text, encoding="utf-8", newline="\n")
    say("New program: %s\n  build it:  python %s build %s\n  then copy build/%s.XOA to the USB key's folder APP (or its root)."
        % (shown(folder / "main.c"), shown(Path(__file__)), shown(folder), name),
        "Nouveau programme : %s\n  compilez-le :  python %s compiler %s\n  puis copiez build/%s.XOA dans le dossier APP de la clé USB (ou à sa racine)."
        % (shown(folder / "main.c"), shown(Path(__file__)), shown(folder), name))
    return 0


def command_save(args):
    name = args.name.upper()
    if name.endswith(".SAV"):
        name = name[:-4]
    if not NAME.match(name):
        raise Refused("A program's name: 1 to 8 letters, digits, - or _.", "Le nom d'un programme : 1 à 8 lettres, chiffres, - ou _.")
    if name in ("WIFI", "REGLAGES", "CLES", "NAND"):
        raise Refused("%s.SAV is the kernel's own file, never a program's save." % name,
                      "%s.SAV est un fichier du noyau, jamais la sauvegarde d'un programme." % name)
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    target = out / (name + ".SAV")
    if target.exists():
        raise Refused("%s already exists: it was left as it is." % shown(target),
                      "%s existe déjà : il a été laissé tel quel." % shown(target))
    target.write_bytes(bytes(512))
    say("Blank save: %s (512 zero bytes). Copy it ONCE beside %s.XOA on the key: copied again later, it would "
        "erase what the program saved." % (shown(target), name),
        "Sauvegarde vierge : %s (512 octets à zéro). Copiez-la UNE FOIS à côté de %s.XOA sur la clé : recopiée "
        "plus tard, elle effacerait ce que le programme a enregistré." % (shown(target), name))
    return 0


def functions(chart):
    """(address, size, name, file) of each function of a map written by the build, by address."""
    found, place = [], ""
    line_form = re.compile(r"^\s*([0-9a-f]+)\s+[0-9a-f]+\s+([0-9a-f]+)\s+\d+ (\s*)(\S.*)$")
    in_code = False
    for line in Path(chart).read_text(encoding="utf-8", errors="replace").splitlines():
        m = line_form.match(line)
        if not m:
            continue
        indent, what = len(m.group(3)), m.group(4).strip()
        if indent == 0:                             # An output section: code is .text.
            in_code = what == ".text"
        elif indent <= 8:                           # An input section: a file and its part.
            place = what.rsplit(":(", 1)[0]
        elif in_code:
            found.append((int(m.group(1), 16), int(m.group(2), 16), what, place))
    return sorted(found)


def command_where(args):
    chart = Path(args.program)
    if chart.suffix.upper() != ".MAP":
        chart = Path(args.out) / (chart.name.upper().rsplit(".XOA", 1)[0] + ".map")
    if not chart.is_file():
        raise Refused("No map %s: build the program again with this kit." % shown(chart),
                      "Pas de carte %s : recompilez le programme avec ce kit." % shown(chart))
    try:
        address = int(args.address.lower().replace("0x", ""), 16)
    except ValueError:
        raise Refused("An address is written in hexadecimal, as the screen shows it: 30400A34.",
                      "Une adresse s'écrit en hexadécimal, comme l'écran la montre : 30400A34.")
    best = None
    for start, _, name, place in functions(chart):
        if start <= address:
            best = (start, name, place)
    if best is None or address - best[0] > 0x100000:
        say("%08X is not in the program's code." % address, "%08X n'est pas dans le code du programme." % address)
        return 1
    start, name, place = best
    say("%08X is in %s (%s), %d bytes after its start." % (address, name, place, address - start),
        "%08X est dans %s (%s), %d octets après son début." % (address, name, place, address - start))
    say("(At -O2 small functions are often written inside their caller: run is usually inside xo_user_start.)",
        "(En -O2 les petites fonctions sont souvent recopiées dans celle qui les appelle : run est en général "
        "dans xo_user_start.)")
    return 0


def command_info(args):
    for path in args.files:
        print(path, flush=True)
        print(describe(Path(path).read_bytes()), flush=True)
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="xoa.py", description="XenonOS %s: make .XOA programs. Guide: README.md (English), LISEZMOI.md (French)."
        % SDK_VERSION if not FR else "XenonOS %s : faire des programmes .XOA. Guide : LISEZMOI.md (français), "
        "README.md (anglais)." % SDK_VERSION)
    sub = parser.add_subparsers(dest="command")
    p = sub.add_parser("zig", help="get Zig 0.14.1 into the kit's zig/ folder (once)" if not FR else
                       "récupérer Zig 0.14.1 dans le dossier zig/ du kit (une fois)")
    p.add_argument("--archive", help="an archive already downloaded" if not FR else "une archive déjà téléchargée")
    p.set_defaults(run=get_zig)
    p = sub.add_parser("new", aliases=["nouveau"], help="a new program from the template" if not FR else
                       "un nouveau programme à partir du modèle")
    p.add_argument("name")
    p.add_argument("--into", default=".", help="where to make its folder" if not FR else "où créer son dossier")
    p.set_defaults(run=command_new)
    p = sub.add_parser("build", aliases=["compiler"], help="FOLDER -> build/NAME.XOA" if not FR else
                       "DOSSIER -> build/NOM.XOA")
    p.add_argument("folders", nargs="+", metavar="FOLDER")
    p.add_argument("--out", default="build", help="where the .XOA goes" if not FR else "où va le .XOA")
    p.add_argument("--zig", help="Zig's path" if not FR else "le chemin de Zig")
    p.set_defaults(run=command_build)
    p = sub.add_parser("save", aliases=["sauvegarde"], help="a blank save file NAME.SAV" if not FR else
                       "un fichier de sauvegarde vierge NOM.SAV")
    p.add_argument("name")
    p.add_argument("--out", default="build")
    p.set_defaults(run=command_save)
    p = sub.add_parser("info", aliases=["infos"], help="what a .XOA is" if not FR else "ce qu'est un .XOA")
    p.add_argument("files", nargs="+", metavar="FILE")
    p.set_defaults(run=command_info)
    p = sub.add_parser("where", aliases=["adresse"], help="the function at an address of a fault screen" if not FR
                       else "la fonction à une adresse de l'écran de faute")
    p.add_argument("program", help="NAME, NAME.XOA or a .map file" if not FR else "NOM, NOM.XOA ou un fichier .map")
    p.add_argument("address")
    p.add_argument("--out", default="build")
    p.set_defaults(run=command_where)
    args = parser.parse_args(argv)
    # Accents survive a pipe or a file too (the console itself already takes them).
    for stream in (sys.stdout, sys.stderr):
        if __name__ == "__main__" and hasattr(stream, "reconfigure") and not stream.isatty():
            stream.reconfigure(encoding="utf-8")
    if not getattr(args, "run", None):
        parser.print_help()
        return 1
    try:
        return args.run(args)
    except Refused as reason:
        print(str(reason), file=sys.stderr, flush=True)
        return 1


if __name__ == "__main__":
    sys.exit(main())
