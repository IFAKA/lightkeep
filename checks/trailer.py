#!/usr/bin/env python3
"""trailer.py OUT.mp4 --samples DIR|--music WAV [--work DIR] [--crf N] - the game's trailer (45 s), cut from real play.

Every picture and game sound is the game's own: clips are recorded by build/clips and build/clips-coop
(checks/hal_clips.c, LK_DEV), captions are drawn by the game's lettering (build/clips card). Each shot is
scaled 9x (nearest) then down to 1440x1080 over a blurred copy of itself that fills 1920x1080. Cuts sit on
the beat of the score, which trailer_score.py plays on recorded instruments (--samples: see there).
Raw clips are kept in the work dir and reused (delete one to record it again).
"""
import array, os, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CLIPS = os.path.join(ROOT, "build", "clips")
FPS, BEAT = 30, 60 / 76                  # one beat of the score, seconds

# name -> (scene of hal_clips.c, frames recorded, the game's bars on the picture, extra env)
SCENES = {
    "torch": ("torch", 180, False, {}), "town": ("build_town", 383, True, {"CLIPS_HOUR": "16.5"}),
    "dig": ("dig", 150, True, {}), "craft": ("craft", 320, True, {}), "fish": ("fish", 210, True, {}),
    "raft": ("raft", 240, True, {}), "home": ("home", 130, True, {}), "hunt_food": ("hunt_food", 210, True, {}), "coop": ("coop", 210, True, {}),
    "reel": ("showreel", 1365, False, {}), "run": ("run", 180, False, {}), "vista": ("vista_turn", 240, False, {}),
}
# (scene, start s in the clip, length in beats, caption, effects: in out dim logo y=N)
# order: the best view, what you do, what lives there, the biggest sights, the name (57 beats: the score's hits are at 47 and 52)
SHOTS = [("town",27.2,3,"RASPBERRY PI PICO 2","in y=14"), ("town",1.0,3,"",""), ("town",11.0,3,"",""), ("dig",.4,4,"",""), ("craft",3.5,4,"",""),
  ("fish",8.6,5,"",""), ("raft",0.25,3,"",""), ("hunt_food",4.4,3,"",""), ("home",0.2,5,"",""), ("coop",1.6,6,"TWO PLAYERS, ONE WI-FI","y=12"),
  ("reel",13.6,4,"",""),  ("reel",18.0,4,"",""), ("run",1.5,5,"ENDLESS WORLD",""), ("vista",2.0,5,"LIGHTKEEP","dim out logo")]


def run(cmd, **kw):
    subprocess.run(cmd, check=True, **kw)


def ff(*args):
    run(["ffmpeg", "-loglevel", "error", "-y", *map(str, args)])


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


def record(work):
    run(["make", "-s", "build/clips", "build/clips-coop"], cwd=ROOT)
    for name, (scene, frames, bars, extra) in SCENES.items():
        raw, pcm = os.path.join(work, name + ".raw"), os.path.join(work, name + ".pcm")
        if os.path.exists(pcm) and os.path.exists(raw) and os.path.getsize(raw) >= frames * 320 * 240 * 3:
            continue
        env = dict(os.environ, CLIPS_AUDIO=pcm, **extra)
        if not bars:
            env["CLIPS_NOHUD"] = "1"
        tool = CLIPS + "-coop" if scene in ("coop", "run") else CLIPS
        r = subprocess.run([tool, scene, raw, str(frames)], cwd=ROOT, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
        print(f"  {name}: {(r.stderr.strip().splitlines() or ['ok'])[-1]}")
        if r.returncode:
            sys.exit(f"{scene} failed ({r.returncode})")


def main():
    args = sys.argv[1:]
    if not args or args[0].startswith("-") or ("--samples" not in args and "--music" not in args):
        sys.exit(__doc__)
    opt = lambda k, d: args[args.index(k) + 1] if k in args else d
    out = os.path.abspath(args[0])
    work = os.path.abspath(opt("--work", os.path.join(ROOT, "build", "trailer-work")))
    os.makedirs(work, exist_ok=True)
    record(work)
    segs, snd, beats, done = [], array.array("h"), 0, 0
    for i, (scene, t0, n, caption, fx) in enumerate(SHOTS):
        beats += n
        end = round(beats * BEAT * FPS)
        frames, done = end - done, end
        assert os.path.getsize(os.path.join(work, scene + ".raw")) // 230400 >= round(t0 * FPS) + frames, ("clip too short", scene)
        segs.append(shot(work, i, (scene, t0, frames, 1 / FPS, caption, "", fx), opt("--crf", "16"))[0])
        with open(os.path.join(work, scene + ".pcm"), "rb") as f:        # the game's sound under the same frames
            p = array.array("h", f.read())
        k = round(t0 * FPS) * 735
        c = p[k:k + frames * 735]
        c += array.array("h", [0]) * (frames * 735 - len(c))
        for j in range(330):                                             # 15 ms fades: a cut never clicks
            c[j] = c[j] * j // 330
            c[-1 - j] = c[-1 - j] * j // 330
        snd += c
    total = done / FPS
    sfx, video, music = (os.path.join(work, x) for x in ("sfx.pcm", "video.mp4", "music.wav"))
    with open(sfx, "wb") as f:
        f.write(snd.tobytes())
    with open(os.path.join(work, "list.txt"), "w") as f:
        f.writelines(f"file '{p}'\n" for p in segs)
    ff("-f", "concat", "-safe", 0, "-i", os.path.join(work, "list.txt"), "-c", "copy", video)
    if opt("--music", ""):                                                # an already played score: no samples needed
        music = os.path.abspath(opt("--music", ""))
    else:
        run([sys.executable, "-I", os.path.join(ROOT, "checks", "trailer_score.py"), opt("--samples", ""), music])
    # the score under the game's own sounds; the music dips a little when a blow or a clap lands
    ff("-i",music,"-f","s16le","-ar",22050,"-ac",1,"-i",sfx,"-filter_complex",
  f"[0]atrim=0:{total:.3f},afade=out:st={total-1:.3f}:d=1[m];[1]aresample=48000,volume=0.9,aformat=channel_layouts=stereo,asplit[s][k];[m][k]sidechaincompress=threshold=0.08:ratio=3:attack=5:release=250[d];[d][s]amix=2:normalize=0,volume=6.3dB,alimiter=limit=0.83:level=disabled[a]",
  "-map","[a]","-ar",48000,os.path.join(work,"mix.wav"))
    ff("-i", video, "-i", os.path.join(work, "mix.wav"), "-map", "0:v", "-map", "1:a", "-c:v", "copy", "-c:a", "aac", "-b:a", "256k", "-shortest", "-movflags", "+faststart", out)
    print(f"trailer: {out} {total:.1f} s, {len(SHOTS)} shots, {os.path.getsize(out) / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
