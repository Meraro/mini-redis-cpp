#!/usr/bin/env bash
# Build optimized benchmark binaries separately from development binaries.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/bench
cxx="${CXX:-g++}"
flags=(-std=c++17 -O2 -DNDEBUG -Wall -Wextra -Wpedantic -pthread -Isrc)
"$cxx" "${flags[@]}" src/net/*.cpp src/storage/*.cpp src/concurrency/*.cpp \
    src/redis/resp.cpp src/redis/command_executor.cpp src/redis/kv_server.cpp \
    src/redis/kv_server_main.cpp -o build/bench/kv_server
"$cxx" "${flags[@]}" src/storage/*.cpp src/concurrency/*.cpp \
    benchmarks/reclamation_bench.cpp -o build/bench/reclamation_bench
"$cxx" --version > build/bench/compiler.txt
exec python3 benchmarks/reclamation_bench.py "$@"
