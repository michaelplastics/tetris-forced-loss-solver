# Build every solver and checker into bin/.
#   make                                   Linux (g++, -march=native)
#   make CXX=clang++ ARCH=-mcpu=native     Apple silicon
#   make check                             quick reproduction of the headline results
CXX      ?= g++
ARCH     ?= -march=native
CXXFLAGS ?= -O3 $(ARCH) -std=c++17 -pthread

SRCS := solver/tetris_doom.cpp solver/doom2.cpp \
        bag/survive.cpp bag/strat.cpp bag/preview.cpp bag/preview2.cpp \
        cert/lgfp.cpp cert/check.cpp \
        count435/count435.cpp count435/beam.cpp \
        verify_tk/toc2check.cpp verify_tk/strict_open.cpp
BINS := $(addprefix bin/,$(basename $(notdir $(SRCS))))

all: $(BINS)

bin/%: solver/%.cpp | bin
	$(CXX) $(CXXFLAGS) -o $@ $<
bin/%: bag/%.cpp | bin
	$(CXX) $(CXXFLAGS) -o $@ $<
bin/%: cert/%.cpp | bin
	$(CXX) $(CXXFLAGS) -o $@ $<
bin/%: count435/%.cpp | bin
	$(CXX) $(CXXFLAGS) -o $@ $<
bin/%: verify_tk/%.cpp | bin
	$(CXX) $(CXXFLAGS) -o $@ $<

bin:
	mkdir -p bin

# Each step takes seconds. Expected: survives, then forced loss, then 40, then forced loss.
check: bin/doom2 bin/tetris_doom
	-python3 verify/sim435.py bin/line435.json
	-BOARD=$$(python3 verify/waves.py 8) bin/doom2 check 10 20 drop SSSSSSSSSSSSSSSZZZZZ
	-BOARD=$$(python3 verify/waves.py 8) bin/doom2 check 10 20 drop SSSSSSSSSSSSSSSZZZZZZ
	-bin/doom2 lb 10 20 drop 39
	-bin/tetris_doom check 4 4 any OSSSO

clean:
	rm -f $(BINS) bin/line435.json

.PHONY: all check clean
