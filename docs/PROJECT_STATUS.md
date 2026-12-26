# ROMP project status

## Submission workflow • 2026-12-26

The [submission skill](../.agents/skills/romp-submit/SKILL.md) requires a reproducible test plan in PR descriptions for changes that go beyond administrative work. The plan gives runnable commands, prerequisites, expected results and the checks actually run. Purely administrative PRs can summarize applicable checks briefly. Reviewed the documentation diff and verified the skill link and Git whitespace checks. The update is ready for review on `docs/romp-submit-test-plan`.

## P0.3 • LLVM 19 OMPT event decoding • 2026-12-25

**Phase 2 implemented for review** on `fix/llvm19-ompt-callbacks` at fetched `origin/develop` `79bda007ca7740dd9bca4059922c0fd5c0328bde`. The [C++17 interface](ARCHITECTURE.md#openmp-consumer-interface) and registration layer implement the first two phases of the [approved design](DECISIONS.md#2026-12-25--separate-openmp-event-decoding-from-analysis). The legacy detector, OMPT entry points, `checkAccess` and instrumentation are unchanged. Leave the superseded attempt in stash `154c251`.

### Phase 2 validation

The [registration layer](ARCHITECTURE.md#ompt-callback-registration) reports one capability for each of 37 callbacks. `NotAttempted` distinguishes missing entry points or handlers from an unrecognized runtime result (`Unknown`). Only test code supplies handlers so far. All checks below used the same Debian 13.8 VM and unpatched LLVM 19.1.7 packages as Phase 1.

- **Synthetic registration passed.** `bash script/check-ompt-registration.sh` used Clang++ 19 with `-std=c++17 -O2 -g -Wall -Wextra -Werror -pedantic -IRompLib`. All IDs passed the seven result cases and the suite checked null lookup, missing setter and missing handler paths. Separate negative compiles rejected a mismatched callback pointer and duplicate identity mapping. G++ 14.2.0 passed the synthetic suite with the Phase 1 sanitizer flags plus `-idirafter /usr/lib/llvm-19/lib/clang/19/include`, `ASAN_OPTIONS=detect_leaks=0` and `UBSAN_OPTIONS=halt_on_error=1`. A second run outside the sandbox tracer passed with leak detection enabled.
- **Runtime registration passed.** The script built a test tool with `-shared -fPIC` and the smoke program with the C flags below. Ran both uninstrumented modes with `OMP_NUM_THREADS=2`, `OMP_DYNAMIC=FALSE`, `OMP_TOOL=enabled` and `OMP_TOOL_LIBRARIES` pointing to that tool. Both processes and 20 additional runs per mode produced the same [registration and invocation counts](OMPT.md#decoder-registration-coverage). LLVM returned Always for 34 IDs and Never for device unload and both target map variants. Seven host IDs fired. Device and target events remain unobserved.
- **Regression checks passed.** The Phase 1 interface test, Release library-only build and export check passed. The independent diagnostic passed 80/80 processes and 7,310 paired probes under the settings below. Logs are in `build/ompt-registration.Jp0WibRp/` and `build/p03-phase2.3rm3NGTd/`. The test tool performs no race analysis. The known legacy callback failure and missing Dyninst remain unresolved. No detector performance path changed.

**Next action** — review Phase 2, then implement runtime context associations, stable ID assignment and lifetime management. Semantic decoding, the diagnostic consumer and integration validation follow. Diagnostic mode selection and output format remain open.

**Remaining validation** — extend the [coverage matrix](OMPT.md#decoder-registration-coverage) with synthetic decoding and observed payloads. Exercise unknown kinds, malformed payloads and unavailable inquiries. Check real fixtures for identities, scheduling, lifetimes, guaranteed endpoint pairs, payloads and inquiry consistency. Record device coverage gaps explicitly.

### Phase 1 validation

The checks ran on the Debian 13.8 x86-64 Google Cloud VM with the unpatched LLVM 19.1.7 and library packages recorded below. Local build and diagnostic logs are under `build/p03-phase1.oQ4kNmRw/`.

- **Directory change verified.** Moved the five headers into [RompLib/OpenMP/Decoder](../RompLib/OpenMP/Decoder/). The dispatch header is now [EventSink.h](../RompLib/OpenMP/Decoder/EventSink.h). All five header contents remained unchanged. The standalone interface test and both two-thread smoke modes with OMPT disabled passed again after the move.
- **Interface passed.** `bash script/check-openmp-events.sh` used Clang++ 19 with C++17, `-Wall -Wextra -Werror -pedantic` and `-O2` for the test. All five headers compiled independently. The test included no OpenMP runtime headers. Two synthetic consumers exercised typed metadata, different creation and scheduling relationships, synchronous delivery, region and wait endpoints, registration results, fidelity, diagnostics, finalization and copied dependence and target mapping lists. A separate compile rejected a raw pointer payload. Comparing the callback names against the installed LLVM 19 header found 37 distinct matches.
- **Sanitizers passed.** Built `tests/openmp/consumer.cpp` with G++ 14.2.0, `-std=c++17 -IRompLib -g -O1 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer`. LeakSanitizer could not inspect threads under the sandbox tracer. Rerunning outside the tracer passed with leak detection enabled.
- **Existing checks passed.** The Release library-only build below and `script/check-library.sh` passed with existing warnings. Both smoke modes printed completion markers at two threads with dynamic teams off, `OMP_TOOL=disabled` and the library linked with `-Wl,--no-as-needed -lromp`. The [independent diagnostic](../README.md#standalone-ompt-diagnostic) passed 80/80 processes and 7,310 paired probes with the original two- and four-thread settings. Neither check delivers runtime events to the new interface.
- **Known failure reproduced.** With `OMP_TOOL=enabled` and the legacy library selected, both uninstrumented modes aborted at synchronization kind 9 as below. Dyninst is absent, so instrumented race verdicts remain blocked. No benchmarks were run because the interface is outside the detector execution path.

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
