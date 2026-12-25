#!/usr/bin/env bash
# Check the detector's public entry points and runtime dependencies on Linux.
set -euo pipefail
export LC_ALL=C
fail() { printf 'ROMP library check: %s\n' "$*" >&2; exit 1; }
[[ $# == 1 ]] || fail 'Usage: bash script/check-library.sh path/to/libromp.so'
library=$1

exports=$(nm -D --defined-only "$library")
for symbol in checkAccess ompt_start_tool; do
  grep -Eq " T $symbol$" <<< "$exports" || fail "Missing exported function $symbol"
done

# Check transitive dependencies and relocations as well as direct links.
deps=$(ldd -r "$library" 2>&1) || fail "$deps"
printf '%s\n' "$deps"
if grep -Eq 'not found|undefined symbol:' <<< "$deps"; then
  fail 'Missing dependency or unresolved symbol'
fi
if grep -Eiq 'lib(dyninst[^ ]*|symtabAPI|instructionAPI|parseAPI|patchAPI|stackwalk|pcontrol|common)\.so' <<< "$deps"; then
  fail 'Detector depends on a Dyninst library'
fi
echo 'PASS libromp.so exports checkAccess and ompt_start_tool and loads without Dyninst.'
