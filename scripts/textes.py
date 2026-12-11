"""V1.51.0: the French texts the interface draws, as the kernel's sources write them (docs/LANGUES.md).

    python scripts/textes.py                 the texts, one a line (Latin-1 shown as UTF-8)
    python scripts/textes.py langues/EN.TXT  those the file does not have, then the file's lines no text asks for

A text is a string of the kernel's C files with a small letter in it (the text screen's are in capitals), outside
the journal (xo_netlog_line), the text screen (xo_console_puts, hint, title) and the names of files. Pieces glued
to a number ("554" + " jeux") are not whole texts: the file gives them as "# jeux"; this list says them as they are
written, the file's lines say them as they are drawn."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SKIP_FILES = {"lang.c", "french.c", "ui_assets.c", "logo_data.c", "xe_ucode.c", "chip_check.c"}
NOT_DRAWN = re.compile(r"\b(xo_netlog_line|xo_console_puts|hint|title|xo_console_puts_color|log_line|netlog|put_hex|"
                       r"file_in|xo_app_folder_in|name_is|ends_with|same_any_case|at_text|find|xo_save_read|"
                       r"xo_save_write|xo_disk_key_replace|games_xml|XO_APP|__attribute__|__asm__|asm)\s*\(")
LITERAL = re.compile(r'"((?:[^"\\\n]|\\.)*)"')


def unescape(s):
    out, i = bytearray(), 0
    while i < len(s):
        c = s[i]
        if c != "\\":
            out += c.encode("latin-1", "replace")
            i += 1
            continue
        n = s[i + 1]
        if n == "x":
            m = re.match(r"[0-9a-fA-F]{1,2}", s[i + 2:])
            out.append(int(m.group(0), 16))
            i += 2 + len(m.group(0))
        elif n in "01234567":
            m = re.match(r"[0-7]{1,3}", s[i + 1:])
            out.append(int(m.group(0), 8))
            i += 1 + len(m.group(0))
        else:
            out += {"n": b"\n", "t": b"\t", "r": b"\r", "0": b"\0"}.get(n, n.encode("latin-1"))
            i += 2
    return out.decode("latin-1")


def statements(src):
    """The source cut at its ";", "{" and "}" outside its strings and characters."""
    out, start, i, quote = [], 0, 0, None
    while i < len(src):
        c = src[i]
        if quote:
            if c == "\\":
                i += 1
            elif c == quote:
                quote = None
        elif c in "\"'":
            quote = c
        elif c in ";{}":
            out.append(src[start:i])
            start = i + 1
        i += 1
    out.append(src[start:])
    return out


def texts():
    found = {}
    for path in sorted((ROOT / "kernel").glob("*.c")):
        if path.name in SKIP_FILES:
            continue
        src = re.sub(r"/\*.*?\*/|//[^\n]*", lambda m: " " * len(m.group(0)), path.read_text(encoding="utf-8"), flags=re.S)
        src = re.sub(r"^\s*#.*$", "", src, flags=re.M)
        # Strings glued together ("D\xe9" "e") are one.
        src = re.sub(r'"\s+"', "", src)
        for statement in statements(src):
            if NOT_DRAWN.search(statement):
                continue
            for raw in LITERAL.findall(statement):
                text = unescape(raw)
                if not re.search(r"[a-z\xe0-\xff]", text) or "\n" in text or "%" in text:
                    continue
                if " " not in text and re.search(r"[./\\_]", text):      # A file, a path, a name.
                    continue
                if re.fullmatch(r"[a-z0-9_]+", text) and len(text) > 1 and text not in ("jeu", "jeux"):
                    continue                                              # An identifier, a field of a file.
                found.setdefault(text, path.name)
    return found


def file_lines(path):
    keys = {}
    for line in Path(path).read_bytes().decode("latin-1").splitlines():
        if not line or line.startswith(";") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        keys[key] = value
    return keys


if __name__ == "__main__":
    found = texts()
    out = sys.stdout
    if len(sys.argv) == 1:
        for text in sorted(found):
            out.write("%s\t%s\n" % (found[text], text))
        out.write("%d textes\n" % len(found))
    else:
        keys = file_lines(sys.argv[1])
        missing = [t for t in sorted(found) if t not in keys and re.sub(r"\d+", "#", t) not in keys and t.strip() == t]
        for text in missing:
            out.write("manque\t%s\t%s\n" % (found[text], text))
        out.write("%d textes, %d dans le fichier, %d manquent\n" % (len(found), len(found) - len(missing), len(missing)))
