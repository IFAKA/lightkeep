#!/usr/bin/env python3
"""trailer.py OUT.mp4 [--work DIR] [--crf N] - the game's trailer, cut from real play.

Every picture is the game's own: clips are recorded by build/clips (checks/hal_clips.c, LK_DEV) as raw
320x240 frames, captions and cards are drawn by the game's lettering (build/clips card: the logo's block
letters). Each shot is scaled 9x (nearest) then down to 1440x1080 (area: square pixels, even edges) over a
blurred, darkened copy of itself that fills 1920x1080. Cuts sit on the music's beat: the day on Welcome Back
(76 bpm), the night on The Glooms Are Out (56 bpm), the end on Welcome Back's fullest bars (from 75.79 s).
Raw clips are kept in the work dir and reused (delete one to record it again).
"""
import os, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WAV = os.path.join(ROOT, "soundtrack", "wav")  # made by album.sh, git-ignored: a lane uses the main checkout's
if not os.path.isdir(WAV):
    common = subprocess.run(["git", "-C", ROOT, "rev-parse", "--path-format=absolute", "--git-common-dir"],
                            capture_output=True, text=True).stdout.strip()
    WAV = os.path.join(os.path.dirname(common), "soundtrack", "wav")
CLIPS = os.path.join(ROOT, "build", "clips")
W, H, FPS = 1920, 1080, 30
DAY, NIGHT = 60 / 76, 60 / 56          # one beat, seconds
NIGHT_FROM, END_FROM = 15.0, 75.79       # where the night track and the end of the theme are taken from

# name -> (build/clips args after OUT, frames recorded)
SCENES = {
    "vista": ["vista_turn", 240],
    "meadow": ["meadow_walk", 240],
    "title": ["title", 180],
    "reel": ["showreel_flow", 1365, 2],
    "town": ["build_town", 62, 4242],
    "craft": ["craft", 200],
    "fish": ["fish", 210],
    "raft": ["raft", 160],
    "hunt": ["hunter_night", 180],
}
# (scene, start s in the clip, length in beats, beat, caption, line 2, effects: in out dim logo y=N). The showreel flight (seed 2):
# 0-7 dawn to day, 8-16 dusk and rain, 17-20 and 27-29 empty sky (not used), 21-26 aurora, 33-36 far view, 37-44 cave.
SHOTS = [
    ("vista",  0.0, 8, DAY,   "",                           "", "in"),
    ("title",  0.8, 6, DAY,   "",                           "", ""),
    ("meadow", 2.8, 5, DAY,   "A WORLD THAT IS YOURS",      "", ""),
    ("town",   0.0, 8, DAY,   "BUILD ANYTHING",             "", ""),
    ("craft",  1.2, 6, DAY,   "CRAFT TOOLS AND COATS",      "", "y=150"),
    ("fish",   0.6, 8, DAY,   "FISH THE LAKES",             "", ""),
    ("raft",   0.3, 6, DAY,   "SAIL TO NEW LANDS",          "", ""),
    ("reel",  32.8, 5, DAY,   "EXPLORE FAR",                "", ""),
    ("reel",  36.7, 9, DAY,   "DIG DEEP FOR GEMS",          "", "out"),
    ("reel",   8.0, 5, NIGHT, "WHEN NIGHT FALLS",           "", "in"),
    ("reel",  21.0, 6, NIGHT, "STORMS AND NORTHERN LIGHTS", "", ""),
    ("hunt",   0.6, 5, NIGHT, "KEEP THE LIGHT",             "HUNTERS COME AT NIGHT", "out y=14"),
    ("reel",  33.0, 4, DAY,   "30 FPS",                     "ON A RASPBERRY PI PICO 2", "in dim"),
    ("vista",  2.0, 8, DAY,   "LIGHTKEEP",                  "FREE AND OPEN SOURCE", "dim out logo"),
]


def run(cmd, **kw):
    subprocess.run(cmd, check=True, **kw)


def ff(*args):
    run(["ffmpeg", "-loglevel", "error", "-y", *map(str, args)])


def record(work):
    run(["make", "-s", "build/clips"], cwd=ROOT)
    for name, (scene, frames, *rest) in SCENES.items():
        raw = os.path.join(work, name + ".raw")
        if os.path.exists(raw) and os.path.getsize(raw) > 0:
            continue
        r = subprocess.run([CLIPS, scene, raw, str(frames), *map(str, rest)], cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
        print(f"  {name}: {(r.stderr.strip().splitlines() or ['ok'])[-1]}")
        if r.returncode:
            sys.exit(f"build/clips {scene} failed ({r.returncode})")


def card(work, i, a, b, fx):
    raw = os.path.join(work, f"card{i}.raw")
    y = 86 if "logo" in fx else (96 if b else 14)
    for f in fx.split():                                 # "y=N": the caption's top row, where the shot is empty
        if f.startswith("y="): y = int(f[2:])
    run([CLIPS, "card", raw, str(y), a, b], cwd=ROOT, stdout=subprocess.DEVNULL)
    return raw


RAW = ["-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "320x240", "-r", str(FPS)]
PIX = "scale=2880:2160:flags=neighbor,scale=1440:1080:flags=area"


def shot(work, i, s, crf):
    scene, t0, beats, beat, a, b, fx = s
    d = beats * beat
    out = os.path.join(work, f"s{i:02d}.mp4")
    inputs = ["-ss", f"{t0:.3f}", "-t", f"{d:.4f}", *RAW, "-i", os.path.join(work, scene + ".raw")]
    dim = "eq=brightness=-0.22:saturation=0.8," if "dim" in fx else ""
    g = (f"[0]split[a][b];[b]scale=1920:1440,crop=1920:1080,boxblur=30:2,eq=brightness=-0.3:saturation=0.7[bg];"
         f"[a]{dim}{PIX}[fg];[bg][fg]overlay=240:0[v0]")
    last = "v0"
    if a:
        inputs += ["-stream_loop", "-1", "-t", f"{d:.4f}", *RAW, "-i", card(work, i, a, b, fx)]
        fin, fout = (0.15, d - 0.45) if "logo" not in fx else (0.4, d + 1)
        g += (f";[1]colorkey=0xFF00FF:0.01:0,format=rgba,premultiply=inplace=1,{PIX},"
              f"fade=in:st={fin}:d=0.3:alpha=1,fade=out:st={fout:.3f}:d=0.3:alpha=1[c];[v0][c]overlay=240:0:alpha=premultiplied[v1]")
        last = "v1"
    fades = []
    if "in" in fx.split():
        fades.append("fade=in:st=0:d=0.5")
    if "out" in fx.split():
        fades.append(f"fade=out:st={d - 0.6:.3f}:d=0.6")
    g += f";[{last}]{','.join(fades + ['format=yuv420p'])}[o]"
    ff(*inputs, "-filter_complex", g, "-map", "[o]", "-r", FPS, "-c:v", "libx264", "-crf", crf, "-preset", "slow", "-tune", "animation", out)
    return out, d


def music(work, total, day_len, night_len):
    """Welcome Back for the day, The Glooms Are Out for the night, Welcome Back's fullest bars for the end;
    1.5 s crossfades centred on the cuts; loudness -14 LUFS (what YouTube and Steam play at)."""
    x = 0.75
    wb, gl = os.path.join(WAV, "01 Welcome Back.wav"), os.path.join(WAV, "06 The Glooms Are Out.wav")
    end_len = total - day_len - night_len
    out = os.path.join(work, "music.wav")
    ff("-i", wb, "-i", gl, "-i", wb, "-filter_complex",
       f"[0]atrim=0:{day_len + x:.3f},afade=out:st={day_len - x:.3f}:d={2 * x}[a];"
       f"[1]atrim={NIGHT_FROM - x:.3f}:{NIGHT_FROM + night_len + x:.3f},asetpts=PTS-STARTPTS,afade=in:d={2 * x},afade=out:st={night_len:.3f}:d={2 * x},adelay={int((day_len - x) * 1000)}:all=1[b];"
       f"[2]atrim={END_FROM - x:.3f}:{END_FROM + end_len:.3f},asetpts=PTS-STARTPTS,afade=in:d={2 * x},afade=out:st={end_len - 2.5:.3f}:d=3,adelay={int((day_len + night_len - x) * 1000)}:all=1[c];"
       f"[a][b][c]amix=3:normalize=0,atrim=0:{total:.3f},loudnorm=I=-14:TP=-1.5:LRA=11[m]",
       "-map", "[m]", "-ar", 48000, out)
    return out


def main():
    args = sys.argv[1:]
    if not args or args[0].startswith("-"):
        sys.exit(__doc__)
    out = os.path.abspath(args[0])
    work = args[args.index("--work") + 1] if "--work" in args else os.path.join(ROOT, "build", "trailer")
    crf = args[args.index("--crf") + 1] if "--crf" in args else "16"
    os.makedirs(work, exist_ok=True)
    record(work)
    segs, durs = [], []
    for i, s in enumerate(SHOTS):
        o, d = shot(work, i, s, crf)
        segs.append(o); durs.append(d)
    with open(os.path.join(work, "list.txt"), "w") as f:
        f.writelines(f"file '{p}'\n" for p in segs)
    video = os.path.join(work, "video.mp4")
    ff("-f", "concat", "-safe", 0, "-i", os.path.join(work, "list.txt"), "-c", "copy", video)
    night0 = next(i for i, s in enumerate(SHOTS) if s[3] == NIGHT)
    night1 = max(i for i, s in enumerate(SHOTS) if s[3] == NIGHT) + 1
    day_len, night_len, total = sum(durs[:night0]), sum(durs[night0:night1]), sum(durs)
    m = music(work, total, day_len, night_len)
    ff("-i", video, "-i", m, "-map", "0:v", "-map", "1:a", "-c:v", "copy", "-c:a", "aac", "-b:a", "256k", "-shortest", "-movflags", "+faststart", out)
    print(f"trailer: {out} {total:.1f} s, {len(SHOTS)} shots, {os.path.getsize(out) / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
