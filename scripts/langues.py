"""V1.51.0: checks the interface's language files against the English one (docs/LANGUES.md).

    python scripts/langues.py                   every langues/*.TXT
    python scripts/langues.py langues/ES.TXT    that one

A file is right when it is Latin-1 (the letters of XenonOS's fonts), has no CR and no UTF-8 mark, names itself
(@nom=), gives exactly the French texts EN.TXT gives, each translated (not empty), with as many "#" and "*" as its
French text, on 111 signs at most, with printable letters only. Exit code 1 when one is not."""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FOLDER = ROOT / "langues"


def lines(path):
    """{French text: translation}, its name, and its problems so far."""
    problems, pairs, name = [], {}, None
    raw = Path(path).read_bytes()
    if b"\r" in raw:
        problems.append("des fins de ligne CR (il faut LF seul)")
    if raw.startswith(b"\xef\xbb\xbf") or b"\xc3\xa9" in raw or b"\xc3\xa8" in raw or b"\xc3\xa0" in raw:
        problems.append("ecrit en UTF-8 (il faut Latin-1)")
    for number, line in enumerate(raw.decode("latin-1").split("\n"), 1):
        if not line or line.startswith(";"):
            continue
        if "=" not in line:
            problems.append("ligne %d sans '='" % number)
            continue
        key, value = line.split("=", 1)
        if key == "@nom":
            name = value
            continue
        if key in pairs:
            problems.append("ligne %d : texte donne deux fois : %r" % (number, key))
        pairs[key] = value
        if not value:
            problems.append("ligne %d : traduction vide : %r" % (number, key))
        if key.count("#") != value.count("#") or key.count("*") != value.count("*"):
            problems.append("ligne %d : pas autant de # ou de * : %r" % (number, line))
        if len(value) > 111:
            problems.append("ligne %d : %d signes (111 au plus) : %r" % (number, len(value), value))
        bad = [c for c in value if not (32 <= ord(c) < 127 or 160 <= ord(c) < 256)]
        if bad:
            problems.append("ligne %d : signes hors des polices : %r" % (number, "".join(bad)))
    if not name:
        problems.append("pas de ligne @nom=")
    elif not raw.startswith(b"@nom="):
        problems.append("la ligne @nom= doit etre la premiere (le noyau ne lit que le debut du fichier)")
    return pairs, name, problems


def check(path, english):
    pairs, name, problems = lines(path)
    for key in english:
        if key not in pairs:
            problems.append("manque : %r" % key)
    for key in pairs:
        if key not in english:
            problems.append("en trop (EN.TXT ne l'a pas) : %r" % key)
    return name, problems


if __name__ == "__main__":
    english, _, trouble = lines(FOLDER / "EN.TXT")
    assert not trouble, trouble
    paths = [Path(p) for p in sys.argv[1:]] or sorted(FOLDER.glob("*.TXT"))
    bad = 0
    for path in paths:
        name, problems = check(path, english)
        print("%-8s %-20s %s" % (path.name, name or "?", "bon" if not problems else "%d problemes" % len(problems)))
        for p in problems[:40]:
            print("    " + p.encode("ascii", "backslashreplace").decode())
        bad += bool(problems)
    sys.exit(1 if bad else 0)
