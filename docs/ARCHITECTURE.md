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

The [P0.3 design](DECISIONS.md#2026-12-25--separate-openmp-event-decoding-from-analysis) starts with a header-only interface under [RompLib/OpenMP/Decoder](../RompLib/OpenMP/Decoder/). The detector still follows the execution path above. A separate test tool now delivers lifecycle events to a test consumer.

- [Types](../RompLib/OpenMP/Decoder/Events/Types.h) distinguish registration coverage, the fidelity of an individual event and diagnostic details. The consumer decides whether to continue its analysis. Callback names identify sources independently of runtime numbers.
- [Host](../RompLib/OpenMP/Decoder/Events/Host.h) and [offload](../RompLib/OpenMP/Decoder/Events/Offload.h) payloads own their values. For example, a chunk carries its start and iteration count. A barrier carries its kind, endpoint and whether it describes the synchronization region or the wait. [EventSink](../RompLib/OpenMP/Decoder/EventSink.h) selects the concrete consumer's `onEvent(context, info, payload)` overload synchronously. Separate calls deliver capabilities, diagnostics and finalization.
- [ExecutionContext](../RompLib/OpenMP/Decoder/Context/ExecutionContext.h) borrows decoder-owned objects for one call. Missing associations are null. A consumer defines `ThreadMetadata`, `TaskMetadata` and `ParallelMetadata` and manages the pointers in the corresponding slots. It can retain IDs and copied fields. It must synchronize access to shared metadata. The decoder assigns unique IDs, delivers events synchronously on the calling thread and keeps contexts alive during delivery.

Run `bash script/check-openmp-events.sh` from the checkout root. It compiles each public header with Clang 19, checks the test's compiler dependencies for runtime headers and runs [two synthetic consumers](../tests/openmp/consumer.cpp). This tests the C++17 interface independently of registration, runtime decoding and race detection.

### OMPT callback registration

[Registration.h](../RompLib/OpenMP/Decoder/OMPT/Registration.h) accepts a runtime lookup function, a `CallbackHandlers` table and an `EventSink`. LLVM 19's `FOREACH_OMPT_EVENT` supplies the callback IDs and exact function pointer types. A compile-time check requires a one-to-one mapping to ROMP callback identities. The code converts each typed handler to the generic OMPT pointer only at the registration call.

During initialization, `registerCallbacks` reports one capability per identity. It preserves the six [registration outcomes](https://www.openmp.org/spec-html/5.2/openmpsu230.html) and reports an unrecognized result as `Unknown` with its raw value in a diagnostic. A missing lookup or setter produces one diagnostic and marks every registration `NotAttempted`. A missing handler skips only that ID and generates a diagnostic because [passing null disables a callback](https://www.openmp.org/spec-html/5.1/openmpsu215.html). The consumer determines whether the reported coverage is sufficient.

The [registration test tool](../tests/openmp/registration-tool.cpp) counts invocations for the [registration matrix](OMPT.md#decoder-registration-coverage). The [lifecycle test tool](../tests/openmp/lifecycle-tool.cpp) replaces ten of those handlers with lifecycle and synchronization decoding.

### Execution contexts and lifetimes

[LifecycleCallbacks](../RompLib/OpenMP/Decoder/OMPT/LifecycleCallbacks.h) binds one decoder per consumer type for a tool run. Install its typed handlers before registration. The tool must keep the decoder and consumer alive until OMPT finalization. The test tool stores its owner in tool data because C++ static destruction can precede runtime shutdown.

[ContextManager](../RompLib/OpenMP/Decoder/Context/ContextManager.h) uses the pointer member of each runtime data word. It retains no pointer to the word itself. [Identity](../RompLib/OpenMP/Decoder/Context/Identity.h) allocates nonzero thread, task and parallel IDs from independent atomic sequences. Exhaustion leaves the sequence at zero and produces a diagnostic.

| Callbacks | Decoder action |
| --- | --- |
| Thread begin and end | Associate a thread-local pointer with a decoder-owned thread. Release after end delivery or retain an unfinished stack for finalization. |
| Parallel begin and end | Capture the encountering task and requested size. Validate kind and invoker flags at each endpoint. Close the association at end, checking team membership and outstanding tasks. |
| Implicit task | Push a frame holding a region reference and a current task. The first valid participant publishes actual team or league size. End uses the frame even if the runtime supplies null parallel data or zero size. Popping restores enclosing execution, including serialized nesting. |
| Task create | Attach stable storage to the new task. Deliver the creator in `relatedTask` and keep the executing task in `thread->currentTask`. Recover a missing creator only when a successful task inquiry corroborates current execution and no available inquiry contradicts it. |
| Task schedule | Validate both associations before changing execution. A switch updates the current task before delivery. Fulfillment, taskwait completion and cancellation of a discarded task leave the caller's current task intact. Consumers can read the atomic scheduling parent with `load()`. |

Under the [region ownership decision](DECISIONS.md#2026-12-26--reclaim-explicit-task-storage-by-binding-region), [TaskStorage](../RompLib/OpenMP/Decoder/Context/TaskStorage.h) holds stable explicit task contexts indexed by their association pointers. It serializes transitions within a region. Completed and cancelled tasks remain accessible until region destruction. Early fulfillment leaves execution outstanding. Detach waits for late fulfillment. Merged tasks may have no schedule event and do not require a terminal callback.

A registry mutex protects acquiring shared region references, participant registration and closing a region. Ordinary task operations use the retained frame and region-local storage lock. No management lock is held across consumer delivery. The last reference releases the region and its implicit and explicit task records. Missing lifecycle evidence causes a diagnostic and conservative retention. After callbacks stop, finalization drains outstanding ownership and calls the consumer finalizer.

The [LLVM 19 lifecycle fixtures](OMPT.md#decoder-lifecycle-checks) exercise four cases where a callback needs more than the current task alone.

- **Recursive taskloop.** A helper can create siblings on behalf of its creator. The decoder resolves a different creator association against implicit and explicit records in the retained region and requires its ID to match the helper's recorded creator. Region ownership keeps another worker's implicit context alive during delivery.
- **Taskgroup cancellation.** A discarded created or suspended task can have a null next argument or name the still-running caller. The decoder records one cancellation, preserves the supplied next ID and rejects a different next task or repeated terminal event.
- **Host teams.** An initial task with no parallel association uses the root store. An initial task associated with a league joins it by team number. In LLVM 19's runtime team directly inside a league, only rank zero may enter even when the reported size is larger. Accept that single participant only for this runtime scope. Keep the reported size and require full participation for the league and nested user teams.
- **Host target execution.** A helper switching from its implicit task can acquire a target task's owning region through the registry. Its frame retains the owner until it returns to the implicit task. The callback also retains the owner through delivery. The target's `task->parallel` identifies the creation region while `context.parallel` identifies the executing team for scheduling and synchronous probes. Fulfillment outside a team still uses the task's owning region.

[Inquiries](../RompLib/OpenMP/Decoder/OMPT/Inquiries.h) distinguishes missing entry points, absent levels, unavailable information, success and unexpected results. Only result 2 permits reading outputs. Synchronous probes and creator recovery share the same consistency checks. Compare the current task, both parallel associations, rank and team size against maintained execution. The root initial task has callback index 1 and inquiry rank 0 in a team of one. A missing or unavailable parallel inquiry contributes no output fields. A contradictory result produces `InquiryMismatch` and prevents recovery without assigning a task ID.

For both parallel endpoints, conflicting team and league bits or conflicting invoker bits produce `Invalid` fidelity. A missing category or unrecognized bits produce `Incomplete` fidelity unless a conflict is present. The decoder preserves independently decoded fields and reports the raw flags in a `MalformedPayload` diagnostic. Closing a region with incomplete lifetime evidence preserves an `Invalid` event verdict.

### Synchronization decoding

[LifecycleCallbacks](../RompLib/OpenMP/Decoder/OMPT/LifecycleCallbacks.h) binds the shared OMPT signature separately for `sync_region`, `sync_region_wait` and `reduction`. It preserves the callback identity, begin or end endpoint and optional return address. Region and wait callbacks distinguish seven barrier kinds, taskwait and taskgroup. Only the reduction callback accepts the reduction kind. Unknown kinds or endpoints, combined endpoints and incompatible source/kind pairs yield an invalid diagnostic with the raw value and no event.

[ContextManager](../RompLib/OpenMP/Decoder/Context/ContextManager.h) compares runtime associations with the current task and executing frame, which holds both region and task storage through delivery. A matching task in the root scope can have no parallel context. With a frame, missing associations yield `Incomplete` and contradictions yield `Invalid`. The event and diagnostic omit unresolved contexts. Without a frame the consumer receives only a diagnostic.

Final parallel and teams barriers require the frame's own implicit or league initial task and the corresponding team or league. At a final parallel barrier, parallel data must be null at region end and may be null at either wait endpoint. LLVM 19 also supplied null at both end callbacks for teams barriers. The matching task and retained frame establish the region even after parallel end. These events are `Complete`. A supplied empty word is distinct from a null argument. See the [OpenMP 5.2 callback arguments, §19.5.2.13](https://www.openmp.org/spec-html/5.2/openmpsu232.html) and [LLVM 19 checks](OMPT.md#decoder-synchronization-checks).

During a teams reduction or its implementation barrier, LLVM 19 can supply the enclosing league while the primary executes in a runtime team. On a parallel association mismatch, the decoder checks the immediately enclosing frame, league pointer and encountering task. Only this verified case exposes the league in `context.parallel` while `context.task->parallel` retains the executing team's ID. The current frame stays unchanged.

### Historical reference only

The earlier baseline used GCC 11, Clang 14, classic TBB 2020.3, Dyninst 12.0.0 (parallel parsing off) and the `romp-mod` OpenMP fork. See the [VM handoff](PROJECT_STATUS.md) for the current toolchain and missing dependencies.

The thesis (§3.7.2, p. 85) used the [romp-mod LLVM branch](https://github.com/zygyz/llvm-project/tree/romp-mod) for dispatch callbacks and a fix for nondeterministic runtime queries. Dispatch events let ROMP label individual work items. The dynamic chunk-one experiment in §3.8.3 motivates a dedicated dispatch test beyond the two write cases. The historical Dyninst fork addressed relocated line information. Both forks are retained for provenance only.

## Dyninst compatibility

[Dyninst 13.0.0](https://github.com/dyninst/dyninst/releases/tag/v13.0.0) is a deferred candidate. The tagged headers include the BPatch load/store point lookup, instruction and byte-count accessors, binary writer, register read sets and Symtab source mapping used by ROMP. The release changes several Symtab APIs. Header inspection alone cannot establish build or runtime compatibility. The release choice remains open.
