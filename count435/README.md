# Counting and stretching survival on the 435-piece S/Z sequence

Rules as in verify/sim435.py (choose rotation + column, hard drop, a cell above row 20 loses, full rows clear). A "line" is a sequence of placements; two placements differ if the piece occupies different cells.

## Exact counts (count435.cpp, big-integer DP over boards)
- From the 8-wave board (last 20 pieces, S^15 Z^5): **1,566,504** surviving lines, 11 distinct final boards.
  `./count435 0 415 8`
- From the 7-wave board (last 50 pieces, Z^30 S^15 Z^5): **36,205,770,886,087,231,995,815,150,424,391,680,000,000** (about 3.6 x 10^40) surviving lines, 15 distinct final boards. (~8 min)
  `./count435 0 355 7`
- From the empty well: not computable. Even with the player restricted to upright pieces in even columns, the frontier is 1.36M boards after piece 80; unrestricted S^40 alone runs out of 15 GB memory.

## Surviving past 436 by deviating earlier (beam.cpp)
Beam search keeps the best B boards by a heuristic each step; any line it finds is replay-checked, so a "survives" result is a proof, but a "dies" result is only evidence.
- From the empty well, 435 + extra Z, B = 20,000, three different heuristics (height/holes/bumpiness, fewest cells, max-height): best line always dies on piece 436. The best lines rebuild exactly the paper's waves (height 2, 4, ..., 14 after blocks 1-7).
- From the 6-wave board (S^30 Z^30 S^15 Z^6), B = 1,500,000, three heuristics: always dies on piece 436.
