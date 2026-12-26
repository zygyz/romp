# LLVM 19 OMPT compatibility assessment

**Scope** — Debian 13 CPU runtime, VM runs of 2026-12-25 and 2026-12-26. See [project status](PROJECT_STATUS.md) for the exact environment. The standalone diagnostic measures the public interface. The [decoder registration test](#decoder-registration-coverage) uses a separate tool. The ROMP column below comes from source inspection and a declaration check. No detector changes or detector verdicts are included.

## Reproduce and read the traces

Run [the diagnostic](../README.md#standalone-ompt-diagnostic) from the VM checkout. [check-ompt.sh](../script/check-ompt.sh) creates a new directory under `~/.cache/romp` or `ROMP_CHECK_ROOT`. It records versions, source hashes and include resolution in `environment.log`, checks `fixture.ldd` against the packaged library, and writes one `CASE-THREADS-TRIAL.trace` per process plus `summary.log`. Reanalyze with `python3 tests/ompt/check.py "$run"/*.trace` after setting `run` to the printed directory.

- [tool.cpp](../tests/ompt/tool.cpp) assigns process-local IDs in tool data words. Each writer reserves its own slot using a lock-free atomic counter. Callbacks copy transient values, including chunk fields, before returning. Finalization dumps the buffers. Overflow, missing completion and absent finalization invalidate a trace.
- `support` records the registration result. `event` fields are name, thread ID, parallel ID, task ID, kind or flags, endpoint, two payload words and parallel pointer presence. Endpoints 1/2/3 mean begin/end/beginend. Zero denotes no endpoint. Payloads include requested size, actual size/index, work count, creator/dependence flag, next task or chunk start/length, depending on the event. Section payloads are opaque code addresses, useful only within the process. The extra `parent_query` and `parallel_query` rows contain callback inquiry results in the kind field.
- [fixture.c](../tests/ompt/fixture.c) calls the tool synchronously from application code. Each `sample` records site, callback thread/task IDs, OpenMP team size and rank, then two snapshots in [the analyzer's field order](../tests/ompt/check.py). ID zero means no assigned ID. Presence bits distinguish a null parallel pointer from a supplied word with value zero. Fields from unsuccessful inquiries are placeholders. A missing inquiry entry point is marked −1.
- The analyzer checks process-local lifecycle pairs, scope counts, sorted chunk coverage and query consistency. The coverage checks describe these LLVM 19 fixtures, not portable requirements on every runtime. Compare IDs within a trace and counts across trials. Worker reuse, scheduling decisions and global event order may vary.

## Diagnostic validation

The driver and analyzer now enforce the five checks identified during [PR #27](https://github.com/zygyz/romp/pull/27). The registration results use public OMPT codes. The required callback set, tied task lifetimes, loop shapes and section counts reflect these Debian LLVM 19 fixtures. Reassess those expectations when changing runtimes or inputs.

| Check | What must hold |
| --- | --- |
| Header resolution | The actual Clang++ and Clang build commands run with `-H`. Their direct includes of `omp-tools.h` and `omp.h` must identify the files under `/usr/lib/llvm-19/lib/clang/19/include`. A wrapper that includes the packaged header indirectly fails. The run directory retains both compiler traces. |
| Registrations | Require exactly one record for each of the 15 registered names. Reject errors (0), never (1), impossible (2) and unknown results. Report sometimes (3) and sometimes paired (4) as conditional, keeping event coverage and scope pairing checks active. Always (5) is unconditional. Mutex and reduction callbacks have registration coverage only in these fixtures. |
| Explicit task completion | Compare the multiset of explicit task IDs at creation with the prior task IDs at `ompt_task_complete`. Every tied leaf task, including an undeferred task, must complete exactly once. |
| Dispatch ownership | Require a known parallel region and a task belonging to it. Worksharing chunks belong to implicit tasks and taskloop chunks to explicit tasks. For each thread and task, the sum of dispatched iteration counts must equal the number of loop body probes. This checks totals, without assigning individual iterations to owners. |
| Sections and single | Each participant must have paired sections and single work scopes. The sole executor must match the single body probe. All others take the non-executor role. Expect one section dispatch per participant, even when there are fewer bodies than threads. |

Run [the regression suite](../tests/ompt/test_validation.py) with `python3 tests/ompt/test_validation.py -v`. It exercises header shadowing and checks rejection of altered traces for the expected reason. Shuffled valid traces and conditional registrations are positive controls. See [project status](PROJECT_STATUS.md) for the latest checks. The measurements below refer to the original baseline run.

## Decoder registration coverage

Run `bash script/check-ompt-registration.sh` on the Debian 13 VM. The [synthetic test](../tests/openmp/registration.cpp) rotates all 37 IDs through the six defined results and one unknown code. It checks the ID and handler for every registration, including callbacks with identical signatures. It also checks missing lookup, setter and handler paths. These tests cover registration only.

The [test tool](../tests/openmp/registration-tool.cpp) uses the same registration code with [typed counters](../tests/openmp/RegistrationProbe.h) and the real LLVM 19 runtime. The table gives results per two-thread smoke process for both `disjoint` and `shared`. Names omit the `ompt_callback_` prefix. Each log row records the runtime ID, callback name, registration result and observed count. These expectations are specific to this runtime and these inputs.

| Family | Callbacks | IDs | Synthetic registration | Runtime registration | Calls per ID |
| --- | --- | ---: | --- | --- | ---: |
| Host | `thread_begin`, `thread_end` | 2 | Passed | Always | 2 |
| Host | `parallel_begin`, `parallel_end` | 2 | Passed | Always | 1 |
| Host | `implicit_task` | 1 | Passed | Always | 6 |
| Host | `sync_region`, `sync_region_wait` | 2 | Passed | Always | 4 |
| Host | `task_create`, `task_schedule`, `dependences`, `task_dependence` | 4 | Passed | Always | 0 |
| Host | `work`, `masked`, `dispatch`, `reduction`, `flush`, `cancel` | 6 | Passed | Always | 0 |
| Host | `lock_init`, `lock_destroy`, `mutex_acquire`, `mutex_acquired`, `mutex_released`, `nest_lock` | 6 | Passed | Always | 0 |
| Host | `control_tool`, `error` | 2 | Passed | Always | 0 |
| Device | `device_initialize`, `device_finalize`, `device_load` | 3 | Passed | Always | 0 |
| Device | `device_unload` | 1 | Passed | Never | 0 |
| Target | `target`, `target_data_op`, `target_submit` | 3 | Passed | Always | 0 |
| Target | `target_map` | 1 | Passed | Never | 0 |
| Target EMI | `target_emi`, `target_data_op_emi`, `target_submit_emi` | 3 | Passed | Always | 0 |
| Target EMI | `target_map_emi` | 1 | Passed | Never | 0 |

The seven observed host IDs accounted for 20 invocations per process. No device or target activity occurred. The handlers count invocations without decoding arguments. Registration results alone cannot establish event fidelity, pairing or offload behavior.

## Decoder lifecycle checks

Run `bash script/check-ompt-lifecycle.sh` on the VM. The [driver](../script/check-ompt-lifecycle.sh) writes logs in a new directory under `build/`. It compiles the [synthetic suite](../tests/openmp/lifecycle.cpp) and a [separate OMPT tool](../tests/openmp/lifecycle-tool.cpp). Seven lifecycle and three synchronization callbacks use the decoder. The other 27 use counters. The driver requires a completion marker and both synchronization and lifecycle summaries from every process.

| Input | Check |
| --- | --- |
| Synthetic sequences | Concurrent ID allocation and exhaustion, migrated untied task, delayed worker cleanup, nested parent completion, combined endpoint, early and late fulfillment, cancellation, merged tasks, root storage, taskwait completion, unavailable inquiries, recovery and contradictory associations. Check delegated creation, reject unrelated creators, incorrect or repeated cancellations, missing participants and foreign ordinary tasks. Hold a borrow across region closure during late fulfillment and target completion. |
| Synthetic inquiry consistency | Vary task identity, the task's parallel association, rank, the separate parallel association and team size independently. Require matching probe and recovery diagnostics, no task allocation on contradiction, and successful recovery for consistent inquiries. Check absent, invalid and unavailable results. |
| Synthetic parallel flags | Check both endpoints with valid, missing, conflicting and unrecognized bits. Assert raw flags, decoded fields, fidelity and reclamation. Check that missing participants cannot downgrade an invalid end to incomplete. |
| [Nested fixture](../tests/ompt/fixture.c) | Restore the enclosing task after active and serialized regions. Check 192 regions and 482 or 546 application probes per process at two or four threads. |
| Tasks fixture | Check 11 explicit tasks, 11 completions, 22 switches and 39 probes. |
| [Task lifetime fixture](../tests/openmp/task-lifetimes.c) | Exercise nested children, untied and undeferred execution, early fulfillment, dependence chains and concurrent creation. Check 133 tasks plus the requested independent tasks and 137 probes. |
| [Recursive taskloop](../tests/openmp/lifecycle-cases.c) | With grainsize 1 and 1,024 iterations, require a creator different from the current task at least once. Check all 1,024 probes and 1,087 or 1,055 creations with matching completions at two or four threads on this LLVM build. |
| Cancelled taskgroup | Enable `OMP_CANCELLATION`. Require eight cancellations, at least one discarded task naming the caller as next, and a valid caller probe after the group. Scheduling can change the number discarded. |
| Host teams | Run two leagues of two teams with thread limits 1 and 2. Check four league initial tasks, eight regions, four nested parallel probes and two restored root probes. |
| Host target | Run `target nowait` with a mapped value and a taskwait. Verify the target executes on a different team, its scheduling parent differs from its creator, both probes match inquiries, and the task completes. No offload device is required or tested. |
| [Smoke fixture](../tests/romp-smoke.c) | Check two-thread completion in both modes with the lifecycle tool. No binary rewriting or race analysis occurs. |

The summary reports per-process synchronous probes, parallel regions, task creations, completion statuses, switches and peak retained task count. It also counts creations on behalf of another task (`delegated`), cancellations, never-started tasks discarded with a supplied next task, league initial tasks and probes on target helpers. The test checks allocation and reclamation totals at finalization. The million-task case exercises the memory cost of region ownership. The peak counts objects. A separate [peak RSS measurement](PROJECT_STATUS.md#phase-3-peak-resident-memory) compares the revised lifecycle tool against an empty probe with OMPT disabled. A native untied task may stay on one thread. Migration and late fulfillment have synthetic coverage in this driver.

## Decoder synchronization checks

The lifecycle driver includes Phase 4A. LLVM 19.1.7 returned `Always` for all three registrations in the [lifecycle tool](../tests/openmp/lifecycle-tool.cpp). Each thread tracks its executing regions from implicit task callbacks. A stack verifies that each wait occurs inside its matching region and that endpoints agree on source, kind, task and executing region. The `root-sync` fixture checks taskwait and taskgroup with two child tasks and no parallel region. The observer accepts an absent parallel context only with an empty region stack and an unbound task. The driver checks totals per fixture, including both smoke modes.

The synthetic suite checks both endpoints of every barrier, taskwait and taskgroup for both phases, plus reduction begin and end. It verifies context IDs, code addresses, fidelity and diagnostics. A worker finishes its kind-9 wait and region after parallel end. Negative cases include a parallel barrier at the root, a teams barrier in an ordinary team, barriers in explicit tasks and a supplied parallel data word at kind-9 region end. League association tests reject user-created teams, unrelated pointers and taskwait callbacks.

The [Phase 4A run](PROJECT_STATUS.md#phase-4a-validation) produced these completed pairs across 153 processes. The two deprecated barrier kinds (1 and 2) had synthetic coverage only.

| LLVM synchronization kind | Region pairs | Wait pairs |
| --- | ---: | ---: |
| Explicit barrier (3) | 30 | 30 |
| Implementation barrier (4) | 150 | 150 |
| Taskwait (5) | 30 | 30 |
| Taskgroup (6) | 40 | 40 |
| Implicit workshare barrier (8) | 248 | 248 |
| Implicit parallel barrier (9) | 2,032 | 2,032 |
| Teams barrier (10) | 160 | 160 |

The [reduction fixtures](../tests/openmp/lifecycle-cases.c) check the sum of 1 through 100 and the number of participating teams. The default method emitted zero reduction callbacks. All 110 observed reduction pairs came from `reduction` (kind 7), which carries no wait phase.

| Input | `KMP_FORCE_REDUCTION=critical` pairs | `KMP_FORCE_REDUCTION=tree` pairs | Implementation barriers |
| --- | ---: | ---: | --- |
| `reduction` with parallel for | 30 | 20 | One per thread with tree |
| `teams-reduction` with teams and teams distribute | 40 | 20 | One per team per construct with all three methods |

LLVM 19 supplied the league for implementation barriers and reductions in the runtime teams. A separate `teams distribute parallel for` check with critical reduction named the league at reduction begin and the runtime team at end. The observer checks the supplied league against the enclosing region and pairs endpoints by executing team and task.

## Measured callbacks

In the independent diagnostic, all 15 registrations returned `ompt_set_always` (5) in all 80 processes. A compile-only C++17 check compared the addresses of all 14 declarations in [Callbacks.h](../RompLib/include/Callbacks.h) with their corresponding LLVM 19 callback typedefs using `std::is_same_v`. All matched. The diagnostic also registers `task_dependence` for edges.

| Callback | Total invocations across 80 processes |
| --- | --- |
| Thread begin / end | 250 / 250 |
| Parallel begin / end | 1,990 / 1,990, including 1,280 serialized pairs |
| Implicit task | 80 initial pairs and 3,090 other pairs |
| Work / dispatch / sync region | 500 / 865 / 3,900 |
| Task create / schedule | 110 / 220, including 10 undeferred creations and 110 completions |
| Dependences / task dependence | 20 lists / 10 edges |
| Mutex acquired / released / reduction | 0 / 0 / 0, registration only |

Each loop uses 32 zero-based unit-stride iterations. All chunk ranges covered the domain exactly once after sorting by start. The table shows dispatches **per run**. The guided and auto counts are observations for this build.

| Fixture | Work callback kind | Dispatch kind | 2 threads | 4 threads |
| --- | --- | --- | ---: | ---: |
| Static | `ompt_work_loop_static` | `ompt_dispatch_ws_loop_chunk` | 2 × 16 | 4 × 8 |
| Dynamic, 1 | `ompt_work_loop_dynamic` | same | 32 × 1 | 32 × 1 |
| Dynamic, 4 | `ompt_work_loop_dynamic` | same | 8 × 4 | 8 × 4 |
| Guided, 1 | `ompt_work_loop_guided` | same | 13 chunks | 21 chunks |
| Auto | `ompt_work_loop_guided` | same | 12 chunks | 19 chunks |
| Taskloop, grainsize 4 | `ompt_work_taskloop` | `ompt_dispatch_taskloop_chunk` | 8 × 4 | 8 × 4 |

The run contained 755 worksharing chunks, 80 taskloop chunks and 30 section dispatches. We saw no `ompt_dispatch_iteration`, `ompt_work_loop_other`, generic loop or combined beginend event. An absent kind may still be supported for other inputs.

## Synchronous inquiry consistency

The [OpenMP 5.2 inquiry contracts](https://www.openmp.org/spec-html/5.2/openmpsu233.html) distinguish an absent level (0), an existing level with unavailable information (1) and available information (2). Only 2 permits consuming task or parallel outputs.

| Application inquiry | 0 | 1 | 2 |
| --- | ---: | ---: | ---: |
| `ompt_get_task_info(0)` | 0 | 0 | 14,620 |
| `ompt_get_task_info(1)` | 1,600 | 0 | 13,020 |
| `ompt_get_parallel_info(0)` | 0 | 0 | 14,620 |
| `ompt_get_parallel_info(1)` | 1,600 | 0 | 13,020 |

All 7,310 paired probes agreed within each pair. Current task and team IDs, thread ID, team size, rank and available ancestor identities matched the callback model and OpenMP application context. The 1,600 absent ancestors for each query were in initial-task code. Separately, all 5,080 parent queries at non-initial implicit begins and primary ends and 20 parallel queries during dependence callbacks returned 2 with the expected IDs.

For each implicit task, use the encountering task from parallel begin as the parent. For the tied leaf tasks tested here, the execution ancestor was the suspended task from the schedule callback. It differed from the creator in 58 of 110 switches into explicit tasks. A task ancestor and an enclosing parallel region can be at different depths.

[Vladimir Indic and coauthors](https://link.springer.com/chapter/10.1007/978-3-031-15922-0_8) studied introspection during runtime transitions, including asynchronous sampling of nested serialized regions. Each nested trial repeated 32 outer forks and joins, each with an active two-thread inner team. Both inner threads entered two nested `if(0)` regions. We checked inside each level and after unwinding. **No inconsistency was observed at these synchronous sites.** The fixture models calls from `checkAccess` without binary rewriting. It does not interrupt runtime updates with signals or establish a general fix.

`ompt_get_task_memory` has a different contract. The return indicates whether more blocks follow. [LLVM 19.1.7](https://github.com/llvm/llvm-project/blob/llvmorg-19.1.7/openmp/runtime/src/ompt-specific.cpp#L430-L447) exposes at most block zero. All 14,620 calls returned 0. The producer, consumer and undeferred task each had 368 bytes, taskloop tasks had 400 bytes, and initial and implicit tasks had zero bytes. The diagnostic reads an address only for a nonzero size and records only its presence. These sizes describe runtime allocations for this fixture.

## Compatibility matrix

The main event handlers are in [Callbacks.cpp](../RompLib/src/Callbacks.cpp). Risks below describe paths in the existing code, without claiming a reproduced detector crash.

| Area and evidence | Existing ROMP behavior | Required interface work |
| --- | --- | --- |
| Registration and lookups | [Initialize.h](../RompLib/include/Initialize.h) only reports `ompt_set_never` and assumes lookups succeed. [RompLib.cpp](../RompLib/src/RompLib.cpp) copies uninitialized start-tool data. | Zero-initialize tool data, validate function pointers, distinguish registration outcomes and define required capabilities. |
| Initial task begin and end | Both carry the initial flag. ROMP tests equality and allocates at both endpoints, overwriting the first object. Initial parallel data was present with ID zero. | Test flag bits and endpoints separately. Allow missing enclosing data. Release owned state once. |
| Thread lifecycle | Begin writes type then pointer into the same union. [TaskInfoQuery.cpp](../RompLib/src/TaskInfoQuery.cpp) reads both. End deletes only when the pointer is null. | Store type inside the owned thread object, use one union member, pair allocation with deletion and release pthread attributes. |
| Parallel and implicit task lifetimes | Non-initial implicit ends supplied null parallel data. Worker ends reported size zero, primary ends retained team size. Parallel end can precede worker cleanup. ROMP infers end from size/index and deletes region state at parallel end. | Use endpoint and actual team size. Guard parent data and preserve identity until last use. Audit task pointers retained by [Core.cpp](../RompLib/src/Core.cpp) and access histories after deletion, and explicit task objects with no evident reclamation. |
| Work kinds 10–13 | ROMP handles the generic loop. An unexpected work kind falls through and replaces the label with null. Workshare and distribute explicitly abort. | Recognize schedule-specific loops and handle unsupported kinds without corrupting state. Cover scope and combined endpoints separately. |
| Dispatch kinds 3 and 4 | The chunk cases are commented out. Both observed kinds hit the fatal default. Distribute chunks are also unhandled. | Decode the tagged payload and copy chunk fields immediately. Keep taskloop and worksharing distinct. Defer label semantics. |
| Sections and single | Existing work cases match. Each run executed two sections but emitted one section dispatch per thread with the same code address within that run. [Label.cpp](../RompLib/src/Label.cpp) uses that pointer as an ID. | Do not assume distinct section identities or infer body counts from dispatches. Preserve executor and other single endpoints. |
| Barrier and wait kinds | Explicit barriers (30 pairs), taskwait (10) and taskgroup (10) have cases. `ompt_sync_region_barrier_implicit_workshare` (90) and `ompt_sync_region_barrier_implicit_parallel` (1,810) hit the fatal default. Parallel barrier ends had null parallel data. | Handle both implicit kinds and nullable ends. Review teams barriers and reduction fallthrough before extending coverage. |
| Task creation and dependences | Explicit and undeferred flags, switch and completion have cases. The producer's `out` appeared as `inout` (3), followed by `in` (1). The dependence handler dereferences the parallel data word before checking its payload. | Guard both levels. Distinguish creator from scheduling ancestor. Other task statuses such as `ompt_taskwait_complete` and newer dependence kinds remain untested. |
| Task and parallel inquiries | ROMP correctly gates on 2 but collapses 0 and 1 into failure. Some callers abort. `checkAccess` dereferences task and frame pointers before all guards. Initial exit frame was null. | Preserve the three outcomes, check data, payload and frame individually, and define safe handling for unavailable context. |
| Task memory | Both wrappers test for 1 as success. `checkAccess` ignores that boolean and [DataSharing.cpp](../RompLib/src/DataSharing.cpp) uses the address even without a size guard. Its upper bound is inclusive. | Represent range validity separately from continuation, skip unspecified addresses and use overflow-safe half-open containment. |

## Can the detector library build without Dyninst?

**Yes.** The [library-only build](../README.md#build-the-detector-library-without-dyninst) skips `InstrumentClient` at configure time. [RompLib](../RompLib/CMakeLists.txt) no longer includes Symtab headers or links SymtabAPI. The [library check](../script/check-library.sh) verifies both entry points and inspects the loaded dependencies. See the [VM results](PROJECT_STATUS.md).

Binary rewriting still requires Dyninst. The build check leaves callback compatibility, chunk-to-label mapping, section identity, barrier ordering, dependence graph completeness, private-storage policy and race accuracy open.
