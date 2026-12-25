# ROMP architecture

ROMP dynamically detects data races in OpenMP programs on Linux x86-64. CMake builds `InstrumentMain` from `InstrumentClient/` and `libromp.so` from `RompLib/` (target `romp`).

## Execution path

1. **Rewrite.** `InstrumentMain --program=./app` uses Dyninst to load `libromp.so` from `ROMP_PATH` and write `app.inst`. It inserts `checkAccess` before selected loads and stores outside shared libraries, passing the address, byte count, instruction address and flags for x86 LOCK, writes and thread-local storage.
2. **Track OpenMP events.** When `app.inst` runs, the runtime calls `ompt_start_tool`. `RompLib/include/Initialize.h` registers OpenMP Tools (OMPT) callbacks. `RompLib/src/Callbacks.cpp` updates locksets, per-region dependence graphs and task labels. Label segments encode implicit tasks, explicit tasks, worksharing and synchronization phases.
3. **Track memory.** `RompLib.cpp` queries task context and checks each byte by default. `ROMP_WORD_LEVEL=on` advances in four-byte steps. `DataSharing.cpp` classifies storage and filters duplicates. `ShadowMemory.h` maps addresses to `AccessHistory` via a two-level page table.
4. **Detect conflicts.** The hybrid detector in `Core.cpp` compares task labels and searches `TaskDependenceGraph` for happens-before ordering. Unordered accesses to the same location with at least one write are candidates. Common locks, hardware locks, ownership, private storage and reductions can rule out a race. ROMP prunes redundant history records under reader-writer locks.
5. **Report.** Once `gDataRaceFound` is set, later checks return early. OMPT finalization logs a verdict for the observed execution.

## Native build dependencies

See [AGENTS.md](../AGENTS.md) for build commands and [project status](PROJECT_STATUS.md) for verification results.

The [library-only build](../README.md#build-the-detector-library-without-dyninst) uses CMake 3.20+, C++17, glog and the public OMPT header. On Debian, glog also brings in gflags. The application supplies the LLVM OpenMP runtime. The library receives memory events through the six-argument C function `checkAccess` and registers callbacks through `ompt_start_tool`. It has no source-line resolver.

The default build also configures `InstrumentMain`, which requires Dyninst, Boost, TBB, gflags and glog. For instrumentation, set `DYNINSTAPI_RT_LIB` to Dyninst's runtime library and `ROMP_PATH` to the built `libromp.so`.

### Official runtime migration

The first compatibility target is official LLVM 19 on Debian 13. The [standalone diagnostic](../README.md#standalone-ompt-diagnostic) uses the public `omp-tools.h` interface and a Clang OpenMP fixture. It bypasses both CMake targets. The current detector still implements historical callback assumptions. See the [compatibility assessment](OMPT.md) before integrating it.

### Historical reference only

The earlier baseline used GCC 11, Clang 14, classic TBB 2020.3, Dyninst 12.0.0 (parallel parsing off) and the `romp-mod` OpenMP fork. See the [VM handoff](PROJECT_STATUS.md) for the current toolchain and missing dependencies.

The thesis (§3.7.2, p. 85) used the [romp-mod LLVM branch](https://github.com/zygyz/llvm-project/tree/romp-mod) for dispatch callbacks and a fix for nondeterministic runtime queries. Dispatch events let ROMP label individual work items. The dynamic chunk-one experiment in §3.8.3 motivates a dedicated dispatch test beyond the two write cases. The historical Dyninst fork addressed relocated line information. Both forks are retained for provenance only.

## Dyninst compatibility

[Dyninst 13.0.0](https://github.com/dyninst/dyninst/releases/tag/v13.0.0) is a deferred candidate. The tagged headers include the BPatch load/store point lookup, instruction and byte-count accessors, binary writer, register read sets and Symtab source mapping used by ROMP. The release changes several Symtab APIs. Header inspection alone cannot establish build or runtime compatibility. The release choice remains open.
