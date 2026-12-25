#!/usr/bin/env bash
# Debian 13, LLVM 19. No ROMP build or instrumentation required.
set -euo pipefail
repo=$(cd "$(dirname "$0")/.." && pwd -P)
src=$repo/tests/ompt
root=${ROMP_CHECK_ROOT:-$HOME/.cache/romp}
mkdir -p "$root"
run=$(mktemp -d "$(realpath "$root")/ompt.XXXXXXXX")
echo "OMPT log directory: $run"
cd "$run"
unset LD_PRELOAD LD_LIBRARY_PATH
{
  git -C "$repo" rev-parse HEAD
  sha256sum "$src"/{tool.cpp,fixture.c,check.py,test_validation.py} "$repo/script/check-ompt.sh"
  uname -smr
  dpkg-query -W clang-19 libomp-19-dev libomp5-19
  clang-19 --version
  clang++-19 --version
  clang-19 -fopenmp=libomp -x c -dM -E /dev/null | grep _OPENMP
} >environment.log 2>&1

# Trace the same C++ and C compilations that produce the two binaries.
compileAndCheckHeader() {
  local header=$1
  shift
  local expected=/usr/lib/llvm-19/lib/clang/19/include/$header actual
  local trace="$header.trace.log"
  if ! "$@" -H 2>"$trace"; then
    cat "$trace" >&2
    exit 1
  fi
  cat "$trace" >>environment.log
  # A single dot denotes a direct include. A wrapper may also include the
  # packaged header transitively, which would appear with two or more dots.
  actual=$(awk -F/ -v name="$header" '/^\. / && $NF == name {print substr($0, 3)}' "$trace")
  if [[ ! "$actual" -ef "$expected" ]]; then
    echo "unexpected $header from $1: ${actual:-missing}, expected $expected" >&2
    exit 1
  fi
}

flags=(-g -Wall -Wextra -Werror)
compileAndCheckHeader omp-tools.h clang++-19 -std=c++17 -O2 "${flags[@]}" \
  -shared -fPIC "$src/tool.cpp" -o tool.so
compileAndCheckHeader omp.h clang-19 -std=c11 -O0 "${flags[@]}" -fopenmp=libomp "$src/fixture.c" \
  -L. -l:tool.so -Wl,-rpath,'$ORIGIN' -o fixture
ldd ./fixture | tee fixture.ldd
loaded=$(awk '$1 == "libomp.so.5" {print $3}' fixture.ldd)
if [[ ! "$loaded" -ef /usr/lib/llvm-19/lib/libomp.so ]] ||
   grep -Eq 'not found|lib(gomp|iomp5)\.so' fixture.ldd; then
  echo 'Unexpected runtime or missing dependency' >&2
  exit 1
fi
realpath "$loaded" >>environment.log

for threads in 2 4; do
  for trial in 1 2 3 4 5; do
    for test in static dynamic1 dynamic4 guided auto constructs tasks nested; do
      env -i PATH=/usr/bin:/bin OMP_NUM_THREADS="$threads" OMP_DYNAMIC=FALSE \
        OMP_MAX_ACTIVE_LEVELS=2 OMP_TOOL=enabled OMP_TOOL_LIBRARIES="$run/tool.so" \
        timeout -k 5s 30s ./fixture "$test" >"$test-$threads-$trial.trace"
    done
  done
done
python3 "$src/check.py" ./*.trace | tee summary.log
