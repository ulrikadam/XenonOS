"""V1.19.0: the sample videos of VIDEO.XOA's tests (tests/videos/) and the one of the USB kit
(apps/video/videos/DEMO.MP4), made once with an ordinary FFmpeg on the PC (`ffmpeg` on the PATH, or
--ffmpeg PATH): FFmpeg's own moving test pattern (testsrc2) and tones (sine), nobody's work. One
file per kind the player reads, small and short; a few it must refuse.

    python scripts/make_video_samples.py
"""
import argparse
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "tests/videos"

PATTERN = "testsrc2=size={size}:rate={rate}:duration={seconds}"
TONE = "sine=frequency=440:sample_rate={rate}:duration={seconds}"
# 5.1: a different tone on each channel.
SURROUND = ("sine=f=300:r=48000:d={s}[a];sine=f=400:r=48000:d={s}[b];sine=f=500:r=48000:d={s}[c];"
            "sine=f=60:r=48000:d={s}[d];sine=f=600:r=48000:d={s}[e];sine=f=700:r=48000:d={s}[f];"
            "[a][b][c][d][e][f]join=inputs=6:channel_layout=5.1")

# name: (picture, sound, extra output options); sizes, rates and lengths are kept small.
SAMPLES = {
    "h264-aac.mp4": ("320x180", 25, 3, 48000, ["-c:v", "libx264", "-profile:v", "high", "-bf", "2", "-g", "25",
                                                "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "96k"]),
    "h264-aac.mkv": ("320x180", 25, 3, 44100, ["-c:v", "libx264", "-profile:v", "main", "-pix_fmt", "yuv420p",
                                                "-c:a", "aac"]),
    "h264-10bits.mkv": ("320x180", 25, 2, None, ["-c:v", "libx264", "-profile:v", "high10", "-pix_fmt", "yuv420p10le"]),
    "h264-aac.ts": ("320x180", 25, 3, 48000, ["-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", "-f", "mpegts"]),
    "mpeg4-mp3.avi": ("320x240", 25, 3, 44100, ["-c:v", "mpeg4", "-vtag", "XVID", "-q:v", "8", "-bf", "1",
                                                 "-c:a", "libmp3lame", "-b:a", "128k"]),
    "vp8-vorbis.webm": ("320x180", 25, 3, 48000, ["-c:v", "libvpx", "-b:v", "300k", "-c:a", "libvorbis"]),
    "mpeg2-ac3.mpg": ("352x288", 25, 3, "surround", ["-c:v", "mpeg2video", "-q:v", "12", "-c:a", "ac3", "-b:a", "384k",
                                                      "-f", "vob"]),
    # V1.40.0: a DVD's film with its uncompressed sound (LPCM, private stream 1, A0), as the VOB muxer packs it.
    "dvd-lpcm.vob": ("352x288", 25, 2, 48000, ["-c:v", "mpeg2video", "-q:v", "12", "-c:a", "pcm_dvd", "-f", "vob"]),
    "mpeg1-mp2.mpg": ("352x240", 30, 3, 44100, ["-c:v", "mpeg1video", "-q:v", "12", "-c:a", "mp2", "-f", "mpeg"]),
    "mjpeg-pcm.mov": ("320x240", 15, 2, 22050, ["-c:v", "mjpeg", "-q:v", "12", "-pix_fmt", "yuvj422p",
                                                 "-c:a", "pcm_s16le"]),
    "anamorphique.mp4": ("720x576", 25, 2, None, ["-c:v", "libx264", "-pix_fmt", "yuv420p", "-vf", "setsar=64/45"]),
    "sans-son.mp4": ("320x180", 25, 2, None, ["-c:v", "libx264", "-pix_fmt", "yuv420p"]),
    "hd-720.mp4": ("1280x720", 25, 1, 48000, ["-c:v", "libx264", "-preset", "veryfast", "-pix_fmt", "yuv420p",
                                               "-c:a", "aac"]),
    # The index at the start (faststart), as most films: a key taken away after a third still opens it.
    "long.mp4": ("160x90", 10, 100, 22050, ["-c:v", "libx264", "-g", "20", "-crf", "36", "-pix_fmt", "yuv420p",
                                             "-c:a", "aac", "-b:a", "24k", "-movflags", "+faststart"]),
    # What it must refuse: pictures it has no decoder for.
    "vp9.webm": ("320x180", 25, 1, None, ["-c:v", "libvpx-vp9", "-b:v", "200k"]),
    "hevc.mp4": ("320x180", 25, 1, None, ["-c:v", "libx265", "-pix_fmt", "yuv420p", "-x265-params", "log-level=error"]),
}

DEMO = ("854x480", 25, 12, 48000, ["-c:v", "libx264", "-profile:v", "high", "-preset", "slow", "-crf", "26",
                                    "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "128k", "-movflags", "+faststart"])


def make(ffmpeg, target, spec):
    size, rate, seconds, sound, options = spec
    command = [ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi",
               "-i", PATTERN.format(size=size, rate=rate, seconds=seconds)]
    if sound == "surround":
        command += ["-f", "lavfi", "-i", SURROUND.format(s=seconds)]
    elif sound:
        command += ["-f", "lavfi", "-i", TONE.format(rate=sound, seconds=seconds)]
    command += ["-map_metadata", "-1", "-fflags", "+bitexact", "-flags:v", "+bitexact", "-flags:a", "+bitexact"]
    command += options + [str(target)]
    subprocess.run(command, check=True)
    print("%-20s %8d bytes" % (target.name, target.stat().st_size))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--ffmpeg", default="ffmpeg")
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    for name, spec in SAMPLES.items():
        make(args.ffmpeg, OUT / name, spec)
    (ROOT / "apps/video/videos").mkdir(parents=True, exist_ok=True)
    make(args.ffmpeg, ROOT / "apps/video/videos/DEMO.MP4", DEMO)


if __name__ == "__main__":
    main()
