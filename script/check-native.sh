#!/usr/bin/env bash
# Run on the x86-64 Linux VM. Argument 1 selects Dyninst. Argument 2 selects libomp.
set -euo pipefail
fail() { printf 'ROMP check: %s\n' "$*" >&2; exit 1; }
[[ $# == 2 ]] || fail 'Usage: bash script/check-native.sh DYNINST_PREFIX OPENMP_PREFIX'
[[ $(uname -sm) == 'Linux x86_64' ]] || fail 'Requires x86-64 Linux.'
repo=$(cd "$(dirname "$0")/.." && pwd -P)
dyn=$(cd "$1" && pwd -P) || fail 'Check the Dyninst installation prefix.'
omp=$(cd "$2" && pwd -P) || fail 'Check the OpenMP installation prefix.'
cc=${ROMP_CLANG:-clang}
for tool in cmake "$cc" timeout ldd; do
  command -v "$tool" >/dev/null || fail "Missing tool $tool"
done

# Constrain the legacy find_path/find_library calls to a single Dyninst installation.
locate() {
  local prefix=$1 name=$2 sub
  for sub in include include/dyninst lib lib64 lib/x86_64-linux-gnu; do
    if [[ -f "$prefix/$sub/$name" ]]; then printf '%s\n' "$prefix/$sub/$name"; return; fi
  done
  fail "Missing $name under $prefix"
}
bpatch=$(locate "$dyn" BPatch.h)
symtab=$(locate "$dyn" Symtab.h)
dynapi=$(locate "$dyn" libdyninstAPI.so)
dynrt=$(locate "$dyn" libdyninstAPI_RT.so)
common=$(locate "$dyn" libcommon.so)
instruction=$(locate "$dyn" libinstructionAPI.so)
parse=$(locate "$dyn" libparseAPI.so)
sym=$(locate "$dyn" libsymtabAPI.so)
libomp=$(locate "$omp" libomp.so)
# Some LLVM builds put the two headers in lib/clang/<version>/include.
omp_inc=${ROMP_OMP_INCLUDE:-$omp/include}
if [[ ! -f "$omp_inc/omp-tools.h" && -z ${ROMP_OMP_INCLUDE:-} ]]; then
  candidates=("$omp"/lib/clang/*/include/omp-tools.h)
  [[ ${#candidates[@]} == 1 ]] || fail 'Choose a single ROMP_OMP_INCLUDE directory.'
  omp_inc=$(dirname "${candidates[0]}")
fi
[[ -f "$omp_inc/omp-tools.h" && -f "$omp_inc/omp.h" ]] || fail 'Set ROMP_OMP_INCLUDE to the directory containing omp.h and omp-tools.h.'
root=${ROMP_CHECK_ROOT:-$HOME/.cache/romp}
mkdir -p "$root"
root=$(cd "$root" && pwd -P)
run=$(mktemp -d "$root/run.XXXXXXXX")
echo "ROMP log directory: $run"
exec > >(tee "$run/check.log") 2>&1
trap 'echo "Check stopped at line $LINENO. Inspect $run/check.log" >&2' ERR
printf 'Dyninst %s\nOpenMP %s\n' "$dynapi" "$libomp"
git -C "$repo" rev-parse HEAD || echo 'Source revision unavailable'
"$cc" --version
cmake --version
df -h "$run"
unset LD_PRELOAD OMP_TOOL_LIBRARIES ROMP_REPORT ROMP_WORD_LEVEL
export LD_LIBRARY_PATH="$(dirname "$dynapi"):$(dirname "$dynrt"):$(dirname "$libomp")${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
cmake -S "$repo" -B "$run/build" -DCMAKE_CXX_STANDARD=17 -DCMAKE_BUILD_TYPE=Release \
  -DROMP_BUILD_INSTRUMENT_CLIENT=ON \
  -DCMAKE_INSTALL_PREFIX="$run/install" -DCMAKE_PREFIX_PATH="$dyn;$omp" \
  -DBPATCH_PATH="$(dirname "$bpatch")" -DSYMTAB_PATH="$(dirname "$symtab")" \
  -DOMPT_PATH="$omp_inc" -DDYNINST_LIB="$dynapi" -DCOMMON="$common" \
  -DINSTRUCTION_LIB="$instruction" -DPARSE_LIB="$parse" -DSYMTAB_LIB="$sym"
cmake --build "$run/build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
cmake --install "$run/build"
client="$run/install/bin/InstrumentMain"
export ROMP_PATH="$run/install/lib/libromp.so" DYNINSTAPI_RT_LIB="$dynrt"
[[ -x "$client" && -f "$ROMP_PATH" ]] || fail 'Expected InstrumentMain and libromp.so after install.'
cd "$run"
"$cc" -O0 -g -fopenmp=libomp -I"$omp_inc" -L"$(dirname "$libomp")" \
  -Wl,-rpath,"$(dirname "$libomp")" "$repo/tests/romp-smoke.c" -o smoke
check_lib() {
  local binary=$1 lib=$2 expected=$3 loaded
  ldd "$binary" > "$binary.ldd"
  if grep -q 'not found' "$binary.ldd"; then cat "$binary.ldd"; fail "Missing library for $binary"; fi
  loaded=$(awk -v lib="$lib" 'index($1, lib ".so")==1 && $2=="=>" { print $3; exit }' "$binary.ldd")
  [[ -n "$loaded" && "$loaded" -ef "$expected" ]] || fail "Expected $expected, loaded ${loaded:-nothing} in $binary"
}
check_lib "$client" libdyninstAPI "$dynapi"
check_lib "$client" libsymtabAPI "$sym"
bash "$repo/script/check-library.sh" "$ROMP_PATH"
check_lib ./smoke libomp "$libomp"
if grep -Eq 'lib(gomp|omp|iomp5)\.so' "$client.ldd"; then
  fail 'InstrumentMain links an OpenMP runtime. Check parallel parsing and dependencies.'
fi
export GLOG_logtostderr=1
timeout -k 5s 120s "$client" --program=./smoke
[[ -x smoke.inst ]] || fail 'InstrumentMain did not generate an executable smoke.inst'
check_lib ./smoke.inst libomp "$libomp"
if grep -Eq 'lib(gomp|iomp5)\.so' ./smoke.inst.ldd; then
  fail 'Another OpenMP runtime was loaded alongside the selected libomp.'
fi
export OMP_TOOL=enabled OMP_NUM_THREADS=2 OMP_DYNAMIC=FALSE
for mode in shared disjoint; do
  if timeout -k 5s 30s ./smoke.inst "$mode" > "$mode.log" 2>&1; then
    cat "$mode.log"
  else
    rc=$?; cat "$mode.log"; fail "$mode exited $rc (124 indicates timeout)"
  fi
  grep -Fxq "ROMP_SMOKE_COMPLETED $mode" "$mode.log" || fail "$mode did not finish"
  verdict=$(grep -Eo 'data race (found:|not found)[[:space:]]*$' "$mode.log" | sed 's/[[:space:]]*$//' || true)
  case "$mode" in shared) expected='data race found:' ;; disjoint) expected='data race not found' ;; esac
  [[ "$verdict" == "$expected" ]] || fail "Expected a single '$expected' for $mode"
  echo "PASS $mode"
done
echo 'Both native ROMP smoke checks passed.'
