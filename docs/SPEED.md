# How LIGHTKEEP runs a 3D block world at 30 fps on a Raspberry Pi Pico 2

A guide for any project on a small chip (RP2350, ESP32, STM32, any Cortex-M with an SPI screen).
Every number below was measured; the log of more than 450 tries, kept and rejected.

## The budget
- Chip: RP2350, 2 Cortex-M33 cores, 520 KB SRAM, program in external QSPI flash behind a 16 KB cache.
- Screen: 320x240 RGB565 (153,600 bytes a frame) on an SPI ILI9341.
- Target: 30 fps = 33.3 ms a frame, in the hardest scene (night, hunters, light, weather).

| | First board night run | Now (board run 24) |
|---|---|---|
| Slowest 1 frame in 100 (p99) | 39.8 ms | 32.9 ms |
| Frames over 33.3 ms | 422 of 1,746 (24%) | 9 of 1,801 (0.5%) |
| Worst frame | 193.6 ms | under 34 ms |
| Typical frame (p50) | 31.5 ms | 28.6 ms |

The first model estimate, with all code run from flash, was 2.3-3.9 fps.

The "Now" column is board run 24 (2026-12-20). Later changes are under "Since board run 24".

## The method (it matters more than any single trick)
1. **Measure on a model first, then the board once.** QEMU plus an instruction counter gives exact numbers, with no
   noise, for every change; the real board confirms each batch (`./board-run.sh N`: 240 s, one log file).
   Calibrate the model against the board: here flash code costs 4.2 cycles per instruction and SRAM code 1.5.
2. **Look at the slow frames, not the average.** The board log dumps every frame over 33.3 ms with its parts
   (stream, light, mobs, climate, signs, save...). The average hid every problem fixed in runs 11-24.
3. **One change per try, keep it only if the number moves.** A drawing change must leave the picture identical
   (`./prof.sh --same`: frame checksums against the last version).
4. **Log every try, rejected ones too**, with the number, so nobody repeats it.

## The tricks, biggest gain first

| # | Trick | How it works | Before → after |
|---|---|---|---|
| 1 | Hot code in SRAM | Flash is slow when the cache misses. At boot, copy the drawing inner loops (26 KB) into SRAM, then run them from there (`__time_critical_func` / a `.ram_text` section) | 99.2 M → 35.7 M cycles a frame (2.8x) |
| 2 | Frame governor | Before drawing, estimate the frame's cost from the last frames and pick 1 of 13 detail levels (view distance, texture detail, column step). Coarse only when needed | drawing p95 27.8 M → 10.7 M instructions in a busy scene; walk frames over 17 → 0 of 240 |
| 3 | Clock and bus | 250 MHz at 1.10 V; SPI at 62.5 MHz (clock / 4) | full screen send 32.8 ms → 19.7 ms |
| 4 | Two cores, one frame | The screen is split into strips: core 0 draws from the top, core 1 from the bottom, they meet where the work balances. DMA (a copier that needs no CPU) sends each strip while the next is drawn | frames over 161 → 91 (interleaved strips were worse) |
| 5 | Spread costly refreshes | A table recomputed for all 169 squares every frame is now refreshed 1/8 a frame | p99 36.1 → 32.9 ms; frames over 116 → 15 |
| 6 | Saves in pieces | Write 2 flash pages a frame from a queue, never a whole sector in one frame | save frame 70-75 ms → 29-30 ms |
| 7 | Big jobs in steps | A once-a-day simulation is split over 9 frames | 3.8-4.0 ms → about 1 ms |
| 8 | Repaint gradually | A season change redoes one world column a frame | frames over 286 → 4 of 1,750 (model) |
| 9 | Spike jobs take turns | Light spreading, clouds and season work never run in the same frame; light work capped at 120 steps a frame | update p99 0.800 M → 0.286 M instructions |
| 10 | Cheaper world making | Ground height computed once per column; rivers reuse the same noise corners. Same blocks (checksum unchanged) | a third cheaper |
| 11 | Send only what changed | Track dirty rectangles; when there are too many, join the pair that adds the fewest pixels | worst send 37.6 → 30.7 ms |
| 12 | Order work across cores | Core 1 starts its world job after core 0 has planned the frame, not during | frames over 23 → 10; p99 33.4 → 32.9 ms |

The pattern behind 5-9: **a frame budget is broken by spikes, not by the average.** Any job that can wait one frame is
cut into slices and given a turn.

## Since board run 24

| Change | Measured on | Before → after |
|---|---|---|
| Arm builds use `-ffast-math`, except 3 files whose rounding must not change | Board, night, 60 s | p99 32.9 → 32.1 ms; frames over 10 → 2 of 1,801 |
| 3 more view functions run from SRAM (`smooth_rows`, `cl_corners`, `cl_look`) | Board, scripted bench | frames over 8 → 4 of 599 |
| 4 more busy functions run from SRAM (sound, far view, screen send) | Board, scripted bench | frames over 4 → 1 of 599 |
| Held item drawn by runs of a texel, no division at each pixel | Model, walking at 2x speed | frames over 4.6% → 0.5% |
| Boat drawn from ready pictures, not live 3D | Model, riding at 2x speed | frames over 27.6% → 8.2% |
| Boat pictures kept as shared 16x16 tiles | Model, riding at 2x speed | flash 368,640 → 52,480 bytes; frames over 8.1% → 7.3% |

Riding the boat is the slowest case left: 7.3% of frames over 33.3 ms on the model, not yet measured on the board.

## Tried and dropped

| Try | Why dropped |
|---|---|
| Both cores take every other strip | worse: frames over 134 → 161, draw 31.7 → 36.5 ms |
| Cache ground heights | 7% faster, but needs 2.5 KB more RAM with 1.2 KB free |
| -Os for the renderer | slower: 34.1 M → 46.0 M cycles |
| Lowest detail made to look like the next level | 5-9% of pixels visibly wrong, levels swung back and forth |
| -O3 / ThinLTO for the Mac checks | 1 s saved a run, but a rebuild after an edit took 11 s / 40 s instead of 2 s |

## Board timeline (night p99 ms / frames over 33.3 ms, of about 1,800)

| Run | 1 | 4 | 8 | 11 | 12 | 15 | 18 | 21 | 24 |
|---|---|---|---|---|---|---|---|---|---|
| p99 | 39.8 | 35.5 | 36.4 | 36.1 | 32.9 | 33.4 | 33.1 | 32.6 | 32.9 |
| over | 422 | 92 | 91 | 116 | 15 | 18 | 12 | 5 | 9 |

Raw logs: [docs/board/](board/). The model and the heat camera (cycles by function, with call stacks):
console-core PICO.md.
