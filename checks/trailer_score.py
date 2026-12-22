"""trailer_score.py SAMPLES OUT.wav - the trailer's score: the game's theme (audio.c THEME_IDX) on recorded
instruments, 57 beats at 76 bpm, cut to trailer.py's shots. Needs ffmpeg; no other modules.

SAMPLES is a copy of VSCO 2 Community Edition (CC0, https://github.com/sgossner/VSCO-2-CE; about 1.9 GB):
  git clone --depth 1 --filter=blob:none --no-checkout https://github.com/sgossner/VSCO-2-CE.git DIR
  git -C DIR sparse-checkout set --no-cone '/Strings/' '/Brass/' '/Percussion/'
  git -C DIR checkout
"""
import array, glob, math, os, random, re, subprocess, sys

if len(sys.argv) != 3:
    sys.exit(__doc__)
LIB, OUT = sys.argv[1], os.path.abspath(sys.argv[2])
S = os.path.dirname(OUT)
SR, BEAT, BEATS = 48000, 60 / 76, 57
N = int(SR * BEAT * BEATS)
L, R = array.array("f", bytes(4 * N)), array.array("f", bytes(4 * N))
NOTE = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
random.seed(7)


def load(path):
    a = array.array("f", subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-f", "f32le", "-ac", "2", "-ar", str(SR), "-"],
                                        check=True, capture_output=True).stdout)
    l, r = a[0::2], a[1::2]
    peak = max(map(abs, l)) or 1.0
    start = next((i for i, v in enumerate(l) if abs(v) > 0.04 * peak), 0)
    l, r = l[max(0, start - 96):], r[max(0, start - 96):]
    body = l[:SR]
    rms = math.sqrt(sum(v * v for v in body) / max(1, len(body))) or 1.0
    return l, r, 1.0 / max(rms, peak / 8)          # even loudness, without boosting a short hit too far


def freq_of(l):
    """pitch of a sample by autocorrelation, to learn each folder's octave naming"""
    x = l[int(.25 * SR):int(.25 * SR) + 4096]
    lags = range(int(SR / 1500), int(SR / 40))
    c = {k: sum(x[i] * x[i + k] for i in range(0, 2048, 2)) for k in lags}
    top = max(c.values())
    k = next(k for k in lags if c[k] > .9 * top and c[k] >= c.get(k - 1, -1e18) and c[k] >= c.get(k + 1, -1e18))
    return SR / k


class Inst:
    def __init__(self, folder, soft="v1", loud="v2", octave=None):
        self.files = {}
        for p in sorted(glob.glob(LIB + "/" + folder + "/*.wav")):
            m = re.search(r"_([A-G])(#?)(\d)(?=[_.])", os.path.basename(p))
            if m:
                midi = 12 * (int(m[3]) + 1) + NOTE[m[1]] + bool(m[2])
                self.files.setdefault(midi, []).append(p)
        assert self.files, folder
        self.soft, self.loud, self.cache = soft, loud, {}
        mid = sorted(self.files)[len(self.files) // 2]
        got = 69 + 12 * math.log2(freq_of(self.get(mid, False)[0]) / 440)
        self.oct = 12 * round((got - mid) / 12)     # named pitch + oct = sounding pitch
        print(folder, "octave", self.oct // 12, "error", round(got - mid - self.oct, 2))
        if octave is not None:
            self.oct = 12 * octave          # autocorrelation can land an octave low on a rich string

    def get(self, midi, loud):
        want = self.loud if loud else self.soft
        c = [p for p in self.files[midi] if "_" + want in os.path.basename(p)] or self.files[midi]
        p = random.choice(c)
        if p not in self.cache:
            self.cache[p] = load(p)
        return self.cache[p]

    def play(self, beat, midi, beats, gain, pan=0.0, att=0.02, rel=0.25, loud=False, swell=None):
        near = min(self.files, key=lambda m: abs(m + self.oct - midi))
        put(self.get(near, loud), beat, beats, gain, pan, att, rel, 2 ** ((midi - near - self.oct) / 12), swell)


def put(smp, beat, beats, gain, pan=0.0, att=0.002, rel=0.3, step=1.0, swell=None):
    l, r, norm = smp
    gain *= .33                               # headroom
    at = int(beat * BEAT * SR)
    hold = int(beats * BEAT * SR) if beats else int(len(l) / step)
    a, rl = max(1, int(att * SR)), max(1, int(rel * SR))
    total = min(hold + rl, int((len(l) - 2) / step), N - at)
    gl, gr = gain * norm * min(1, 1 - pan), gain * norm * min(1, 1 + pan)
    for i in range(total):
        x = i * step
        j = int(x)
        f = x - j
        e = i / a if i < a else 1.0
        if i > hold:
            e *= max(0.0, 1 - (i - hold) / rl)
        if swell:
            e *= swell[0] + (swell[1] - swell[0]) * min(1.0, i / hold)
        L[at + i] += (l[j] + (l[j + 1] - l[j]) * f) * e * gl
        R[at + i] += (r[j] + (r[j + 1] - r[j]) * f) * e * gr


def hit(name, beat, gain, beats=0, pan=0.0, att=0.002, rel=0.4):
    put(load(sorted(glob.glob(LIB + "/Percussion/" + name))[0]), beat, beats, gain, pan, att, rel)


vln = Inst("Strings/Violin Section/susVib")
vlnp = Inst("Strings/Violin Section/Pizz")
vla = Inst("Strings/Viola Section/susvib")
vlat = Inst("Strings/Viola Section/trem")
vc = Inst("Strings/Cello Section/susvib", loud="v3", octave=1)
vcs = Inst("Strings/Cello Section/spic")
cb = Inst("Strings/Solo Contrabass/SusVib", loud="v3")
harp = Inst("Strings/Harp", "mf", "mf")
horn = Inst("Brass/F Horn/sus")
tpt = Inst("Brass/Trumpet/sus", loud="v3")
tuba = Inst("Brass/Tuba/sus")

C, D, E, F, G, A, B = 0, 2, 4, 5, 7, 9, 11


def n(pc, octave):
    return 12 * (octave + 1) + pc


# the theme: E G A G | E D C, lengths in beats
THEME = [(E, 1), (G, 1), (A, 1.5), (G, .5), (E, 1), (D, 1), (C, 2)]


def theme(inst, at, octave, gain, upto=99.0, **kw):
    t = 0.0
    for pc, d in THEME:
        if t >= upto:
            break
        inst.play(at + t, n(pc, octave), min(d, upto - t), gain, **kw)
        t += d


def chord(inst_notes, at, beats, gain, **kw):
    for inst, midi, pan in inst_notes:
        inst.play(at, midi, beats, gain, pan=pan, **kw)


def arp(at, beats, pcs, gain):
    i = 0
    while i * .5 < beats:
        pc, o = pcs[i % len(pcs)]
        harp.play(at + i * .5, n(pc, o), 0, gain, pan=-.35, att=.002, rel=1.0)
        i += 1


CC = [(C, 3), (G, 3), (C, 4), (E, 4), (G, 4), (E, 4), (C, 4), (G, 3)]
GG = [(G, 2), (D, 3), (G, 3), (B, 3), (D, 4), (B, 3), (G, 3), (D, 3)]

# 0-4 torch: near silence, one low note
cb.play(0, n(C, 2), 4.5, .05, att=1.6, rel=.8, swell=(.5, 1.0))
harp.play(2, n(G, 4), 0, .035, pan=-.3, rel=1.5)
harp.play(3, n(C, 5), 0, .03, pan=-.2, rel=1.5)
# 4-9 and 9-12 town: the theme on harp over soft low strings
theme(harp, 4, 5, .08, pan=-.25, rel=1.2)
chord([(vc, n(C, 3), .3), (vla, n(G, 3), .15), (vla, n(E, 4), -.05)], 4, 5, .032, att=1.2, rel=.6)
# 9-21 dig, craft, fish: short cello notes growing, one per half beat, accent on the blow
for i in range(24):
    at, pc = 9 + i * .5, G if 17 <= 9 + i * .5 < 19 else C
    vcs.play(at, n(pc, 3 if pc == C else 2), .4, (.03 + .0022 * i) * (1.4 if i % 2 == 0 else 1), pan=.3, rel=.1, loud=i > 12)
chord([(vc, n(G, 2), .3), (vla, n(E, 3), .15)], 9, 4, .025, att=.8, rel=.6)
theme(vlnp, 13, 5, .08, pan=-.3, att=.002, rel=.8)
# 21-28 raft: violins sing, harp underneath
arp(21, 4, CC, .05)
arp(25, 3, GG, .05)
theme(vln, 21, 5, .065, upto=7, pan=-.3, att=.12, rel=.35)
chord([(vc, n(C, 3), .35), (vla, n(G, 3), .15), (cb, n(C, 2), .2)], 21, 4, .03, att=.4)
chord([(vc, n(G, 2), .35), (vla, n(B, 3), .15), (cb, n(G, 1), .2)], 25, 3, .032, att=.3)
# 28-34 fox: low drums and trembling low strings, no tune
chord([(vlat, n(C, 3), -.1), (vlat, n(E, 3) - 1, .1)], 28, 6, .04, att=.5, rel=.4, swell=(.5, 1.3))
cb.play(28, n(C, 2), 6, .05, att=.3)
for at, g in ((28, .12), (29.5, .07), (30, .12), (31.5, .08), (32, .13), (33, .09), (33.5, .11)):
    hit("Timpani/Timpani1_Hit_v3_rr1*.wav", at, g)
# 34-42 friend: a warm horn takes the tune
theme(horn, 34, 4, .075, pan=.2, att=.08, rel=.4)
for at, root, third, fifth in ((34, C, E, G), (38, G, B, D), (40, C, E, G)):
    d = 4 if at == 34 else 2
    chord([(vc, n(root, 2 if root == G else 3), .35), (vla, n(fifth, 3), .15), (vln, n(third, 4), -.3)], at, d, .033, att=.35)
arp(34, 8, CC, .035)
# 42-46 lightning and aurora: swell, then a short silence
chord([(cb, n(G, 1), .2), (vc, n(G, 2), .35), (vla, n(D, 4), .1), (vln, n(G, 4), -.3), (vln, n(B, 4), -.2), (horn, n(D, 4), .25)],
      42, 3.3, .045, att=.3, rel=.15, swell=(.4, 1.7))
c = load(sorted(glob.glob(LIB + "/Percussion/susCymb1-cresc-Short*.wav"))[0])
pk = max(range(len(c[0])), key=lambda i: abs(c[0][i]))          # its loudest point lands just before the silence
put(c, 45.4 - pk / SR / BEAT, 45.5 - (45.4 - pk / SR / BEAT), .05, rel=.1)
hit("Timpani/Rolls/Timpani1_Roll_v5*.wav", 42, .08, beats=3.4, att=1.5, rel=.1)
# 46-57: the tune in full; its last note lands on the name (beat 52)
for inst, octave, g, pan in ((vln, 5, .1, -.3), (vln, 4, .06, -.1), (horn, 4, .085, .25), (tpt, 4, .04, .3)):
    theme(inst, 46, octave, g, upto=6, pan=pan, att=.05, rel=.3, loud=True)
for at, d, root, mid, top in ((47, 2, C, G, E), (49, 2.5, F, A, C), (51.5, .5, G, D, B)):
    chord([(cb, n(root, 1), .1), (tuba, n(root, 2), .2), (vc, n(root, 2 if root == G else 3), .35), (vla, n(mid, 3), .15), (vln, n(top, 4), -.2)], at, d, .045, att=.08, loud=True)
hit("BDrumNewhit*.wav", 47, .22)
hit("susCymb1-hit_f*.wav", 47, .07)
arp(47, 5, CC, .05)
# 52: one last hit, ringing out
chord([(cb, n(C, 1), .1), (tuba, n(C, 2), .2), (vc, n(C, 3), .35), (vla, n(G, 3), .15), (vln, n(E, 4), -.2), (vln, n(C, 5), -.35), (vln, n(C, 6), -.3), (horn, n(C, 4), .25), (horn, n(G, 3), .2), (tpt, n(C, 5), .3)],
      52, 3.6, .05, att=.02, rel=1.2, loud=True, swell=(1.15, .5))
hit("BDrumNewhit*.wav", 52, .3)
hit("gongHit_p.wav", 52, .06)
hit("susCymb1-hit_mp*.wav", 52, .06)
for i, (pc, o) in enumerate(((C, 4), (E, 4), (G, 4), (C, 5), (E, 5), (G, 5), (C, 6))):
    harp.play(52 + i * .12, n(pc, o), 0, .055, pan=-.3, rel=2.0)

# one room for all: a decaying noise tail, convolved by ffmpeg
def wav(path, l, r):
    st = array.array("f", bytes(8 * len(l)))
    st[0::2], st[1::2] = l, r
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "f32le", "-ar", str(SR), "-ac", "2", "-i", "-", "-c:a", "pcm_f32le", path],
                   input=st.tobytes(), check=True)


tail = int(2.2 * SR)
ir = []
for _ in range(2):
    lp, ch = 0.0, array.array("f", bytes(4 * tail))
    for i in range(int(.02 * SR), tail):
        lp += .35 * (random.uniform(-1, 1) - lp)
        ch[i] = lp * math.exp(-4.2 * i / SR)
    ir.append(ch)
wav(S + "/dry.wav", L, R)
wav(S + "/room.wav", *ir)
subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", S + "/dry.wav", "-i", S + "/room.wav", "-filter_complex",
                "[0]asplit[a][b];[b][1]afir=irnorm=2[w];[a][w]amix=weights=1 0.45:normalize=0,highpass=f=30,alimiter=limit=0.9:level=disabled",
                "-t", str(N / SR), "-c:a", "pcm_f32le", OUT], check=True)
print("peak before limiter", round(max(max(map(abs, L)), max(map(abs, R))), 2), OUT)
