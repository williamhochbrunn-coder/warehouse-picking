#!/bin/sh
# Needs Apple clang on a Mac with an Arm (Apple) chip.
set -eu
clang++ -std=c++20 -O3 -mcpu=native -ffp-contract=off -Wall -Wextra -Wno-sign-compare -o pick src/main.cpp
