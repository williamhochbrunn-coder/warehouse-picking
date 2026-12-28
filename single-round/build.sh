#!/bin/sh
set -eu
clang++ -std=c++20 -O3 -Wall -Wextra src/pick.cpp -o pick
