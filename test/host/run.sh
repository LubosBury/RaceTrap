#!/bin/sh
set -e
cd "$(dirname "$0")"
g++ -std=c++17 -Wall -Wextra -O1 -o test_core.out test_core.cpp
./test_core.out
