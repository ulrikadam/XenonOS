"""The XenonOS SDK's tools for a program's files (V1.37.0), with Python's own library only:

    python xoa.py image picture.png [--width W] [--height H] [--out FOLDER]   ->  PICTURE.BMP, for xo_image_load
    python xoa.py icon FOLDER picture.png [--label "My game"]                  ->  FOLDER/icone.c, its pictogram
    python xoa.py sound sound.wav [--rate 48000] [--mono] [--out FOLDER]      ->  SOUND.WAV, for xo_sound_load

PNG pictures (8 or 16 bits a channel, grey, colour, palette, with or without transparency, not interlaced) and
BMP pictures (24 or 32 bits) are read; WAV sounds in integers of 8, 16, 24 or 32 bits or in 32-bit floats.
"""
import math
import struct
import zlib
from pathlib import Path


class Unreadable(Exception):
    pass


# ---------------------------------------------------------------- pictures

def read_png(data):
    """(width, height, [rows of (r, g, b, a)])."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise Unreadable("not a PNG file")
    at, idat, palette, alpha = 8, b"", None, None
    width = height = depth = kind = 0
    while at + 8 <= len(data):
        size, name = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + size]
        at += 12 + size
        if name == b"IHDR":
            width, height, depth, kind, _, _, interlace = struct.unpack(">IIBBBBB", body)
            if interlace:
                raise Unreadable("interlaced PNG: save it again without interlacing")
        elif name == b"PLTE":
            palette = [tuple(body[i:i + 3]) for i in range(0, len(body) - 2, 3)]
        elif name == b"tRNS":
            alpha = body
        elif name == b"IDAT":
            idat += body
        elif name == b"IEND":
            break
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(kind)
    allowed = {0: (1, 2, 4, 8, 16), 3: (1, 2, 4, 8)}.get(kind, (8, 16))
    if not channels or depth not in allowed:
        raise Unreadable("PNG of a kind not read (colour type %d, %d bits)" % (kind, depth))
    raw = zlib.decompress(idat)
    bits = channels * depth
    stride, step = (width * bits + 7) // 8, max(1, bits // 8)
    rows, previous, at = [], bytearray(stride), 0
    for _ in range(height):
        kind_filter, line = raw[at], bytearray(raw[at + 1:at + 1 + stride])
        at += 1 + stride
        for i in range(stride):                 # The five filters of PNG.
            left = line[i - step] if i >= step else 0
            up, corner = previous[i], previous[i - step] if i >= step else 0
            if kind_filter == 1:
                line[i] = (line[i] + left) & 255
            elif kind_filter == 2:
                line[i] = (line[i] + up) & 255
            elif kind_filter == 3:
                line[i] = (line[i] + (left + up) // 2) & 255
            elif kind_filter == 4:
                p = left + up - corner
                pa, pb, pc = abs(p - left), abs(p - up), abs(p - corner)
                line[i] = (line[i] + (left if pa <= pb and pa <= pc else up if pb <= pc else corner)) & 255
        previous = line
        samples = []
        if depth < 8:
            for i in range(width):
                byte = line[(i * depth) // 8]
                samples.append((byte >> (8 - depth - (i * depth) % 8)) & ((1 << depth) - 1))
        elif depth == 8:
            samples = list(line)
        else:
            samples = [line[i] for i in range(0, len(line), 2)]          # The high byte of each.
        row = []
        for x in range(width):
            if kind == 3:
                index = samples[x]
                r, g, b = palette[index] if palette and index < len(palette) else (0, 0, 0)
                a = alpha[index] if alpha and index < len(alpha) else 255
            elif kind in (0, 4):
                v = samples[x * channels]
                if depth < 8:
                    v = v * 255 // ((1 << depth) - 1)
                r = g = b = v
                a = samples[x * channels + 1] if kind == 4 else 255
            else:
                r, g, b = samples[x * channels:x * channels + 3]
                a = samples[x * channels + 3] if kind == 6 else 255
            row.append((r, g, b, a))
        rows.append(row)
    return width, height, rows


def read_bmp(data):
    if data[:2] != b"BM":
        raise Unreadable("not a BMP file")
    start, = struct.unpack("<I", data[10:14])
    width, height, _, bits, packed = struct.unpack("<iiHHI", data[18:34])
    if bits not in (24, 32) or packed not in (0, 3):
        raise Unreadable("BMP of a kind not read (%d bits)" % bits)
    stride, rows = ((abs(width) * bits + 31) // 32) * 4, []
    for y in range(abs(height)):
        at = start + (abs(height) - 1 - y if height > 0 else y) * stride
        row = []
        for x in range(abs(width)):
            b, g, r = data[at + x * bits // 8:at + x * bits // 8 + 3]
            row.append((r, g, b, data[at + x * 4 + 3] if bits == 32 else 255))
        rows.append(row)
    return abs(width), abs(height), rows


def read_picture(path):
    data = Path(path).read_bytes()
    if data[:2] == b"BM":
        return read_bmp(data)
    return read_png(data)


def resized(width, height, rows, new_width, new_height):
    """Each new point the average of the old ones it covers (or the nearest, when enlarged)."""
    out = []
    for y in range(new_height):
        y0, y1 = y * height // new_height, max(y * height // new_height + 1, (y + 1) * height // new_height)
        row = []
        for x in range(new_width):
            x0, x1 = x * width // new_width, max(x * width // new_width + 1, (x + 1) * width // new_width)
            points = [rows[j][i] for j in range(y0, y1) for i in range(x0, x1)]
            n = len(points)
            row.append(tuple(sum(p[k] for p in points) // n for k in range(4)))
        out.append(row)
    return out


def write_bmp(path, width, height, rows, transparent=None):
    """A 24-bit BMP, top row last as BMP keeps them; points mostly transparent become `transparent`."""
    stride = (width * 3 + 3) // 4 * 4
    body = bytearray()
    for row in reversed(rows):
        line = bytearray()
        for r, g, b, a in row:
            if transparent is not None and a < 128:
                r, g, b = (transparent >> 16) & 255, (transparent >> 8) & 255, transparent & 255
            line += bytes((b, g, r))
        body += line + bytes(stride - len(line))
    header = struct.pack("<2sIHHI", b"BM", 54 + len(body), 0, 0, 54)
    info = struct.pack("<IiiHHIIiiII", 40, width, height, 1, 24, 0, len(body), 2835, 2835, 0, 0)
    Path(path).write_bytes(header + info + bytes(body))


def make_image(source, out_folder, width=None, height=None, transparent=0xFF00FF):
    w, h, rows = read_picture(source)
    if width or height:
        nw = width or max(1, w * height // h)
        nh = height or max(1, h * width // w)
        rows, w, h = resized(w, h, rows, nw, nh), nw, nh
    has_alpha = any(p[3] < 255 for row in rows for p in row)
    target = Path(out_folder) / (Path(source).stem.upper()[:8] + ".BMP")
    target.parent.mkdir(parents=True, exist_ok=True)
    write_bmp(target, w, h, rows, transparent if has_alpha else None)
    return target, w, h, has_alpha


def make_icon(folder, source, label):
    """FOLDER/icone.c: the pictogram (96 and 40 points, 16 levels) and the name of the menu's card."""
    w, h, rows = read_picture(source)
    has_alpha = any(p[3] < 255 for row in rows for p in row)
    side = max(w, h)                            # Square: the picture centred in it.
    square = [[(0, 0, 0, 0) for _ in range(side)] for _ in range(side)]
    for y in range(h):
        for x in range(w):
            square[y + (side - h) // 2][x + (side - w) // 2] = rows[y][x] if has_alpha else rows[y][x][:3] + (255,)
    name = label.encode("latin-1", "replace")[:23]
    data = bytearray(b"XOIC" + bytes((1, 96, 40, 0)) + name + bytes(24 - len(name)))
    for size in (96, 40):
        small = resized(side, side, square, size, size)
        levels = []
        for row in small:
            for r, g, b, a in row:
                light = (r * 299 + g * 587 + b * 114) // 1000
                # With transparency: what is not transparent is drawn. Without: the light parts are.
                level = a if has_alpha else light
                levels.append(min(15, level * 16 // 256))
        for i in range(0, len(levels), 2):
            data.append(levels[i] << 4 | levels[i + 1])
    lines = []
    for i in range(0, len(data), 24):
        lines.append('        ".byte %s\\n"' % ",".join(str(b) for b in data[i:i + 24]))
    text = ("/* %s's pictogram and the name it gives itself, for the menu's section Programmes: made by\n"
            " * \"python xoa.py icon\" from %s. A section of the program's file that is never loaded: the kernel\n"
            " * reads it from the key. */\n#if defined(__ELF__)\n__asm__(\".pushsection .xo_icone,\\\"\\\",@progbits\\n\"\n"
            % (Path(folder).name.upper(), Path(source).name) + "\n".join(lines) + '\n        ".popsection\\n");\n#endif\n'
            "typedef int xo_icone_du_programme;           /* A file is never empty for the C language. */\n")
    target = Path(folder) / "icone.c"
    target.write_text(text, encoding="utf-8", newline="\n")
    return target


# ---------------------------------------------------------------- sounds

def read_wav(path):
    """(rate, channels, [frames as lists of floats from -1 to 1])."""
    data = Path(path).read_bytes()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise Unreadable("not a WAV file")
    at, kind, channels, rate, bits, body = 12, 0, 0, 0, 0, None
    while at + 8 <= len(data):
        name, size = data[at:at + 4], struct.unpack("<I", data[at + 4:at + 8])[0]
        chunk = data[at + 8:at + 8 + size]
        if name == b"fmt ":
            kind, channels, rate = struct.unpack("<HHI", chunk[:8])
            bits = struct.unpack("<H", chunk[14:16])[0]
            if kind == 0xFFFE and len(chunk) >= 26:             # WAVE_FORMAT_EXTENSIBLE: its true kind.
                kind = struct.unpack("<H", chunk[24:26])[0]
        elif name == b"data":
            body = chunk
        at += 8 + size + (size & 1)
    if body is None or kind not in (1, 3) or channels not in (1, 2) or bits not in (8, 16, 24, 32):
        raise Unreadable("WAV of a kind not read (format %d, %d bits, %d channels)" % (kind, bits, channels))
    width = bits // 8
    count = len(body) // (width * channels)
    samples = []
    for i in range(count * channels):
        piece = body[i * width:(i + 1) * width]
        if kind == 3 and bits == 32:
            v = struct.unpack("<f", piece)[0]
        elif bits == 8:
            v = (piece[0] - 128) / 128.0
        else:
            v = int.from_bytes(piece, "little", signed=True) / float(1 << (bits - 1))
        samples.append(max(-1.0, min(1.0, v)))
    frames = [samples[i * channels:(i + 1) * channels] for i in range(count)]
    return rate, channels, frames


def make_sound(source, out_folder, rate=None, mono=False):
    """A 16-bit PCM WAV (what xo_sound_load reads), at `rate` (4000 to 192000), mono if asked."""
    old_rate, channels, frames = read_wav(source)
    if mono and channels == 2:
        frames, channels = [[(f[0] + f[1]) / 2] for f in frames], 1
    rate = rate or old_rate
    if not 4000 <= rate <= 192000:
        raise Unreadable("rate %d: the console takes 4000 to 192000" % rate)
    if rate != old_rate and frames:             # Linear resampling.
        count = int(len(frames) * rate / old_rate)
        out = []
        for i in range(count):
            t = i * old_rate / rate
            a = int(t)
            b = min(a + 1, len(frames) - 1)
            f = t - a
            out.append([frames[a][c] * (1 - f) + frames[b][c] * f for c in range(channels)])
        frames = out
    pcm = bytearray()
    for frame in frames:
        for v in frame:
            pcm += struct.pack("<h", int(round(max(-1.0, min(1.0, v)) * 32767)))
    target = Path(out_folder) / (Path(source).stem.upper()[:8] + ".WAV")
    target.parent.mkdir(parents=True, exist_ok=True)
    header = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(pcm), b"WAVE", b"fmt ", 16, 1, channels, rate,
                         rate * channels * 2, channels * 2, 16, b"data", len(pcm))
    target.write_bytes(header + bytes(pcm))
    return target, rate, channels, len(frames)


# ---------------------------------------------------------------- the line of an address (DWARF 4)

def _uleb(data, at):
    value = shift = 0
    while True:
        byte = data[at]
        at += 1
        value |= (byte & 0x7f) << shift
        shift += 7
        if not byte & 0x80:
            return value, at


def _sleb(data, at):
    value = shift = 0
    while True:
        byte = data[at]
        at += 1
        value |= (byte & 0x7f) << shift
        shift += 7
        if not byte & 0x80:
            if byte & 0x40:
                value -= 1 << shift
            return value, at


def elf_section(data, wanted):
    """A section of a 32-bit big-endian ELF file (the console's programs), by name; None when absent."""
    shoff, = struct.unpack(">I", data[32:36])
    size, count, names = struct.unpack(">HHH", data[46:52])
    def header(i):
        return struct.unpack(">10I", data[shoff + i * size:shoff + i * size + 40])
    names_offset = header(names)[4]
    for i in range(count):
        h = header(i)
        name = data[names_offset + h[0]:data.index(b"\0", names_offset + h[0])].decode()
        if name == wanted:
            return data[h[4]:h[4] + h[5]]
    return None


def pe_section(data, wanted):
    """A section of a Windows library (PE), by name (long names: in the symbols' string table); None."""
    pe, = struct.unpack("<I", data[60:64])
    count, = struct.unpack("<H", data[pe + 6:pe + 8])
    symbols, symbol_count = struct.unpack("<II", data[pe + 12:pe + 20])
    optional, = struct.unpack("<H", data[pe + 20:pe + 22])
    table = pe + 24 + optional
    strings = symbols + symbol_count * 18
    for i in range(count):
        h = data[table + 40 * i:table + 40 * (i + 1)]
        name = h[:8].rstrip(b"\0").decode("latin-1")
        if name.startswith("/") and symbols:
            offset = int(name[1:])
            name = data[strings + offset:data.index(b"\0", strings + offset)].decode("latin-1")
        if name == wanted:
            size, = struct.unpack("<I", h[8:12])
            raw_size, raw_at = struct.unpack("<II", h[16:24])
            return data[raw_at:raw_at + min(size or raw_size, raw_size)]
    return None


def pe_base(data):
    """Where a Windows library (64 bits) asks to be loaded: its addresses in the line table start there."""
    pe, = struct.unpack("<I", data[60:64])
    return struct.unpack("<Q", data[pe + 24 + 24:pe + 24 + 32])[0]


def line_of(path, address):
    """(file, line) of the instruction at `address`, from the .debug_line (DWARF 4) of a console's program (ELF,
    big end first) or of the simulator's library (PE, little end first)."""
    data = Path(path).read_bytes()
    big = data[:4] == b"\x7fELF"
    lines = elf_section(data, ".debug_line") if big else pe_section(data, ".debug_line")
    if not lines:
        return None
    e = ">" if big else "<"
    at, best = 0, None
    while at + 4 <= len(lines):
        length, = struct.unpack(e + "I", lines[at:at + 4])
        unit_end, at = at + 4 + length, at + 4
        version, = struct.unpack(e + "H", lines[at:at + 2])
        if version != 4:
            at = unit_end
            continue
        header_length, = struct.unpack(e + "I", lines[at + 2:at + 6])
        program = at + 6 + header_length
        at += 6
        min_length, _, _, line_base, line_range, opcode_base = struct.unpack("BBBbBB", lines[at:at + 6])
        at += 6 + opcode_base - 1                   # Past the standard opcodes' lengths.
        directories = [""]
        while lines[at]:
            end = lines.index(b"\0", at)
            directories.append(lines[at:end].decode("utf-8", "replace"))
            at = end + 1
        at += 1
        files = [None]
        while lines[at]:
            end = lines.index(b"\0", at)
            name = lines[at:end].decode("utf-8", "replace")
            directory, at = _uleb(lines, end + 1)
            _, at = _uleb(lines, at)
            _, at = _uleb(lines, at)
            files.append(name if not directories[directory] or name.startswith("/") or ":" in name
                         else directories[directory] + "/" + name)
        at = program
        reg_address, reg_file, reg_line, previous = 0, 1, 1, None

        def row():
            nonlocal best, previous
            if previous and previous[0] <= address < reg_address:
                best = (files[previous[1]] if previous[1] < len(files) else None, previous[2])
            previous = (reg_address, reg_file, reg_line)

        while at < unit_end:
            op = lines[at]
            at += 1
            if op >= opcode_base:                   # Special: the address and the line move, a row.
                adjusted = op - opcode_base
                reg_address += (adjusted // line_range) * min_length
                reg_line += line_base + adjusted % line_range
                row()
            elif op == 0:                           # Extended.
                size, at = _uleb(lines, at)
                sub = lines[at]
                if sub == 1:                        # The end of a sequence.
                    row()
                    previous = None
                    reg_address, reg_file, reg_line = 0, 1, 1
                elif sub == 2:
                    reg_address = int.from_bytes(lines[at + 1:at + size], "big" if big else "little")
                at += size
            elif op == 1:
                row()
            elif op == 2:
                step, at = _uleb(lines, at)
                reg_address += step * min_length
            elif op == 3:
                step, at = _sleb(lines, at)
                reg_line += step
            elif op == 4:
                reg_file, at = _uleb(lines, at)
            elif op == 5:
                _, at = _uleb(lines, at)
            elif op == 8:
                reg_address += ((255 - opcode_base) // line_range) * min_length
            elif op == 9:
                step, = struct.unpack(e + "H", lines[at:at + 2])
                reg_address += step
                at += 2
            elif op == 12:
                _, at = _uleb(lines, at)
        at = unit_end
    return best
