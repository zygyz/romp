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

The native Linux build uses CMake 3.20+, C++17, Boost, glog, gflags, TBB, Dyninst and OMPT-enabled LLVM OpenMP. For instrumentation, set `DYNINSTAPI_RT_LIB` to Dyninst's runtime library and `ROMP_PATH` to the built `libromp.so`.

### Historical reference only

The earlier baseline used GCC 11, Clang 14, classic TBB 2020.3, Dyninst 12.0.0 (parallel parsing off) and the `romp-mod` OpenMP fork. See the [VM handoff](PROJECT_STATUS.md) for the current toolchain and missing dependencies.

The thesis (§3.7.2, p. 85) used the [romp-mod LLVM branch](https://github.com/zygyz/llvm-project/tree/romp-mod) for dispatch callbacks and a fix for nondeterministic runtime queries. Dispatch events let ROMP label individual work items. Before changing the runtime, test those events with `schedule(dynamic, 1)` as in §3.8.3. The two write tests alone cannot verify them.

## Dyninst compatibility

[Dyninst 13.0.0](https://github.com/dyninst/dyninst/releases/tag/v13.0.0) is the upgrade candidate. The tagged headers include the BPatch load/store point lookup, instruction and byte-count accessors, binary writer, register read sets and Symtab source mapping used by ROMP. The release changes several Symtab APIs. Header inspection alone cannot establish build or runtime compatibility. See [the native comparison](../README.md#compare-dyninst-versions).
