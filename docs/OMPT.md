# LLVM 19 OMPT compatibility assessment

**Scope** — Debian 13 CPU runtime, VM run of 2026-12-25. See [project status](PROJECT_STATUS.md) for the exact environment. The standalone tool measures the public interface. The ROMP column below comes from source inspection and a declaration check. No detector changes or detector verdicts are included.

## Reproduce and read the traces

Run [the diagnostic](../README.md#standalone-ompt-diagnostic) from the VM checkout. [check-ompt.sh](../script/check-ompt.sh) creates a new directory under `~/.cache/romp` or `ROMP_CHECK_ROOT`. It records versions, source hashes and include resolution in `environment.log`, checks `fixture.ldd` against the packaged library, and writes one `CASE-THREADS-TRIAL.trace` per process plus `summary.log`. Reanalyze with `python3 tests/ompt/check.py "$run"/*.trace` after setting `run` to the printed directory.

- [tool.cpp](../tests/ompt/tool.cpp) assigns process-local IDs in tool data words. Each writer reserves its own slot using a lock-free atomic counter. Callbacks copy transient values, including chunk fields, before returning. Finalization dumps the buffers. Overflow, missing completion and absent finalization invalidate a trace.
- `support` records the registration result. `event` fields are name, thread ID, parallel ID, task ID, kind or flags, endpoint, two payload words and parallel pointer presence. Endpoints 1/2/3 mean begin/end/beginend. Zero denotes no endpoint. Payloads include requested size, actual size/index, work count, creator/dependence flag, next task or chunk start/length, depending on the event. Section payloads are opaque code addresses, useful only within the process. The extra `parent_query` and `parallel_query` rows contain callback inquiry results in the kind field.
- [fixture.c](../tests/ompt/fixture.c) calls the tool synchronously from application code. Each `sample` records site, callback thread/task IDs, OpenMP team size and rank, then two snapshots in [the analyzer's field order](../tests/ompt/check.py). ID zero means no assigned ID. Presence bits distinguish a null parallel pointer from a supplied word with value zero. Fields from unsuccessful inquiries are placeholders. A missing inquiry entry point is marked −1.
- The analyzer checks process-local lifecycle pairs, scope counts, sorted chunk coverage and query consistency. The coverage checks describe these LLVM 19 fixtures, not portable requirements on every runtime. Compare IDs within a trace and counts across trials. Worker reuse, scheduling decisions and global event order may vary.

## Open validation gaps

Review reproduced five gaps in the submitted diagnostic. A passing run alone cannot establish these properties.

| Check | Reproduced gap | Independent verification for this submission |
| --- | --- | --- |
| Header resolution | The driver traces a separate C preprocessing step. An alternate `omp-tools.h` on `CPLUS_INCLUDE_PATH` went undetected. | Rebuilt with `-H` on the actual Clang++ tool and Clang fixture compilations in a clean environment. Both selected the Debian LLVM 19 headers. |
| Registrations | The analyzer counts names. A failed mutex registration, a substituted name or a duplicate row can pass. | Checked the exact set of 15 names and one result of 5 per name per process. |
| Task completion | Removing every completion still passes. | Compared the multisets of explicit creation and completion IDs. |
| Dispatch ownership | Invalid task or team IDs can pass when chunk ranges are correct. | Matched chunks to implicit worksharing tasks or explicit taskloop tasks in the reported team. |
| Sections and single | Removing all work and dispatch rows in the constructs case still passes. | Checked paired sections and single roles per participant, the executor against the single probe, and one section dispatch per participant. |

The independent callback checks passed on the original 80 traces, a clean rerun and a separately compiled run with header tracing. These checks were performed outside the submitted driver and analyzer. Automating them remains follow-up work. The counts below refer to the original run.

## Measured callbacks

All 15 registrations returned `ompt_set_always` (5) in all 80 processes. A compile-only C++17 check compared the addresses of all 14 declarations in [Callbacks.h](../RompLib/include/Callbacks.h) with their corresponding LLVM 19 callback typedefs using `std::is_same_v`. All matched. The diagnostic also registers `task_dependence` for edges.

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

**Feasible by inspection, blocked in the current build.** The [root CMake file](../CMakeLists.txt) always configures the Dyninst client. [RompLib/CMakeLists.txt](../RompLib/CMakeLists.txt) also requires Symtab headers and links SymtabAPI even with line reporting disabled. Selecting the `romp` target alone cannot remove those configure-time dependencies.

Make the client optional and put source mapping behind a separate build option. Move the Symtab declarations, handle and implementation out of [CoreUtil.h](../RompLib/include/CoreUtil.h), [Initialize.h](../RompLib/include/Initialize.h) and [CoreUtil.cpp](../RompLib/src/CoreUtil.cpp) into an optional translation unit. Exclude it from the unconditional source glob. The handle currently starts null with no assignment found, and the finalization record vector has no evident producer. Keep line reporting disabled until that path is validated. Verify remaining include searches independently, particularly Boost, TBB and gflags, which appear in library CMake without direct library includes. glog is used throughout.

A future library-only check should verify exported `checkAccess` and `ompt_start_tool` symbols and absence of Dyninst dependencies with `ldd`. Binary rewriting still requires Dyninst. Defer chunk-to-label mapping, section identity, barrier ordering, dependence graph completeness, private-storage policy and race accuracy to dedicated correctness work.
