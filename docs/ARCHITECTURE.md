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

### OpenMP consumer interface

The [P0.3 design](DECISIONS.md#2026-12-25--separate-openmp-event-decoding-from-analysis) starts with a header-only interface under [RompLib/OpenMP/Decoder](../RompLib/OpenMP/Decoder/). The detector still follows the execution path above. No runtime callback delivers these events yet.

- [Types](../RompLib/OpenMP/Decoder/Events/Types.h) distinguish registration coverage, the fidelity of an individual event and diagnostic details. The consumer decides whether to continue its analysis. Callback names identify sources independently of runtime numbers.
- [Host](../RompLib/OpenMP/Decoder/Events/Host.h) and [offload](../RompLib/OpenMP/Decoder/Events/Offload.h) payloads own their values. For example, a chunk carries its start and iteration count. A barrier carries its kind, endpoint and whether it describes the synchronization region or the wait. [EventSink](../RompLib/OpenMP/Decoder/EventSink.h) selects the concrete consumer's `onEvent(context, info, payload)` overload synchronously. Separate calls deliver capabilities, diagnostics and finalization.
- [ExecutionContext](../RompLib/OpenMP/Decoder/Context/ExecutionContext.h) borrows decoder-owned objects for one call. Missing associations are null. A consumer defines `ThreadMetadata`, `TaskMetadata` and `ParallelMetadata` and manages the pointers in the corresponding slots. It can retain IDs and copied fields. It must synchronize access to shared metadata. The decoder will be responsible for assigning unique IDs, ordering delivery per thread and keeping contexts alive.

Run `bash script/check-openmp-events.sh` from the checkout root. It compiles each public header with Clang 19, checks the test's compiler dependencies for runtime headers and runs [two synthetic consumers](../tests/openmp/consumer.cpp). This tests the C++17 interface independently of registration, runtime decoding and race detection.

### OMPT callback registration

[Registration.h](../RompLib/OpenMP/Decoder/OMPT/Registration.h) accepts a runtime lookup function, a `CallbackHandlers` table and an `EventSink`. LLVM 19's `FOREACH_OMPT_EVENT` supplies the callback IDs and exact function pointer types. A compile-time check requires a one-to-one mapping to ROMP callback identities. The code converts each typed handler to the generic OMPT pointer only at the registration call.

During initialization, `registerCallbacks` reports one capability per identity. It preserves the six [registration outcomes](https://www.openmp.org/spec-html/5.2/openmpsu230.html) and reports an unrecognized result as `Unknown` with its raw value in a diagnostic. A missing lookup or setter produces one diagnostic and marks every registration `NotAttempted`. A missing handler skips only that ID and generates a diagnostic because [passing null disables a callback](https://www.openmp.org/spec-html/5.1/openmpsu215.html). The consumer determines whether the reported coverage is sufficient.

Only the [registration test tool](../tests/openmp/registration-tool.cpp) currently supplies handlers. See the [registration matrix](OMPT.md#decoder-registration-coverage) for the scope of this check. Production initialization and the detector are unchanged.

### Historical reference only

The earlier baseline used GCC 11, Clang 14, classic TBB 2020.3, Dyninst 12.0.0 (parallel parsing off) and the `romp-mod` OpenMP fork. See the [VM handoff](PROJECT_STATUS.md) for the current toolchain and missing dependencies.

The thesis (§3.7.2, p. 85) used the [romp-mod LLVM branch](https://github.com/zygyz/llvm-project/tree/romp-mod) for dispatch callbacks and a fix for nondeterministic runtime queries. Dispatch events let ROMP label individual work items. The dynamic chunk-one experiment in §3.8.3 motivates a dedicated dispatch test beyond the two write cases. The historical Dyninst fork addressed relocated line information. Both forks are retained for provenance only.

## Dyninst compatibility

[Dyninst 13.0.0](https://github.com/dyninst/dyninst/releases/tag/v13.0.0) is a deferred candidate. The tagged headers include the BPatch load/store point lookup, instruction and byte-count accessors, binary writer, register read sets and Symtab source mapping used by ROMP. The release changes several Symtab APIs. Header inspection alone cannot establish build or runtime compatibility. The release choice remains open.
