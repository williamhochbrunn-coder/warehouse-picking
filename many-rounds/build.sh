#!/bin/sh
set -eu
export TMPDIR="$PWD/.build"
mkdir -p "$TMPDIR"
clang++ -std=c++20 -O3 -Wall -Wextra -Wno-unqualified-std-cast-call -fmodules-cache-path="$TMPDIR" multi.cpp -o multi
