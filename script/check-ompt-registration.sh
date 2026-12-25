#!/usr/bin/env bash
# Registration coverage on the Debian LLVM 19 CPU runtime.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
run=$(mktemp -d "$PWD/build/ompt-registration.XXXXXXXX")
echo "Registration logs: $run"
unset LD_PRELOAD LD_LIBRARY_PATH
flags=(-g -Wall -Wextra -Werror)
cxxflags=(-std=c++17 -O2 -pedantic -IRompLib "${flags[@]}")
clang++-19 "${cxxflags[@]}" tests/openmp/registration.cpp -o "$run/synthetic"
"$run/synthetic"
echo 'PASS synthetic registration'

clang++-19 "${cxxflags[@]}" -shared -fPIC -MD -MF "$run/tool.d" \
  tests/openmp/registration-tool.cpp -o "$run/tool.so"
grep -Fq '/usr/lib/llvm-19/lib/clang/19/include/omp-tools.h' "$run/tool.d"
clang-19 -std=c11 -O0 -fopenmp=libomp "${flags[@]}" tests/romp-smoke.c -o "$run/smoke"
ldd "$run/smoke" >"$run/smoke.ldd"
loaded=$(awk '$1 == "libomp.so.5" {print $3}' "$run/smoke.ldd")
[[ "$loaded" -ef /usr/lib/llvm-19/lib/libomp.so ]] || { echo "Unexpected libomp: $loaded" >&2; exit 1; }

for mode in disjoint shared; do
  log="$run/$mode.log"
  env -i PATH=/usr/bin:/bin OMP_NUM_THREADS=2 OMP_DYNAMIC=FALSE OMP_TOOL=enabled \
    OMP_TOOL_LIBRARIES="$run/tool.so" timeout -k 5s 15s "$run/smoke" "$mode" >"$log"
  # The test tool checks each registration and count before finalizing.
  [[ $(grep -Fxc "ROMP_SMOKE_COMPLETED $mode" "$log") == 1 ]]
  [[ $(grep -Fxc 'registration finalized' "$log") == 1 ]]
  [[ $(grep -Ec '^[0-9]+ ompt_callback_' "$log") == 37 ]]
  echo "PASS $mode registration and callback counts"
done
