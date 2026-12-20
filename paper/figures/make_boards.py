"""Regenerate the TikZ board figures from verify/line435.json.
Usage: python3 paper/figures/make_boards.py   (run from the repository root)
Writes paper/figures/board_*.tex."""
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

def tikz(board, name, rows=H, highlight=()):
    col = {"S": "sgreen", "Z": "zred"}
    out = ["\\begin{tikzpicture}[x=2.1mm,y=2.1mm]"]
    for (x, y), p in sorted(board.items()):
        out.append(f"\\fill[{col[p]}] ({x},{y}) rectangle +(1,1);")
    # grid lines drawn one by one so they sit exactly on cell boundaries
    out.append(f"\\foreach \\i in {{1,...,{W-1}}} \\draw[gray!35,very thin] (\\i,0) -- (\\i,{rows});")
    out.append(f"\\foreach \\j in {{1,...,{rows-1}}} \\draw[gray!35,very thin] (0,\\j) -- ({W},\\j);")
    for (x, y) in sorted(highlight):
        out.append(f"\\draw[black,line width=0.9pt] ({x},{y}) rectangle +(1,1);")
    out.append(f"\\draw[thick] (0,{rows}) -- (0,0) -- ({W},0) -- ({W},{rows});")
    out.append("\\end{tikzpicture}")
    open(f"paper/figures/{name}.tex", "w").write("\n".join(out) + "\n")

board, cleared, snaps = {}, 0, {}
for i, m in enumerate(line, 1):
    cells = [tuple(c) for c in m["orientation"]]
    board, c = drop(board, m["piece"], cells, m["column"])
    cleared += c
    if i in (415, 416, 430, 435):
        snaps[i] = dict(board)
print("lines cleared along the surviving line:", cleared)
tikz(snaps[415], "board_415")
tikz(snaps[416], "board_416", highlight=set(snaps[416]) - set(snaps[415]))
tikz(snaps[430], "board_430")
tikz(snaps[435], "board_435")
