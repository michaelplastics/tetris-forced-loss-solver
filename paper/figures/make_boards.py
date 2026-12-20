"""Regenerate the TikZ board figures from verify/line435.json.
Usage: python3 paper/figures/make_boards.py   (run from the repository root)
Writes paper/figures/boards.txt: one \\tetrisboard line per panel of Fig. 1."""
import json, os
W, H = 10, 20
line = json.load(open("verify/line435.json"))

def drop(board, piece, cells, x):
    y = H + 4
    while y > 0 and not any((a + x, b + y - 1) in board for a, b in cells):
        y -= 1
    new = {(a + x, b + y) for a, b in cells}
    assert all(0 <= cx < W and cy < H for cx, cy in new)
    nb = dict(board)
    for c in new:
        nb[c] = piece
    full = [r for r in range(H) if all((c, r) in nb for c in range(W))]
    return {(a, b - sum(1 for r in full if r < b)): p for (a, b), p in nb.items() if b not in full}, len(full)

def tikz(board, name, highlight=()):
    """One \\tetrisboard{S cells}{Z cells}{outlined cells} line (macro in main.tex)."""
    def lst(cells):
        return ",".join(f"{x}/{y}" for x, y in sorted(cells))
    S = [c for c, p in board.items() if p == "S"]
    Z = [c for c, p in board.items() if p == "Z"]
    return f"\\tetrisboard{{{lst(S)}}}{{{lst(Z)}}}{{{lst(highlight)}}}"

board, cleared, snaps = {}, 0, {}
for i, m in enumerate(line, 1):
    cells = [tuple(c) for c in m["orientation"]]
    board, c = drop(board, m["piece"], cells, m["column"])
    cleared += c
    if i in (415, 416, 430, 435):
        snaps[i] = dict(board)
print("lines cleared along the surviving line:", cleared)
lines = [f"% {n}\n" + tikz(snaps[n], n, hl) for n, hl in
         [(415, ()), (416, set(snaps[416]) - set(snaps[415])), (430, ()), (435, ())]]
open("paper/figures/boards.txt", "w").write("\n".join(lines) + "\n")
print("wrote paper/figures/boards.txt; paste each line into Fig. 1 of main.tex")
