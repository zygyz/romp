#!/usr/bin/env bash
# Standalone C++17 contract checks. No OMPT runtime or detector is linked.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
run=$(mktemp -d "$PWD/build/openmp-events.XXXXXXXX")
flags=(-std=c++17 -IRompLib -Wall -Wextra -Werror -pedantic)

for header in RompLib/OpenMP/Decoder/{EventSink.h,Context/*.h,Events/*.h}; do
  clang++-19 "${flags[@]}" -x c++ -include "$header" -fsyntax-only /dev/null
done

clang++-19 "${flags[@]}" -O2 -MD -MF "$run/consumer.d" tests/openmp/consumer.cpp -o "$run/consumer"
if grep -E '/(omp-tools|ompt|omp)\.h\b' "$run/consumer.d"; then
  echo "Unexpected OpenMP runtime header in the consumer interface" >&2
  exit 1
fi
"$run/consumer"
echo "PASS OpenMP consumer interface ($run)"
