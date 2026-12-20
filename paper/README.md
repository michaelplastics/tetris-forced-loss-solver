# Paper: "The 435-Piece Tetris Kill Is Survivable"

LaTeX source for the write-up of this repository's results, in Springer LNCS
format (the format ACG 2027, Advances in Computer Games, requires: 12 pages
including references, single-blind).

## Open in Overleaf
1. Download this `paper/` folder (or the whole repository as a zip).
2. In Overleaf: New Project > Upload Project, and upload the zip of `paper/`.
3. Set the main document to `main.tex` and the compiler to pdfLaTeX.
   `llncs.cls` and `splncs04.bst` are built into Overleaf's TeX Live.

## Two versions from one source
- `\acgversionfalse` (default, line 10 of `main.tex`): arXiv version, 13 pages,
  with an appendix (escape-line move list, reproduction commands).
- `\acgversiontrue`: ACG submission, 12 pages, appendix dropped. `make acg` builds it.

## Before submitting
- Fill in the author block (`TODO(Michael)` near the top of `main.tex`): surname,
  affiliation, e-mail, optionally ORCID via `\orcidlink{...}`.
- ACG 2027 deadline: 15 January 2027 (AoE), via EasyChair. Notification 26 Feb 2027.
- arXiv: `make arxiv` makes `arxiv.tar.gz` (sources + `.bbl`). Suggested category
  cs.DM or cs.GT, cross-list math.CO and cs.AI. arXiv accepts the LNCS layout as is.
- The acknowledgments include an AI-assistance disclosure (required by both arXiv
  and Springer policies). Edit it to match how you describe your process.
- Double-check reference 17 (FUN 2026, article 32): the page range is not yet filled.

## Figures
`figures/board_*.tex` are TikZ boards generated from `verify/line435.json`:
`python3 paper/figures/make_boards.py` (run from the repository root).
