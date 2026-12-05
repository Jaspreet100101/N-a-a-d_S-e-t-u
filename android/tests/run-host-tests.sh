#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")"
work=$(mktemp -d); trap 'rm -rf -- "$work"' EXIT
c++ -std=c++20 -Wall -Wextra -Wpedantic -I../app/src/main/cpp audio_signal_test.cpp -o "$work/audio-test"
"$work/audio-test"
