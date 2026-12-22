# ---------------------------------------------------------------------------
#   make          build everything
#   make run      build + run the demo           (./poker)
#   make test     build + run all tests
#   make clean    delete the built programs
# ---------------------------------------------------------------------------
CXX      = c++
# -Isrc lets files in apps/ and tests/ write #include "cards.h" without a path.
# -pthread turns on thread support (the Monte Carlo code runs on every core).
CXXFLAGS = -std=c++17 -Wall -Wextra -O2 -pthread -Isrc

LIB_SRC  = $(wildcard src/*.cpp)   # the engine, shared by every program
HEADERS  = $(wildcard src/*.h)     # listed as dependencies so header edits trigger a rebuild

# Fast tests first; the evaluator test checks all 133M seven-card hands.
TESTS    = test_ev test_range test_kuhn test_solver test_evaluator

all: poker $(TESTS)

poker: apps/main.cpp $(LIB_SRC) $(HEADERS)
	$(CXX) $(CXXFLAGS) apps/main.cpp $(LIB_SRC) -o $@

# A "pattern rule": test_X is built from tests/test_X.cpp. $< is that file.
test_%: tests/test_%.cpp $(LIB_SRC) $(HEADERS)
	$(CXX) $(CXXFLAGS) $< $(LIB_SRC) -o $@

run: poker
	./poker

# Run every test; stop at the first one that fails.
test: $(TESTS)
	@for t in $(TESTS); do echo "===== $$t"; ./$$t || exit 1; done

clean:
	rm -f poker $(TESTS)

# These targets are commands, not files, so make shouldn't look for files with these names.
.PHONY: all run test clean
