# Independent check of tetris-killer's certificates

`toc2check.cpp` is our own checker for the TOC2 certificate format used by github.com/PabloRaigoza/tetris-killer.
- It reads only their certificate files. None of their code was run or built.
- It shares no code with their checker. Pieces come from our own rotation pictures, and the physics is a cell-by-cell fall on a 24-row grid.

Usage: `toc2check strategy.toc2 [repair_depth]`

## Results (2026-12-20, cert/strategy.toc2 and cert/strategy_harddrop.toc2 at their HEAD)

**A. Region closure: holds for both certificates.** For every listed situation and every piece the bag can deal, a hard drop leads back into the region.
- `strategy.toc2`: 1,831,786 (situation, deal) pairs, 0 failures. Stack at most 12 rows.
- `strategy_harddrop.toc2`: 8,930,232 pairs, 0 failures.

**B. Opening moves: all legal.**
- `strategy.toc2`: 29 moves, of which 20 are slides.
- `strategy_harddrop.toc2`: 5,149 moves, all hard drops.

**C/D. Start: there is a caveat.**
- Their opening treats the first two pieces as known together, so the bot places either one and holds the other. That is the "lenient" reading, and it covers all 42 starts.
- With 0 previews, though, the first move must be made before the second piece is seen.
- Guideline hold is also locked for the piece that spawns right after a hold.
- Under these strict rules, only first piece O (in `strategy.toc2`) has a covered line. Every other first piece (all seven in `strategy_harddrop.toc2`) is uncovered.

**E. Repair search: only a partial fix.** We searched for strict 0-preview openings using hard drops only, landing directly in the region.
- Found one within 6 pieces for first piece I only.
- Depth 7 was too slow for this naive search.

**Verdict:** the steady-state region is verified. With 0 previews, the claim "hold + 0 previews survives forever" also needs a strict opening. As published, the opening effectively uses one preview on the first move.
