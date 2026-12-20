# Forced-loss sequences in Tetris

Exact solvers and independent checkers for one question: **which piece sequences make every Tetris player lose, even one who knows the whole sequence in advance?**

The headline finding is that the 435-piece S/Z sequence published by Gehnen and Venier (*Tetris Is Not Competitive*, FUN 2024) as a forced loss on the standard 10x20 board **can be survived**. [`verify/line435.json`](verify/line435.json) gives a placement for all 435 pieces that never tops out, in the paper's own rules.

The write-up is in [`paper/`](paper/) (LaTeX source and PDF): *The 435-Piece Tetris Killer is Survivable: Bounds on Forced-Loss Sequences and Forever-Survival Under the 7-Bag*. You can watch the surviving line in [`showcase/index.html`](showcase/index.html), an interactive replay you open in a browser.

## Results

### The standard 10x20 well

| Result | Status | Where |
|---|---|---|
| The 435-piece S/Z sequence of Gehnen and Venier is **survivable** | Proven: explicit line, replayed by two independent simulators | [`verify/`](verify/) |
| The gap is in the last two iterations: from the 8-wave board, a flat S followed by lane-straddling upright pieces escapes. The kill threshold is not monotone: S^k Z^5 kills for k = 16, 17, 21-23 and 25-40, but survives for k <= 15, 18-20 and 24 | Exhaustive | [`docs/research-notes.md`](docs/research-notes.md#the-published-435-piece-sequence-can-be-survived) |
| **436 pieces** (ending Z^6 instead of Z^5) is a forced loss, **conditional** on the first 7 blocks (355 pieces) forcing the paper's 7-wave board | The last 51 pieces are checked exhaustively from the 7-wave board; the first 355 rest on the paper's argument | same |
| **Lower bound 40:** no sequence of 39 or fewer pieces forces a loss, even if the adversary picks each piece after seeing the board | Proven (skyline-lane certificate plus search) | [`solver/doom2.cpp`](solver/doom2.cpp) |
| From the 8-wave board, 1,566,504 distinct lines survive the last 20 pieces; from the 7-wave board, about 3.6 x 10^40 survive the last 50 | Exact count | [`count435/`](count435/) |
| Beam searches from the empty well and from the 6-wave board always die at piece 436 | Evidence only, not proof | [`count435/`](count435/) |

So on 10x20, the shortest forced-loss sequence has length **at least 40**, and no machine-verified upper bound exists yet. Burgiel's older 69,600 bound uses a different argument and was not checked here.

### Exact minimum forced-loss length in small wells

The player may put each piece in any resting position (`any` model). Each sequence is a forced loss and its one-shorter prefix is not.

| Well (W x H) | Minimum length | Example |
|---|---|---|
| 4x4 | 5 | OSSSO |
| 4x5 | 7 | OSSSSIO |
| 4x6 | 9 | OSSSSOZZO |
| 4x7 | 12 | OSSSSSSZZZOI |
| 6x4 | 8 | OOSSSISO |
| 5x4, 5x5 | 5 | OOOOO |
| 7x4 | 7 | OOOOOOO |

Odd widths are trivial: O pieces fill 2 cells per row, so an odd-width row never completes. Alternating S/Z survives forever at widths 4 and 8 and forces a loss at widths 5 and 6. Results for other player models (`drop`, `reach`) and for an adaptive adversary are in the research notes.

### 7-bag, hold and previews

- **10x20, 7-bag, guideline hold, no previews, hard drops only: survivable forever** (stack stays at most 12 rows). This combines the public [tetris-killer](https://github.com/PabloRaigoza/tetris-killer) certificate, which our independent checker verifies, with our own strict opening book for all 7 first pieces. The published opening assumed the second piece was visible on move 1, so the book repairs it. See [`verify_tk/`](verify_tk/).
- **Minimum previews needed to survive the 7-bag forever** (exact, hard drop, adversary orders each bag): with hold, 4x4 needs exactly 2 and 4x5 exactly 1. Without hold, 4x4 cannot be survived with any number of previews (SLOTZ kills even with the whole sequence known). See [`bag/`](bag/).

## Model

- A W x H well, empty at the start. Pieces are the 7 tetrominoes.
- A placement is legal only if all 4 cells rest inside the well. Full rows clear after each lock.
- **Top-out:** you lose when the current piece has no legal placement.
- Player strength, weakest to strongest: `drop` (choose rotation and column, then hard drop; the model of Gehnen and Venier), `reach` (any spot you can steer into with shifts, soft drop and rotation, no kicks), `any` (any resting spot). A loss under `any` is a loss under every model.
- "Forced loss" means no line of placements survives the fixed sequence. Kills are only ever claimed from exhaustive search; beam search is used only to exhibit survival.

## Repository layout

| Path | What it is |
|---|---|
| [`solver/tetris_doom.cpp`](solver/tetris_doom.cpp) | v1 exact solver for small wells: check a sequence, find the shortest kill, adaptive adversary, cycles |
| [`solver/doom2.cpp`](solver/doom2.cpp) | v2 solver for 10x20: sound lower-bound certificates, lemma memo, `check`, `lb`, `band`, `hf`, `witness` |
| [`solver/xcheck.py`](solver/xcheck.py) | independent Python brute force for small wells |
| [`verify/`](verify/) | the surviving 435-piece line, an independent simulator that finds and replays it, and the padded wave boards |
| [`count435/`](count435/) | exact counts of surviving lines and beam search past piece 436 |
| [`bag/`](bag/) | 7-bag and alphabet-restricted survive-forever solvers, preview/hold game |
| [`cert/`](cert/) | prototype survival-certificate search for 10x20 and its independent checker |
| [`verify_tk/`](verify_tk/) | independent checker for tetris-killer certificates, plus strict 0-preview opening books |
| [`showcase/`](showcase/) | interactive replay of the surviving 435-piece line |
| [`paper/`](paper/) | LaTeX source, bibliography and PDF of the write-up |
| [`docs/research-notes.md`](docs/research-notes.md) | the full working log: every method, result and dead end, round by round |

## Build and reproduce

You need a C++17 compiler and Python 3. There are no other dependencies.

```
make                                    # Linux: builds all programs into bin/
make CXX=clang++ ARCH=-mcpu=native      # Apple silicon
make check                              # reproduce the headline results (about a minute)
```

`make check` runs these steps, which you can also run by hand:

```
python3 verify/sim435.py bin/line435.json        # finds and replays the surviving 435-piece line
BOARD=$(python3 verify/waves.py 8) bin/doom2 check 10 20 drop SSSSSSSSSSSSSSSZZZZZ    # SURVIVABLE
BOARD=$(python3 verify/waves.py 8) bin/doom2 check 10 20 drop SSSSSSSSSSSSSSSZZZZZZ   # FORCED LOSS
bin/doom2 lb 10 20 drop 39                       # LOWER BOUND >= 40
bin/tetris_doom check 4 4 any OSSSO              # FORCED LOSS (shortest 4x4 kill)
```

More commands:

```
bin/tetris_doom min2 4 6 any                     # shortest forced-loss sequence in a 4x6 well
python3 solver/xcheck.py 4 5 all 6               # independent brute-force cross-check
bin/count435 0 415 8                             # count surviving lines from the 8-wave board
bin/preview2 4 4 2 hold                          # 4x4, 2 previews, hold: survives the 7-bag
BOOK=verify_tk/book_harddrop_strict.txt bin/toc2check strategy_harddrop.toc2 1
```

The last command needs `strategy_harddrop.toc2` from the [tetris-killer](https://github.com/PabloRaigoza/tetris-killer) repository, which is not redistributed here. Only its certificate data is read; none of its code is run.

Exact frontiers on 10x20 are memory-bound. See the hardware notes in the research notes for the memo and thread settings.

## Citation

If you use this code or these results, please cite the paper in [`paper/`](paper/):

```
@misc{Sha2026Tetris435,
  author = {Michael Sha},
  title  = {The 435-Piece Tetris Killer is Survivable: Bounds on Forced-Loss Sequences and Forever-Survival Under the 7-Bag},
  year   = {2026},
  howpublished = {\url{https://github.com/michaelplastics/tetris-forced-loss-solver}}
}
```

Prior work this builds on: Brzustowski (1992); Burgiel, *How to Lose at Tetris* (Mathematical Gazette, 1997); Gehnen and Venier, *Tetris Is Not Competitive* (FUN 2024).

## License

[MIT](LICENSE)
