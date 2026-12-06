"""V1.15.0: the sounds LECTEUR.XOA is tried with (tests/sons/) and the samples of the USB kit
(apps/lecteur/sons/), made once on a PC with ffmpeg and kept: the build and the tests do not need ffmpeg.

Every sound is synthetic, made here: tones and the kit's scale (scripts/make_assets.py), never a
recording. ffmpeg is asked to write nothing of its own (bitexact, no metadata but the tags given).

    python scripts/make_sounds.py [--ffmpeg PATH]
"""
import argparse
import math
import shutil
import struct
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from make_assets import scale_of_notes  # noqa: E402

TESTS = ROOT / "tests/sons"
KIT = ROOT / "apps/lecteur/sons"
TAGS = ["-metadata", "title=Gamme d'essai été", "-metadata", "artist=XenonOS", "-metadata", "album=Essais"]


def tones(rate, seconds, channels):
    """Left 440 Hz, right 660 Hz (the third channel 880 Hz, the others silent), faded in and out."""
    frames = int(rate * seconds)
    fade = rate // 100
    out = bytearray()
    for i in range(frames):
        level = min(1.0, i / fade, (frames - 1 - i) / fade)
        for c in range(channels):
            hz = (440, 660, 880)[c] if c < 3 else 0
            out += struct.pack("<h", int(12000 * level * math.sin(2 * math.pi * hz * i / rate)) if hz else 0)
    return bytes(out)


def steps(rate, seconds):
    """Mono: second k holds a tone of 300 + 50 k Hz, to see where a jump landed."""
    out = bytearray()
    for i in range(int(rate * seconds)):
        k = i // rate
        out += struct.pack("<h", int(10000 * math.sin(2 * math.pi * (300 + 50 * k) * i / rate)))
    return bytes(out)


def cover(path, size=320):
    """V1.16.0: a synthetic album picture: four squares, red, green, blue and yellow."""
    from PIL import Image
    image = Image.new("RGB", (size, size))
    half = size // 2
    for (x, y), colour in (((0, 0), (220, 40, 40)), ((half, 0), (40, 200, 60)), ((0, half), (40, 60, 220)),
                           ((half, half), (230, 210, 40))):
        image.paste(colour, (x, y, x + half, y + half))
    image.save(path)


def write_wav(path, rate, channels, pcm):
    with wave.open(str(path), "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(pcm)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--ffmpeg", default=shutil.which("ffmpeg"))
    args = parser.parse_args()
    if not args.ffmpeg:
        sys.exit("ffmpeg is needed to make these sounds (they are kept: the tests do not need it)")
    TESTS.mkdir(parents=True, exist_ok=True)
    KIT.mkdir(parents=True, exist_ok=True)

    def ffmpeg(source, target, *options):
        subprocess.run([args.ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-i", str(source),
                        "-map_metadata", "-1", "-fflags", "+bitexact", "-flags:a", "+bitexact", *options, str(target)],
                       check=True)

    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        stereo, six, long = work / "stereo.wav", work / "six.wav", work / "long.wav"
        write_wav(stereo, 44100, 2, tones(44100, 2.0, 2))
        write_wav(six, 48000, 6, tones(48000, 1.0, 6))
        write_wav(long, 22050, 1, steps(22050, 12))
        ffmpeg(stereo, TESTS / "ESSAI.FLAC", "-c:a", "flac", *TAGS)
        ffmpeg(stereo, TESTS / "ESSAI.MP3", "-c:a", "libmp3lame", "-b:a", "128k", "-write_xing", "0",
               "-id3v2_version", "3", *TAGS)
        ffmpeg(stereo, TESTS / "ESSAI-VBR.MP3", "-c:a", "libmp3lame", "-q:a", "4", "-id3v2_version", "4", *TAGS)
        ffmpeg(stereo, TESTS / "ESSAI.MP2", "-c:a", "mp2", "-b:a", "192k", "-f", "mp2")
        ffmpeg(stereo, TESTS / "ESSAI.OGG", "-c:a", "libvorbis", "-q:a", "3", *TAGS)
        ffmpeg(six, TESTS / "ESSAI6.FLAC", "-c:a", "flac")
        ffmpeg(long, TESTS / "LONG.MP3", "-c:a", "libmp3lame", "-b:a", "32k", "-write_xing", "0")
        ffmpeg(long, TESTS / "LONG.OGG", "-c:a", "libvorbis", "-q:a", "0")
        ffmpeg(long, TESTS / "LONG.FLAC", "-c:a", "flac")
        # V1.16.0: AAC in an MP4 box and as ADTS frames; pictures in an MP3, a FLAC and an M4A.
        jpeg, png = work / "pochette.jpg", work / "pochette.png"
        cover(jpeg)
        cover(png)

        def with_picture(source, picture, target, *options):
            subprocess.run([args.ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-i", str(source), "-i", str(picture),
                            "-map", "0:a", "-map", "1:v", "-map_metadata", "-1", "-fflags", "+bitexact", "-flags:a",
                            "+bitexact", "-c:v", "copy", "-disposition:v", "attached_pic", *options, str(target)],
                           check=True)
        with_picture(stereo, jpeg, TESTS / "ESSAI.M4A", "-c:a", "aac", "-b:a", "160k", *TAGS)
        ffmpeg(stereo, TESTS / "ESSAI.AAC", "-c:a", "aac", "-b:a", "128k", "-f", "adts")
        ffmpeg(long, TESTS / "LONG.M4A", "-c:a", "aac", "-b:a", "48k")
        with_picture(stereo, jpeg, TESTS / "POCHETTE.MP3", "-c:a", "libmp3lame", "-b:a", "96k", "-id3v2_version", "3", *TAGS)
        with_picture(stereo, png, TESTS / "POCHETTE.FLAC", "-c:a", "flac", *TAGS)
        scale = work / "gamme.wav"
        scale.write_bytes(scale_of_notes(44100, 2))
        kit_tags = ["-metadata", "title=Gamme", "-metadata", "artist=XenonOS"]
        ffmpeg(scale, KIT / "GAMME.MP3", "-c:a", "libmp3lame", "-b:a", "128k", "-id3v2_version", "3", *kit_tags)
        ffmpeg(scale, KIT / "GAMME.FLAC", "-c:a", "flac", *kit_tags)
        ffmpeg(scale, KIT / "GAMME.OGG", "-c:a", "libvorbis", "-q:a", "4", *kit_tags)
        ffmpeg(scale, KIT / "GAMME.M4A", "-c:a", "aac", "-b:a", "128k", *kit_tags)
    for folder in (TESTS, KIT):
        for path in sorted(folder.iterdir()):
            print(f"{path.relative_to(ROOT)}: {path.stat().st_size} bytes")


if __name__ == "__main__":
    main()
