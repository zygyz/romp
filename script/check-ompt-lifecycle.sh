#!/usr/bin/env bash
# Run from the Debian 13 VM with the matching LLVM 19 compiler and runtime.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
run=$(mktemp -d "$PWD/build/ompt-lifecycle.XXXXXXXX")
echo "Lifecycle logs: $run"
unset LD_PRELOAD LD_LIBRARY_PATH
flags=(-g -Wall -Wextra -Werror)
cxxflags=(-std=c++17 -O2 -pedantic -IRompLib -pthread "${flags[@]}")
clang++-19 "${cxxflags[@]}" tests/openmp/lifecycle.cpp -o "$run/synthetic"
timeout 30s "$run/synthetic"
echo 'PASS synthetic context and lifetime checks'

clang++-19 "${cxxflags[@]}" -shared -fPIC -MD -MF "$run/tool.d" \
  tests/openmp/lifecycle-tool.cpp -o "$run/tool.so"
grep -Fq '/usr/lib/llvm-19/lib/clang/19/include/omp-tools.h' "$run/tool.d"
cflags=(-std=c11 -O0 -fopenmp=libomp "${flags[@]}")
link=(-L"$run" -l:tool.so -Wl,-rpath,'$ORIGIN')
clang-19 "${cflags[@]}" tests/ompt/fixture.c "${link[@]}" -o "$run/fixture"
clang-19 "${cflags[@]}" tests/openmp/task-lifetimes.c "${link[@]}" -o "$run/stress"
clang-19 "${cflags[@]}" tests/openmp/lifecycle-cases.c "${link[@]}" -o "$run/cases"
clang-19 "${cflags[@]}" tests/romp-smoke.c -o "$run/smoke"
for app in fixture stress cases smoke; do
  ldd "$run/$app" >"$run/$app.ldd"
  loaded=$(awk '$1 == "libomp.so.5" {print $3}' "$run/$app.ldd")
  [[ "$loaded" -ef /usr/lib/llvm-19/lib/libomp.so ]] || exit 1
done

runCase() {
  local threads=$1 app=$2 input=$3 trial=$4 expected=$5
  local log="$run/$app-$input-$threads-$trial.log"
  local cancel=FALSE
  if [[ "$input" == cancel ]]; then cancel=TRUE; fi
  if ! env -i PATH=/usr/bin:/bin OMP_NUM_THREADS="$threads" OMP_DYNAMIC=FALSE OMP_CANCELLATION="$cancel" \
    OMP_MAX_ACTIVE_LEVELS=2 OMP_TOOL=enabled OMP_TOOL_LIBRARIES="$run/tool.so" \
    timeout -k 5s 120s "$run/$app" "$input" >"$log" 2>&1; then
    echo "Failed: $log" >&2
    tail -20 "$log" >&2
    exit 1
  fi
  local marker=completed
  if [[ "$app" == smoke ]]; then marker="ROMP_SMOKE_COMPLETED $input"; fi
  if [[ $(grep -Fxc "$marker" "$log") != 1 || $(grep -Ec "^lifecycle $expected " "$log") != 1 ]]; then
    cat "$log" >&2
    exit 1
  fi
}

for threads in 2 4; do
  # Observed LLVM 19 totals include recursive splitting tasks.
  if [[ "$threads" == 2 ]]; then loopTasks=1087; else loopTasks=1055; fi
  for trial in {1..5}; do
    runCase "$threads" fixture nested "$trial" "probes=$((418 + 32 * threads)) regions=192 tasks=0"
    runCase "$threads" fixture tasks "$trial" "probes=39 regions=1 tasks=11 completed=11 switches=22"
    runCase "$threads" stress 1000 "$trial" "probes=137 regions=2 tasks=1133 completed=1133"
    runCase "$threads" cases taskloop "$trial" \
      "probes=1024 regions=1 tasks=$loopTasks completed=$loopTasks switches=$((2 * loopTasks)) delegated=[1-9][0-9]*"
    runCase "$threads" cases cancel "$trial" \
      "probes=1 regions=1 tasks=8 completed=0 switches=[0-9]+ delegated=0 cancelled=8 discarded=[1-7]"
    runCase "$threads" cases teams "$trial" "probes=6 regions=8 tasks=0 .* league=4"
    runCase "$threads" cases target "$trial" "probes=2 regions=2 tasks=1 completed=1 switches=2 .* helpers=1"
  done
  echo "PASS nesting, tasks, stress, taskloop, cancellation, teams and target ($threads threads, 5 trials)"
done
for mode in disjoint shared; do
  runCase 2 smoke "$mode" 1 "probes=0 regions=1 tasks=0"
  echo "PASS $mode lifecycle smoke"
done
runCase 4 stress 1000000 1 "probes=137 regions=2 tasks=1000133 completed=1000133"
cat "$run/stress-1000000-4-1.log"
