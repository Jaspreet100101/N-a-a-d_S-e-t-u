#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
exe=$(mktemp)
trap 'rm -f "$exe"' EXIT
c++ -std=c++20 -O2 -Wall -Wextra -pthread -I../shared $(pkg-config --cflags opus) link_test.cpp $(pkg-config --libs opus) -o "$exe"
"$exe"
