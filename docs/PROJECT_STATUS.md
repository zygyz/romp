# ROMP project status

## P0.3 • LLVM 19 OMPT event decoding • 2026-12-25

**[Design approved](DECISIONS.md#2026-12-25--separate-openmp-event-decoding-from-analysis). Implementation has not started.** Branch `fix/llvm19-ompt-callbacks` starts at fetched `origin/develop` and HEAD `33da587b9b7271fc52ba6ae29237c2fea354227d`. Leave the superseded registration and inquiry attempt in stash `154c251`. This handoff changes documentation only.

**Next action** — present the Phase 1 plan and obtain explicit maintainer authorization before coding. Start with ROMP-owned types and the compile-time consumer interface under `RompLib/OpenMP/`. Then address registration and capabilities, execution context and lifetimes, semantic decoding, the diagnostic consumer and integration validation in that order. Diagnostic mode selection and output format remain open.

**Validation plan** — track all 37 distinct callback IDs in LLVM 19's `FOREACH_OMPT_EVENT` (25 host, 4 device, 4 target and 4 target EMI). Distinguish registration, synthetic tests and observed runtime events in the coverage matrix. Exercise unknown kinds, malformed payloads and unavailable inquiries. Check real fixtures for identities, scheduling, lifetimes, guaranteed endpoint pairs, payloads and inquiry consistency. Include both smoke modes and the [independent diagnostic](../README.md#standalone-ompt-diagnostic). Record device coverage gaps explicitly.

### Legacy baseline at 33da587

On the same Debian 13.8 x86-64 VM with the unpatched LLVM 19.1.7 and library dependencies recorded below, the Release build and export/dependency check **passed**. With the existing detector loaded as the OMPT tool, both uninstrumented smoke cases **failed** before printing `ROMP_SMOKE_COMPLETED`. Both aborted (exit 134) at [Callbacks.cpp:201](../RompLib/src/Callbacks.cpp#L201) on synchronization kind 9 (`ompt_sync_region_barrier_implicit_parallel`). Local logs are in `build/callback-baseline.2bxCneLv/` (`cmake.log`, `build.log`, `disjoint.log`, `shared.log`).

To reproduce the baseline from the checkout root, run the following commands.

```sh
mkdir -p build
run=$(mktemp -d "$PWD/build/callback-baseline.XXXXXXXX")
cmake -S . -B "$run" -DCMAKE_CXX_COMPILER=clang++-19 -DCMAKE_CXX_STANDARD=17 \
  -DCMAKE_BUILD_TYPE=Release -DROMP_BUILD_INSTRUMENT_CLIENT=OFF
cmake --build "$run" --target romp -j4
bash script/check-library.sh "$run/RompLib/libromp.so"
clang-19 -std=c11 -O0 -g -Wall -Wextra -Werror -fopenmp=libomp tests/romp-smoke.c -o "$run/smoke"
for mode in disjoint shared; do
  env -i PATH=/usr/bin:/bin OMP_NUM_THREADS=2 OMP_DYNAMIC=FALSE OMP_TOOL=enabled \
    OMP_TOOL_LIBRARIES="$run/RompLib/libromp.so" timeout 15s "$run/smoke" "$mode"
done
```

**Blocked** — instrumented race verdicts require Dyninst, which is absent. **Not run** — new decoder tests and benchmarks await implementation. The earlier standalone diagnostic below exercises a separate tool.

## P0.2.1 • Diagnostic validation • 2026-12-25

**All five [diagnostic checks](OMPT.md#diagnostic-validation) passed** on `fix/ompt-diagnostic-validation` based on `develop` at `dcf105d72cab70e17beea45b1f6abc335f6f3f74`. The driver verifies direct includes during the actual tool and fixture builds. The analyzer checks registration names and results, explicit task completions, dispatch ownership, and sections and single callbacks. The collector, fixtures, instrumentation client and detector are unchanged.

- Ran `bash script/check-ompt.sh` on the Debian 13 VM with the unpatched LLVM 19.1.7 packages, compile flags, eight cases and five trials at two and four threads recorded below. All 80 processes and 7,310 paired probes passed. Verified both packaged headers, the loaded runtime and source hashes in `~/.cache/romp/ompt.OZXFngnp`. All 15 callbacks registered with result 5. All 110 explicit task IDs matched their completions. Reanalysis of the original 80 P0.1–P0.2 traces passed.
- Before the fixes the regression suite exposed all five gaps. With Python 3.13.5, `python3 tests/ompt/test_validation.py -v` passed all eight tests. The suite rejected 25 corrupted trace variants, two alternate headers and a forwarding wrapper. It accepted all 80 shuffled traces and both conditional registration controls.
- Both uninstrumented smoke modes completed with the C flags below, two threads, dynamic teams off and `OMP_TOOL=disabled`. Full instrumentation remains deferred pending Dyninst and detector callback adaptation. No race verdicts or performance measurements were attempted for this diagnostic-only change.

## Detector library • 2026-12-25

**The [library-only build](../README.md#build-the-detector-library-without-dyninst) passed on the Debian 13 VM without Dyninst, Boost or TBB development packages.** On `feature/romp-library-only` based on fetched `origin/develop` at `4bfee6d05279281ad15173f3ddc739744a9b1e1d`, removed SymtabAPI, the unused source-line reporter and `ROMP_REPORT_LINE` from RompLib. The default build retains the Dyninst client. The six-argument `checkAccess` ABI, callback signatures and detector rules are unchanged.

- Used the VM and unpatched LLVM packages below. After APT simulation, installed Debian glog development and runtime packages 0.6.0-2.1, gflags development and runtime packages 2.2.2-2, `libunwind-dev` 1.8.1-0.1 and `liblzma-dev` 5.8.1-1+deb13u2. No upgrades or removals.
- CMake 3.31.6, Clang++ 19.1.7, C++17, `ROMP_BUILD_INSTRUMENT_CLIENT=OFF`, Release (`-O3 -DNDEBUG -fPIC`), four build jobs. CMake selected `/usr/lib/llvm-19/lib/clang/19/include/omp-tools.h`. The first compile exposed a glog header ordering requirement in CoreUtil.cpp. Restoring `logging.h` before `raw_logging.h` fixed it. Existing format and switch warnings remain.
- Built and staged `libromp.so` with `cmake --install build --prefix "$PWD/build/stage"`. [Binary check](../script/check-library.sh), `readelf -d` and compiler dependency files confirmed the two exported entry points, no unresolved symbols and no Dyninst dependencies. The check rejected test libraries with a missing export, an unresolved function or a synthetic SymtabAPI dependency.
- Both `tests/romp-smoke.c` modes printed completion markers with the new library loaded (`clang-19 -std=c11 -g -O0 -Wall -Wextra -Werror -fopenmp=libomp`, `-Wl,--no-as-needed -lromp`, `OMP_NUM_THREADS=2`, `OMP_DYNAMIC=FALSE`, `OMP_TOOL=disabled`). This checks loading only. The independent OMPT diagnostic passed 80/80 processes with 7,310 paired probes under the settings below. Shell syntax and diff whitespace passed.
- The full instrumentation check remains deferred because Dyninst is absent and LLVM 19 callback handling is pending. No detector verdicts or performance results were measured.

## P0.1–P0.2 • 2026-12-25

**Official LLVM 19 diagnostic passed.** The [migration decision](DECISIONS.md) supersedes the patched baseline plan. See the [compatibility matrix and measurements](OMPT.md) and [VM run instructions](../README.md#standalone-ompt-diagnostic).

### Reproduction record

- Branch `feature/upstream-llvm-ompt` from fetched `develop` at `eedb65a2f297d5a3318096874ab3eaa56991c2be`. Original VM logs and SHA-256 hashes of the submitted diagnostic sources are in `~/.cache/romp/ompt.1szrLDpR`.
- Google Compute Engine, Debian 13.8, Linux 6.12.122+deb13-cloud-amd64, x86-64, four Intel Xeon Platinum 8581C vCPUs, 39 GiB free. GCC/G++ 14.2.0 and CMake 3.31.6 available.
- `libllvm19` was installed. Clang and LLVM OpenMP were missing. Simulated `apt-get -s --no-install-recommends install clang-19 libomp-19-dev` and installed the approved set. APT reported 25.2 MB download, 169 MB additional disk, ten new packages, no conflicts, upgrades or removals, six left unchanged. Dependencies added were `libclang-common-19-dev`, `libclang-cpp19`, `libclang1-19`, `libgc1`, `libobjc-14-dev`, `libobjc4`, `libomp5-19` and `llvm-19-linker-tools`.
- Debian `clang-19`, `libomp-19-dev` and `libomp5-19` are `1:19.1.7-3+b1` with no local patches. `/usr/bin/clang-19` and `/usr/bin/clang++-19` select LLVM 19.1.7 under `/usr/lib/llvm-19/bin`. Clang's include trace selected `omp.h` and `omp-tools.h` from `/usr/lib/llvm-19/lib/clang/19/include`. The linker file `/usr/lib/llvm-19/lib/libomp.so` and the loaded `/lib/x86_64-linux-gnu/libomp.so.5` resolve to `/usr/lib/llvm-19/lib/libomp.so.5`. No other OpenMP runtime appeared in `ldd`. Clang defined `_OPENMP=202011`. The runtime passed `201611` and `LLVM OMP version: 5.0.20140926` to tool startup.
- `bash script/check-ompt.sh` built the tool with Clang++ 19 `-std=c++17 -O2 -shared -fPIC` and the fixture with Clang 19 `-std=c11 -O0 -fopenmp=libomp`, both with `-g -Wall -Wextra -Werror`. Five trials each at `OMP_NUM_THREADS=2` and `4`, `OMP_DYNAMIC=FALSE`, `OMP_MAX_ACTIVE_LEVELS=2`, `OMP_TOOL=enabled` and `OMP_TOOL_LIBRARIES` pointing to the diagnostic. Eight cases per trial covered static, dynamic 1 and 4, guided, auto, constructs, tasks and repeated nesting.

### Results and limits

- **80/80 processes passed.** All 15 callback registrations returned 5. No inconsistency appeared in 7,310 paired synchronous probes, including nested and serialized regions. Asynchronous sampling was outside scope. No task or parallel query returned 1. Task memory returned 0 even for a nonempty final block.
- All 14 ROMP callback declarations matched LLVM 19 typedefs in a separate compile-only check. The detector has incompatible loop, chunk and barrier handling, plus null and ownership risks. The analyzer accepted shuffled rows and rejected altered task IDs, missing chunks and reported overflow. Shell syntax, source hashes and diff whitespace checked.
- The previous research environment reported a race only for shared writes with Dyninst 12.0.0.

### Other outstanding work

- Reevaluate dependence chains in `TaskDependenceGraph::addDependence` and concurrent access to `gDataRaceFound` after compatibility work.
- The legacy CI workflow omits PRs to `develop` and references missing test files. `env_setup.sh` uses site-specific modules. The benchmark configuration has a missing comma after `qs`, and the harness expects external DataRaceBench files.
- [Detailed race reporting](ROADMAP.md#revisit-race-reporting) is deferred until runtime compatibility is established. The proposal covers conflict records, offline source mapping, relocation, accuracy checks and overhead measurements. Documentation links and diff whitespace passed review. No detector code changed.

## Handoff workflow • 2026-12-25

The [handoff skill](../.agents/skills/romp-handoff/SKILL.md) now preserves pending edits, flags conflicts and leaves complete documentation unchanged on repeat runs. Skill validation, path checks and diff whitespace passed.
