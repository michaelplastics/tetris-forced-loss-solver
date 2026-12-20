# make        -> main.pdf (arXiv version, with appendix)
# make acg    -> main-acg.pdf (12-page ACG 2027 submission, no appendix)
# make arxiv  -> arxiv.tar.gz (sources + .bbl, ready to upload to arXiv)
all: main.pdf
main.pdf: main.tex references.bib figures/*.tex
	latexmk -pdf -interaction=nonstopmode main.tex
acg: main.pdf
	sed 's/^\\acgversionfalse.*/\\acgversiontrue/' main.tex > main-acg.tex
	latexmk -pdf -interaction=nonstopmode main-acg.tex
arxiv: main.pdf
	tar czf arxiv.tar.gz main.tex main.bbl references.bib figures/*.tex
clean:
	latexmk -C main.tex; latexmk -C main-acg.tex; rm -f main-acg.tex main-acg.bbl arxiv.tar.gz
