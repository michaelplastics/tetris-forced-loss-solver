# Research notes

The full working log behind the results in the [top-level README](../README.md), kept as written (round by round). Paths and commands are relative to the repository root; binaries come from `make` and land in `bin/`.

## v1: exact solver for small wells

`solver/tetris_doom.cpp` answers two questions exactly in small wells:

1. **Does a fixed piece sequence force a loss?** The sequence is fixed and known in advance, so "no matter how they play" means *no* chain of placements survives it. The solver tracks every board the player could have after each piece (the frontier). The sequence is a forced loss exactly when that set goes empty.
2. **What is the shortest such sequence?** It uses an iterative-deepening search over sequences. Pruning: an adversary who can *see* the board (adaptive) is at least as strong as a fixed sequence. So if some board in the frontier can't be killed by an adaptive adversary in the pieces that remain, that branch is cut. A failed-frontier memo cuts it further.

## Model
- W x H well, empty at the start (`BOARD=` env var sets a starting board for `check`). Pieces are the 7 tetrominoes with SRS rotation states.
- A placement is legal only if the piece rests with all 4 cells inside the well. Full rows clear after each lock.
- **Top-out:** you lose when the current piece has no legal placement anywhere.
- No hold, no preview limits (the player knows the whole sequence), no gravity or timing.
- Player strength, weakest to strongest:
  - `drop`: pick a rotation and column, then hard drop.
  - `reach`: any resting spot you can steer into from above with left, right, down and rotate. No wall kicks, and any spawn rotation or column is allowed.
  - `any`: any resting spot at all, even unreachable ones. A loss under `any` is a loss under every model.

## Results (exact minimum fixed-sequence length, from an empty well)

| Well (W x H) | any | reach | drop | adaptive adversary (any) | example sequence (any) |
|---|---|---|---|---|---|
| 4x4 | 5 | 4 | 4 | 4 | OSSSO |
| 4x5 | 7 | 7 | - | 5 | OSSSSIO |
| 4x6 | 9 | 9 | - | 7 | OSSSSOZZO |
| 4x7 | 12 | 11 | - | 8 | OSSSSSSZZZOI |
| 4x8 | >=13 | | | | (search ran out of memory) |
| 5x4 | 5 | | | | OOOOO |
| 5x5 | 5 | 5 | | 5 | OOOOO |
| 6x4 | 8 | 8 | | | OOSSSISO |
| 6x5 | 11 to 29 | 11 to 29 | | | the upper bound is alternating S/Z |
| 7x4 | 7 | | | | OOOOOOO |
| 8x4 | >=11 | | | | (search ran out of memory) |

Patterns:
- **Odd widths are trivial.** O pieces fill 2 cells per row, so an odd-width row can never complete, and O^k kills as fast as anything.
- **Even widths** need a run of S (or Z) pieces to build an unfixable jagged surface, plus an O or I to cap it. The optimal kills look like "O, then a long S run, then a few Z or O".
- **Fixed vs adaptive:** an adversary who sees the board does noticeably better (4x7: 8 pieces vs 12).
- **Alternating S/Z** (`cycle` command) survives forever at widths 4 and 8, and forces a loss at widths 5 and 6 (6x4 after 19 pieces, 6x6 after 50). That matches the known result: widths divisible by 4 survive, and other even widths (like 10) lose.

## Verification
`solver/xcheck.py` is an independent Python brute force for the `any` model. It agrees on these: no length-4 kill in 4x4 and 58 length-5 kills, no length-6 kill in 4x5, and every sequence in the table above is a forced loss while its one-shorter prefix survives.
Caveat: the failed-frontier memo keys on a 64-bit hash, so a collision could in principle hide a sequence. The odds are negligible, and the small cases are cross-checked.

## Scaling
Run times on this 4-core box: 4x7 takes 40 s, while 6x5 and 8x4 run out of memory (about 6 GB) after showing no kill up to length 10. The cost comes from frontier sizes (tens of thousands of boards) and from caching placements for millions of boards. A real 10x20 well is far out of reach for exact minimum search. There, the realistic route is checking candidate sequences (`check` and `cycle` already work if you give a pattern), combined with proof-style arguments like Burgiel's.

## Usage
```
make            # builds bin/tetris_doom, bin/doom2 and the rest
bin/tetris_doom check 6 8 any SZSZSZSZ     # is this sequence a forced loss?
bin/tetris_doom min2  4 6 any              # shortest forcing sequence (fast, pruned)
bin/tetris_doom min   4 4 any              # BFS version, lists many optimal sequences
bin/tetris_doom adapt 4 6 any              # adaptive adversary optimum (full enumeration)
bin/tetris_doom cycle 6 6 any SZ           # repeat a pattern until loss or a proven-survivable cycle
BOARD="....../#.####" bin/tetris_doom check 6 4 any SSZ   # start from a given board
python3 solver/xcheck.py 4 5 all 6              # independent brute force cross-check
```

---

## v2: 10x20 and "combination" pruning (`solver/doom2.cpp`)

## Headline for the standard 10x20 well
**The shortest forced-loss sequence has length between 40 and 435.**
- **Upper bound 435:** Gehnen et al., *Tetris Is Not Competitive* (FUN 2024, Thm 14), give an explicit 435-piece S/Z sequence that forces any offline player to lose on an empty 10x20 board. Their player rotates and shifts and then drops, which is the `drop` model here. That replaced Burgiel's earlier 69,600. Their paper says 435 is not claimed minimal.
- **Lower bound 40 (this solver, sound in all three modes):** no sequence of 39 or fewer pieces can force a loss, even if the adversary picks each piece after seeing the board. Proof: an exact "skyline lane" certificate gives 38, and the search adds the rest. `bin/doom2 lb 10 20 drop 39` reproduces it in about 2 seconds (building the lane tables). `bin/doom2 band 10 20 drop 3` confirms it by a second, independent route.
- **Pushing past 40 is exponential.** Proving 40 itself (that is, a bound of 41) did not finish in about 30 minutes on 2 cores. Each extra piece costs roughly 50 to 100 times more search. The reason is structural: to beat the no-line-clear ceiling, the proof has to find real line-clearing strategies against every adversary reply.

## How the "combinations" idea becomes sound pruning
The naive version ("A and B are each survivable, so AB is") is false: surviving A can leave you on a board where B kills you. These versions are provably sound:

1. **Lemmas about boards, composed through memo (sound).** The search stores facts of the form "board b survives ANY r more pieces". Whenever any line of play reaches b, the whole subtree of 7^r continuations is closed at once. The clearest special case is your idea exactly: **if a prefix A can be played so the well ends empty, then A+B is a kill only if B is a kill by itself.** So no minimal kill sequence ever contains an "empty-returnable" prefix. The fixed-sequence search prunes every such prefix.
2. **Lane certificate (sound).** Split the columns into lanes. A piece dropped into a lane at least 4 wide raises its top by at most 2 rows (at most 4 in a narrower lane), and line clears never raise a top. So a board survives at least the sum over lanes of floor((20 - lane top) / cost) arbitrary pieces. From empty that is 25.
3. **Skyline-game certificate (sound, the strongest piece).** Track only the column heights, hard-drop every piece, and ignore line clears. If you play the same rotation and column for real, the real heights always stay at or below the skyline-game heights. Landing height only goes up when heights go up, and clears only lower heights, so a skyline-game survival is a real survival in every mode. Each lane up to 5 wide (6 optionally) is solved *exactly* with a table of 21^5 states. Playing the lanes one after another gives 38 for an empty 10x20 well.
4. **Adaptive bound for fixed sequences (sound).** A fixed sequence is a special case of an adversary who adapts. So if some board in the frontier can't be killed adaptively within the remaining pieces, the whole branch is cut.
5. **Failed-frontier memo (sound up to 64-bit hash collisions).** These have negligible odds, and the small cases are cross-checked.
6. **Not used, because they are unsound:** beam search, or "this board looks worse than that one". Beam search (`witness`) is only ever used to *prove survival* by exhibiting a line. It is never used to claim a kill.

## Attempts to narrow 40 to 435 (round 2)
- **Exact game on every low board (`band`):** this solves the adaptive game exactly on every reachable board of height <= h, and uses the skyline certificate wherever play leaves that band. It is sound. h = 2 and h = 3 both give 40 again. The adversary can push the stack out of a low band within a few pieces, and from there the no-clear certificate is what limits the bound. h = 4 was too many boards to enumerate in 9 GB.
- **Why the lower bound is stuck near 40:** any argument that ignores line clears can never prove more than 50, because 200 cells hold at most 50 pieces. Getting meaningfully past 40 needs a proof that *uses* line clears against every adversary reply, and that search is exponential (each extra piece costs 50 to 100 times more).
- **Upper bound:** proving a kill on 10x20 needs every board the player could reach. For alternating S/Z in the drop model, that set ran past 9 GB in under 10 pieces. A sound shortcut is to fill every covered hole (this only helps the player), but that relaxation is so generous the player probably never dies, so it can't prove kills. Shortening 435 realistically means reproducing Gehnen et al.'s padding, bifurcation and clearing structure and searching inside it, rather than brute force.

## Hole-free skyline game with line clears (`hf`)
Restrict the player to hard drops that leave no hole. Column heights are then the whole state, and line clears are exact: subtract the minimum height. The game is solved exactly for every reachable state up to a band height, with the skyline certificate as fallback. It is sound in every mode.
- Band 2: 19,967 states. Band 3: 478,694. Band 4: 4.36 million (2.6 min to build). **All give 40.**
- Why: S and Z have **no hole-free placement on a flat surface**, so the adversary's first S forces the player out of the hole-free game. Only 2.5 to 7% of all drops are hole-free. Any clear-aware certificate has to allow holes.

## Mid-size wells with v2
v2 reproduces every v1 result. 6x5 and 8x4 still stop at "no kill up to length 10" within about 12 minutes. The certificates help 10x20 a lot, but they barely help short wells, where the cost is in exact frontiers.

## Hardware notes (Apple silicon)
- Build with `make CXX=clang++ ARCH=-mcpu=native`. The `lb` and `min` commands use one thread per adversary first-move (5 roots). Set the thread count to your performance-core count.
- **Memory is the real limit,** not CPU. `MEMO_MAX` (default 4M boards per thread) caps the lemma memo. Clearing it is always sound, so raise it with unified memory to keep more lemmas.
- `MAXLANE=6` builds the 6-wide skyline tables (85 MB, about 60 s). That raises the empty-board certificate from 38 to 39.

## Ideas from the literature worth porting next
- **HATETRIS solvers** (hallofdreams.org): bit-parallel "waveform" move generation, where all positions at one drop depth sit in a 64-bit word and moves become shifts. They report about 5 µs per move, plus beam search with a learned NNUE-style evaluator (Knewjade). Those are good for finding strong *player* lines (survival witnesses) and better move ordering. They don't help with kill proofs.
- **Gehnen et al.'s padding, bifurcation and clearing structure:** an exact solver could search *within* their S/Z-only framework to shorten 435. Restricting the adversary to S/Z keeps frontiers far smaller. That is the most promising route to tightening the upper bound.
- **Demaine et al., "Tetris is Hard, Even to Approximate":** the offline problem is NP-complete, so exponential cost in the general case is expected.

---

## The published 435-piece sequence can be survived

**Finding:** the S/Z sequence of Gehnen et al. (FUN 2024, Theorem 14), S^40 Z^70 S^65 Z^65 S^60 Z^55 S^30 Z^30 S^15 Z^5, is **not** a forced loss on an empty 10x20 well in the paper's own model (choose rotation and column, then hard drop; a cell above row 20 loses; full rows clear). `verify/line435.json` is an explicit placement for all 435 pieces that never tops out.

How it was found and checked (`python3 verify/sim435.py`):
1. For iterations 1 to 8 the player follows the construction (each piece upright into the lowest lane). After every iteration the board is exactly the padded board with that many waves, as the paper intends.
2. From that 8-wave board, an exhaustive search of all placements for the remaining S^15 Z^5 finds 11 surviving boards at the end. The paper's argument says none should survive. The surviving line starts with a flat S and then puts upright S pieces across lane boundaries.
3. The full 435-move line is replayed from an empty well by a separate simple simulator.
4. `solver/doom2.cpp` independently reaches the same frontier sizes at every step (for example 441, 256 and 11 boards after pieces 433, 434 and 435).

Also machine-checked (exact, exhaustive):
- Paper's last step (Proposition 13) holds: from the 9-wave padded board, Z^5 kills and Z^4 does not.
- From the 8-wave board, S^k Z^5 kills for k = 16, 17, 21, 22, 23 and every k from 25 to 40 (all values tested), but survives for k <= 15, k = 18, 19, 20 and k = 24. (An earlier version of this README said "survives for k <= 20"; a full re-scan for the paper found the kills at 16 and 17.)
- From the 7-wave board, Z^30 then S^21 Z^5 kills. After Z^30 alone, 21,491 boards survive, so iteration 8 does not force the 8th wave either. The deviating boards just die later.
- From the 6-wave board the exact frontier exceeds 19 million boards after 8 pieces, so earlier iterations can't be checked this way.

**One extra piece (436 total):** appending one more S or Z (also O or T) kills all 11 surviving boards. This also holds from the 7-wave board: Z^30 S^15 Z^5 leaves 15 boards alive, and a 51st piece of either type kills all of them (exhaustive). So S^40 Z^70 S^65 Z^65 S^60 Z^55 S^30 Z^30 S^15 Z^6 (436 pieces) is a forced loss **provided the first 7 blocks really force the 7-wave board**. That part still rests on the paper's argument, which could not be checked here (the search from 6 waves exceeds 19 million boards).

**What this means for the 10x20 range:** 435 is not a valid upper bound as published. Swapping the last two blocks for S^21 Z^5 gives a 441-piece sequence whose last 56 pieces are machine-checked from the 7-wave board, but the first 385 still rely on the paper's iteration argument, which failed for iterations 8 and 9. So the honest status: **lower bound 40 (proven here); no machine-verified upper bound yet.** Burgiel's older 69,600 bound uses a different argument and was not checked here.

Reproduce a step with the main solver:
```
BOARD=$(python3 verify/waves.py 8) bin/doom2 check 10 20 drop SSSSSSSSSSSSSSSZZZZZ   # survivable
BOARD=$(python3 verify/waves.py 8) bin/doom2 check 10 20 drop SSSSSSSSSSSSSSSSSSSSSZZZZZ   # forced loss
```

## Beyond S/Z, and the 7-bag (round 6, exploratory)
`bag/survive.cpp`: exact survive-forever solver. The adversary adapts and is restricted either to an alphabet or to the 7-bag rule. The player uses the drop model. Set `HOLEFREE=1` to restrict the player to hole-free boards.
`bag/strat.cpp`: a closure check for a single greedy player. If the closure is finite, that is a survival proof. If not, it prints a kill against that player.
- The 7-bag adaptive adversary kills 10x2 and 10x3. Taller wells don't fit in memory.
- Kills found against the greedy player are not real kills. For example, ISOLZJT (one bag) kills the greedy player at 10x4, but the exact check says SURVIVABLE.
- Mixed-piece frontiers explode: about 37M boards after 6 pieces at 10x6. That is the main obstacle to checking non-S/Z candidates exactly.
- Non-S/Z kills do exist in small wells. Examples: 4x4 OJTOOJO, and O^k at any odd width.

### Previews needed to survive the 7-bag forever (exact, small wells)
`bag/preview2.cpp W H k [hold]`: exact survive-forever game.
- The player sees the current piece plus k previews, with an optional hold.
- The adversary orders each bag adaptively.
- The player uses hard drop only.
- Mirror-reduced, memory-lean.

`bag/bagfixed.py W H n`: searches for a single bag-valid sequence that kills even a player who knows the whole sequence (unlimited preview, no hold).

| Well | no hold | with hold |
|---|---|---|
| 4x4 | loses for k = 0..5; SLOTZ kills even with the whole sequence known | k=1 loses, **k=2 survives** |
| 4x5 | k=0, k=1 lose | k=0 loses, **k=1 survives** |
| 6x4 | k=0 loses | (too large) |

So, in these wells and this model, the minimum previews needed with hold are exactly 2 for 4x4 and exactly 1 for 4x5.
Without hold, 4x4 is unwinnable at any preview.
10x20 is far beyond exact reach. The only known bound there is the Hard Drop 140-block loop: hold plus 3 to 5 previews suffices.

## Certificate search for 10x20 survival (prototype, round 9)
- `cert/lgfp.cpp K [hold] CAP [DIFF]`: on-the-fly greatest-fixed-point search for a closed winning region.
  - Game: 7-bag, K previews, optional hold, hard drop, exact boards capped at CAP rows.
  - Move order: reuse first, then a board score.
  - On success it writes `cert.bin`.
- `cert/check.cpp cert.bin`: independent checker against a real 10x20 well. It uses separate rotation tables and a cell-by-cell drop.

Status: over unrestricted boards, with hold and 0 previews, the region did not close within 8M positions at caps of 5 to 7 rows, nor within 9.8M at 12 rows. Next step is a structured domain: 9 hole-free columns plus a well, as in tetris-killer. Round 10 and 11 results (checking tetris-killer's certificates, strict openings) are in [verify_tk/README.md](../verify_tk/README.md); round 12 (line counts, beam search past 436) is in [count435/README.md](../count435/README.md).
