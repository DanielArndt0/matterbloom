#!/usr/bin/env bash
set -euo pipefail
project_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$project_dir"
cmake -S . -B build-headless-linux -DCMAKE_BUILD_TYPE=Release -DMATTERBLOOM_HEADLESS=ON
cmake --build build-headless-linux --parallel 4
ctest --test-dir build-headless-linux --output-on-failure
./build-headless-linux/Benchmark 512 512 1
./build-headless-linux/Benchmark 1024 768 0
