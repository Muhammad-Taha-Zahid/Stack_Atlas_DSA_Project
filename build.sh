#!/bin/sh
# build.sh - compiles the engine and the test programs (Linux / macOS / Windows Git Bash with MSYS2 g++).
set -e
g++ -std=c++17 -O2 -pthread programs/stackatlas.cpp -o stackatlas -lz
for test in tests/test_*.cpp; do
    g++ -std=c++17 -O2 -pthread "$test" -o "$(basename "$test" .cpp)" -lz
done
echo "Built ./stackatlas and the test programs (./test_algorithms, ./test_indexing, ./test_search)"
