# ROMP project status

## Two-agent workflow • 2026-12-26

On `feature/two-agent-workflow` from fetched `develop` at `f4c1dacbddd191cddbcc07828a8524e6e17ea586`, the [documentation index](README.md) links the [manual workflow](AGENT_WORKFLOW.md) and [milestone formats](milestones/README.md). The four existing skills share these rules with the new [repair skill](../.agents/skills/romp-fix/SKILL.md). No historical milestone records were generated.

**Local validation passed.** On the Debian 13 VM, the bundled skill-creator validator accepted all five skills. Codex CLI 0.180.0 returned all five enabled repository skills via `skills/list` with a temporary Codex home. Checked local links, paths and diff whitespace. A disposable clone with Git 2.47.3 confirmed that the candidate inventory detects tracked and untracked edits, mode changes and renames at the same HEAD and stays stable across review-only edits. Unrelated staged and unstaged diffs were preserved.

**Next action** — maintainer review of the workflow diff. Walked through all 16 requested scenarios manually. Role boundaries rely on sequential sessions following instructions. Live two-session use and GitHub submission remain untested. No runtime or build changes, so native tests and benchmarks were skipped.

## Submission workflow • 2026-12-26

The [submission skill](../.agents/skills/romp-submit/SKILL.md) requires a reproducible test plan in PR descriptions for changes that go beyond administrative work. The plan gives runnable commands, prerequisites, expected results and the checks actually run. Purely administrative PRs can summarize applicable checks briefly. Reviewed the documentation diff and verified the skill link and Git whitespace checks. [PR #37](https://github.com/zygyz/romp/pull/37) merged this update at `4630c39`.

## P0.3 • LLVM 19 OMPT event decoding • 2026-12-26

**Phases 1–3 merged.** [PR #34](https://github.com/zygyz/romp/pull/34) merged Phases 1 and 2 at `ebca092`. [PR #35](https://github.com/zygyz/romp/pull/35) merged Phase 3 (`9b7e296`) at `8193bcd`, including four P1 and two P2 review fixes. The [seven lifecycle handlers](ARCHITECTURE.md#execution-contexts-and-lifetimes) now handle recursive taskloop creators, discarded task cancellation, league initial tasks and target execution on LLVM helper threads. Only a test tool installs these handlers. Legacy detector code, `checkAccess`, callback signatures and Dyninst argument order are unchanged. Stash `154c251` remains untouched.

**Phase 4A merged.** [PR #39](https://github.com/zygyz/romp/pull/39) merged `feature/ompt-sync-decoding` (`7abf06b`, based on `ceb21ce9214be6001013cbd464ee8988ddc1f0e5`) at `f4c1dac`. The lifecycle tool decodes `sync_region`, `sync_region_wait` and `reduction`. The [decoder](ARCHITECTURE.md#synchronization-decoding) now verifies league associations during teams reductions and diagnoses contradictory barrier contexts. The test observer accepts root taskwait and taskgroup. No detector or task reclamation changes.

**Open work** — investigate the two pre-existing lifecycle failures below separately. The [proposed Phase 4B](ROADMAP.md#p03-phase-4a--synchronization-decoding) covers worksharing, dispatch and masked regions. Diagnostic mode selection and output format remain open.

### Phase 4A validation

On the Debian 13.8 x86-64 Google Cloud VM with the unpatched LLVM 19.1.7 packages and Phase 3 compile flags below, ran these commands from the checkout root. The [synchronization checks](OMPT.md#decoder-synchronization-checks) extend the lifecycle driver. The original Phase 3 thread settings apply, with additional critical and tree reduction runs.

| Command | Result |
| --- | --- |
| `bash script/check-openmp-events.sh` | Interface passed. |
| `bash script/check-ompt-registration.sh` | Synthetic registration and both two-thread smoke modes passed. |
| `bash script/check-ompt-lifecycle.sh` | Synthetic checks and 153/153 native processes passed. Five trials at two and four threads for each of 15 inputs, both two-thread smoke modes and the four-thread million-task run. Verified 2,690 synchronization region pairs, 2,690 wait pairs and 110 reduction pairs. |
| `bash script/check-ompt.sh` | Independent diagnostic passed 80/80 processes with 7,310 paired probes. |

**Review regressions.** The new root and teams fixtures aborted with the reviewed tool. The synthetic suite also failed on the root parallel barrier. The original review cases now pass 60/60 teams reductions and 20/20 root waits and groups, previously all aborted. All 50 controls passed. The same 130 runs passed with the base tool and with OMPT disabled. The four malformed barrier cases now each produce one diagnostic and invalid fidelity. The delayed worker still retains matching task and region IDs after parallel end. An extra four-thread `teams distribute parallel for` reduction passed five runs each with default, critical and tree methods.

VM logs are in `build/ompt-lifecycle.cCa1zIfD/`, `build/ompt-registration.QgbynbN0/` and `build/phase4a-review-fixes.KwmdP8O1/` (also `ROMP_CHECK_ROOT`). Original review inputs are in `build/review-4a.Z95P9drC/`. The Release library-only build and export check passed with existing warnings. G++ 14.2.0 with the Phase 3 address and undefined behavior sanitizer flags passed the synthetic suite with leak detection outside the sandbox tracer. Detector benchmarks were skipped because only the test tool uses these handlers. Missing Dyninst and the [legacy kind-9 failure](#legacy-baseline-at-33da587) still block instrumented verdicts.

**Delayed implicit task rank mismatch.** A four-thread parallel region followed by `teams num_teams(2) thread_limit(2)` with both bodies empty aborted 5/5 times on both the base and revised tools. The same issue occurred with reductions. LLVM 19 reported index 1 at delayed implicit task end for workers that entered with index 2 or 3. The task associations still matched. The existing rank check reports `ConflictingContext` and leaves the frame open. See `transition.c` and `transitions.trace` in the review fixes directory. Used the lifecycle C flags, four threads and the driver's environment.

**Intermittent target failure.** During development `cases-target-4-4.log` in `build/ompt-lifecycle.ihGzxY9v/` reported `IncompleteLifetime` at finalization. Alternating 150 four-thread `cases target` runs per build with the driver's environment reproduced it twice with the pre-Phase 4A tool (`OmW6DD3O`) and twice with the development tool (`ihGzxY9v`). A temporary diagnostic build found one initial thread with one frame still present in both failures across 250 further runs. The cause remains unresolved. The driver still fails on any lifecycle diagnostic.

### Phase 4A baseline

All four checks **passed** on clean `develop` at `4630c390a05047ce6ec4c370263e70af7e0d5415` on the Debian 13.8 x86-64 Google Cloud VM. Run from the checkout root with the unpatched LLVM 19.1.7 packages and default script settings documented below.

| Command | Verified result before Phase 4A |
| --- | --- |
| `bash script/check-openmp-events.sh` | Interface checks passed. |
| `bash script/check-ompt-registration.sh` | Synthetic registration and both two-thread smoke modes passed. |
| `bash script/check-ompt-lifecycle.sh` | Synthetic checks and 73/73 native processes passed, including the four-thread million-task fixture. |
| `bash script/check-ompt.sh` | Independent diagnostic passed 80/80 traces at two and four threads with 7,310 paired probes. |

Local baseline logs are in `build/ompt-lifecycle.OmW6DD3O/` and `build/develop-review.SI9PV6HI/` (the diagnostic used this directory as `ROMP_CHECK_ROOT`). The [Phase 3 RSS measurements](#phase-3-peak-resident-memory) predate this rerun.

### Phase 3 validation

On the Debian 13.8 Google Cloud VM with the unpatched LLVM 19.1.7 and library dependencies recorded below, ran `bash script/check-ompt-lifecycle.sh`. [Fixture and check details](OMPT.md#decoder-lifecycle-checks). Phase 3 review logs are in `build/ompt-lifecycle.JPiL6D9w/`. The P2 review reproductions, regression logs and sanitizer build script are in `build/p03-fidelity.hLmgEnDi/`. Earlier P1 logs are in `build/p03-fixes.qq7zSs5O/`.

- **Both P2 regressions reproduced and resolved.** The original review harness confirmed a contradictory creator recovery and complete fidelity for conflicting flags. Both new synthetic checks failed before the fixes. Probes and creator recovery now share a consistency check. Rejected recovery leaves the task slot empty. Parallel begin and end preserve valid fields, diagnose raw flags and distinguish incomplete information from invalid combinations. The review harness and extended synthetic suite confirmed both fixes. These malformed inputs were injected synthetically.

- **Four review regressions reproduced and resolved.** With two threads the original four review cases failed 20/20 times before the fixes and passed 20/20 afterward. Both controls passed 20/20 each with the independent diagnostic or OMPT disabled. All four new probe fixtures also failed against the original lifecycle tool. During development they passed 50 trials each at two and four threads with cancellation enabled (400 processes).
- **Synthetic and 73 native processes passed.** Clang++ 19 with `-std=c++17 -O2 -pedantic -IRompLib -pthread` and `-shared -fPIC` for the tool. Clang 19 with `-std=c11 -O0 -fopenmp=libomp`. Both used `-g -Wall -Wextra -Werror`. Five trials each of nested, tasks, 1,000 independent tasks and the four new cases at two and four threads, both two-thread smoke modes and one four-thread million-task run. Dynamic teams disabled, maximum active levels 2, tool enabled, cancellation enabled only for the taskgroup case. Across all runs, 17,367 probes, 2,074 parallel regions, 1,022,373 task creations, 1,022,293 completions and 80 cancellations. The observer counted 10,415 creations on behalf of another task, 64 discarded tasks, 40 league initial tasks and 10 target helper probes. All tracked allocation and reclamation totals matched at finalization.
- **Memory tradeoff.** The large run completed 1,000,133 explicit tasks and retained up to 1,000,000 task records. Storage grows with tasks created in live regions. Root and uncertain associations can persist until finalization. See the peak memory measurements below. Detector performance remains unmeasured.
- **Sanitizers.** G++ 14.2.0 with `-std=c++17 -O1 -g -Wall -Wextra -Werror -pedantic -IRompLib -idirafter /usr/lib/llvm-19/lib/clang/19/include -pthread -fno-omit-frame-pointer`. With `-fsanitize=address,undefined` the synthetic suite, all four new fixtures and the 1,000-task stress fixture passed. Native runs used four threads, dynamic teams disabled, maximum active levels 2 and cancellation enabled. Each used a Clang 19 C object linked by G++ against LLVM 19 libomp with a sanitized shared test tool. All six checks passed with leak detection outside the sandbox tracer, which prevented leak checks in the earlier run.
- **Native ThreadSanitizer inconclusive.** The synthetic suite passed with `-fsanitize=thread`. The pre-fix native stress test stopped at a mutex initialization/lock report inside `libomp.so.5` (offsets `0xbc761` and `0xc0048`, exit 66). The same report occurred in three controls linked without the decoder using an empty probe and `OMP_TOOL=disabled`. No suppression was applied. Native race freedom remains unverified.
- **Regression checks passed.** Phase 1 interface and Phase 2 registration scripts, the independent diagnostic (80/80 processes and 7,310 paired probes), Release library-only build and export check passed. The legacy kind-9 failure below is unchanged. Dyninst is absent. Instrumented verdicts and physical device execution remain untested. The host target fixture tests lifecycle callbacks only.

### Phase 3 peak resident memory

After the P1 fixes on the same VM, measured the [task lifetime fixture](../tests/openmp/task-lifetimes.c) with GNU `/usr/bin/time -f %M` in KiB. Each row uses five pairs of fresh processes in alternating order, four threads, dynamic teams disabled and maximum active levels 2. Both modes used byte-identical copies of the Clang 19 `stress` executable from `build/ompt-lifecycle.K3PkQ1J5/`. The baseline loaded an empty C `probe` in place of `tool.so` with `OMP_TOOL=disabled`. The enabled run loaded the revised lifecycle tool. All 30 processes passed the fixture checks. The extra column subtracts the two medians.

| Independent tasks | Baseline peak RSS | Lifecycle peak RSS | Extra peak RSS |
| ---: | ---: | ---: | ---: |
| 100,000 | 3.60 MiB | 17.64 MiB | 14.04 MiB |
| 500,000 | 3.55 MiB | 64.15 MiB | 60.60 MiB |
| 1,000,000 | 3.53 MiB | 123.17 MiB | 119.64 MiB |

For one million independent tasks, paired differences ranged from 119.44 to 119.79 MiB. The difference of medians was 122,516 KiB, about 125 bytes per retained task including runtime, tool and allocation overhead. Each run also executed 133 setup tasks. The test excludes detector metadata, access histories and binary rewriting. Local measurements and the rerun script are in `build/p03-fixes.qq7zSs5O/rss/`. The pre-fix comparison measured 119.70 MiB extra at one million tasks (`build/p03-rss.BMe5eRyN/`).

### Phase 2 validation

The [registration layer](ARCHITECTURE.md#ompt-callback-registration) reports one capability for each of 37 callbacks. `NotAttempted` distinguishes missing entry points or handlers from an unrecognized runtime result (`Unknown`). All checks below used the same Debian 13.8 VM and unpatched LLVM 19.1.7 packages as Phase 1.

- **Synthetic registration passed.** `bash script/check-ompt-registration.sh` used Clang++ 19 with `-std=c++17 -O2 -g -Wall -Wextra -Werror -pedantic -IRompLib`. All IDs passed the seven result cases and the suite checked null lookup, missing setter and missing handler paths. Separate negative compiles rejected a mismatched callback pointer and duplicate identity mapping. G++ 14.2.0 passed the synthetic suite with the Phase 1 sanitizer flags plus `-idirafter /usr/lib/llvm-19/lib/clang/19/include`, `ASAN_OPTIONS=detect_leaks=0` and `UBSAN_OPTIONS=halt_on_error=1`. A second run outside the sandbox tracer passed with leak detection enabled.
- **Runtime registration passed.** The script built a test tool with `-shared -fPIC` and the smoke program with the C flags below. Ran both uninstrumented modes with `OMP_NUM_THREADS=2`, `OMP_DYNAMIC=FALSE`, `OMP_TOOL=enabled` and `OMP_TOOL_LIBRARIES` pointing to that tool. Both processes and 20 additional runs per mode produced the same [registration and invocation counts](OMPT.md#decoder-registration-coverage). LLVM returned Always for 34 IDs and Never for device unload and both target map variants. Seven host IDs fired. Device and target events remain unobserved.
- **Regression checks passed.** The Phase 1 interface test, Release library-only build and export check passed. The independent diagnostic passed 80/80 processes and 7,310 paired probes under the settings below. Logs are in `build/ompt-registration.Jp0WibRp/` and `build/p03-phase2.3rm3NGTd/`. The test tool performs no race analysis. The known legacy callback failure and missing Dyninst remain unresolved. No detector performance path changed.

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
