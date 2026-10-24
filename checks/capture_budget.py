#!/usr/bin/env python3 -I
"""capture_budget.py SCN_CSV FOLDED FLAME_LOG OUT.json [SCENE_NAME]
budget.json for the explainer site, from the Pico 2 model's own measurements (nothing made up):
  SCN_CSV   ./scenes.sh --csv DIR SCENE   (per frame: frame update audio draw ndirty cpu_ms frame_ms job gov)
  FOLDED    build/prof/NAME.folded        (./prof.sh --flame: draw cycles per call stack, summed over the measured frames)
  FLAME_LOG build/log/flame-NAME.log      (frame count it was summed over)
frames: sim = update + audio, stream = game_job (core 1), draw = the drawing; _ms use picoplay_view.c's model
(250 MHz, CPI 4.4 for update/sound/job from flash, 1.5 for drawing from SRAM, drawing and job share two cores)."""
import json, re, sys
csvp, foldp, logp, out = sys.argv[1:5]
scene = sys.argv[5] if len(sys.argv) > 5 else "walkturn"
MHZ, CPI, CPID = 250.0, 4.4, 1.5
ms = lambda n, c: n * c / (MHZ * 1000.0)
frames = []
SKIP = 1   # frame 0 is the cold start of the run (first draw of every row, 65.7 ms); scenes.sh's own check skips the first 60 frames
for l in list(open(csvp))[SKIP:]:
    f, up, au, dr, nd, cpu, fr, job, gov = l.split()
    up, au, dr, job = int(up), int(au), int(dr), int(job)
    frames.append({"frame": int(f), "sim": round(ms(up + au, CPI), 3), "stream": round(ms(job, CPI), 3),
                   "draw": round(ms(dr, CPID), 3), "cpu_ms": float(cpu), "frame_ms": float(fr),
                   "insns": {"update": up, "audio": au, "draw": dr, "job": job}, "dirty_rects": int(nd), "governor_level": int(gov)})
nfr = int(re.search(r"frames measured: (\d+)", open(logp).read()).group(1))
cyc = {}
for l in open(foldp):
    st, w = l.rsplit(" ", 1)
    leaf = st.split(";")[-1]
    cyc[leaf] = cyc.get(leaf, 0) + int(w)
tot = sum(cyc.values())
funcs = [{"name": k, "cycles": round(v / nfr), "share": round(v / tot, 4)} for k, v in sorted(cyc.items(), key=lambda x: -x[1])[:25]]
json.dump({"scene": scene, "frame_budget_ms": 33.33, "frames": frames, "functions": funcs,
           "notes": "Pico 2 model (QEMU Cortex-M33 + the board's timing model, PICO.md). frames: ./scenes.sh scene '%s' (walk forward while turning), sim = update+audio, "
                    "stream = game_job on core 1, draw = drawing; ms from instruction counts at 250 MHz (CPI 4.4 flash, 1.5 SRAM), cpu_ms/frame_ms are the model's own (frame_ms is floored at 33.3 and by the LCD bus). "
                    "functions: ./prof.sh --flame walk scene (walk forward), self cycles per drawn frame by leaf function, share of the drawing's cycles, median over %d frames. "
                    "Frame 0 (the cold first frame of the run, 65.7 ms) is left out; frame numbers are the run's own. The two scenes are not the capture cameras (meadow_day etc.); those frames are drawn on the host and have no model time." % (scene, nfr)},
          open(out, "w"), indent=1)
