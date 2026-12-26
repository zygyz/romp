# Proposed modernization roadmap

Follow the [official LLVM decision](DECISIONS.md) and record evidence in [project status](PROJECT_STATUS.md). The former fork-first baseline sequence is superseded.

1. **P0.1 — Establish the official environment.** Confirm Debian 13 LLVM 19 packages, header selection and runtime resolution on the Google Cloud VM.
2. **P0.2 — Characterize public OMPT.** Run an independent tool with repeated two- and four-thread fixtures. Map registrations, events, payloads, lifetimes and synchronous query results to ROMP's assumptions. Separate observed behavior from untested features.
3. **P0.3 — Decode and validate LLVM 19 OMPT events.** Follow the [approved architecture](DECISIONS.md#2026-12-25--separate-openmp-event-decoding-from-analysis). Validate the online decoder with a diagnostic consumer before migrating the detector. Preserve the instrumentation ABI and detector rules. Evaluate released Dyninst separately with parallel parsing disabled. Verify both instrumented smoke verdicts before claiming end-to-end compatibility.
4. **Reevaluate correctness.** Pair racy and synchronized examples for worksharing, locks, barriers, task dependences, taskwait and taskgroup. Audit dependence chains, shared flags, lifetimes and pruning. Measure false positives and negatives on a pinned DataRaceBench subset across thread counts.
5. **Measure overhead.** Repair benchmark scripts. Compare native and instrumented OmpSCR runs with fixed inputs, tracking elapsed time, peak memory and accuracy. Revisit packaging after native validation.

## P0.3 Phase 4A — Synchronization decoding

Start with the three synchronization callbacks in the [lifecycle test tool](../tests/openmp/lifecycle-tool.cpp). The [LLVM 19 diagnostic](OMPT.md) observed implicit workshare and parallel barriers, including parallel barrier ends with null parallel data. The legacy detector aborts on kind 9. This phase validates decoding in isolation. Leave detector routing, race rules and task reclamation unchanged.

1. Install typed handlers for `sync_region`, `sync_region_wait` and `reduction` under [Decoder/OMPT](../RompLib/OpenMP/Decoder/OMPT/). All three share a signature. Preserve the callback identity, endpoint and optional code address through synchronous delivery.
2. Reuse [Phase 3 context and lifetime rules](ARCHITECTURE.md#execution-contexts-and-lifetimes). Validate supplied task and parallel associations and keep their owners alive through delivery. When parallel data is null at a barrier end, use a retained association only if justified. Task ownership can differ from the executing region. Diagnose contradictions and leave unresolved fields unknown.
3. Map LLVM kinds to [host events](../RompLib/OpenMP/Decoder/Events/Host.h). Preserve each barrier kind, especially implicit workshare (8) and implicit parallel (9). Distinguish `SyncPhase::Region` from `SyncPhase::Wait` for `Barrier`, `Taskwait` and `Taskgroup`. Deliver `Reduction` with its endpoint. Check legal source, kind and endpoint combinations. Report raw unexpected values and [event fidelity](DECISIONS.md#2026-12-25--separate-openmp-event-decoding-from-analysis).

### Phase 4A acceptance checks

- Add synthetic cases for every supported kind and endpoint, nullable ends, conflicting associations, unknown values and malformed combinations. Assert the event source, payload, context IDs, fidelity and diagnostics. Require a diagnostic alone when no trustworthy event can be formed.
- Run native LLVM 19 fixtures at two and four threads for explicit and implicit barriers, nesting, taskwait, taskgroup, cancellation and reduction. Verify per-thread order and pairing where guaranteed. Require kind 9 to decode as `ImplicitParallel` with the correct region at both endpoints. Record registration, synthetic coverage and observed events separately in [OMPT.md](OMPT.md), including any callbacks the runtime did not emit.
- Rerun the [four baseline checks](PROJECT_STATUS.md#phase-4a-baseline). Include the new test commands and expected results in the PR.

Proposed follow-up order is **4B** worksharing, dispatch and masked regions, **4C** dependences, mutexes, locks, cancellation and remaining host callbacks, then **4D** device and target callbacks including EMI. The diagnostic consumer and integration validation follow Phase 4.

## Revisit race reporting

After runtime compatibility is established, revisit detailed reports for the first detected race. Preserve the [existing verdict](ARCHITECTURE.md#execution-path), detector rules and `checkAccess` ABI. Keep symbolization outside `libromp.so` so neither the detector nor the offline reporter needs Dyninst.

1. **Record the conflict.** Capture the shared memory address, both instruction addresses and whether each access reads or writes. Retain enough information to identify the matching binary and interpret its addresses after the process exits.
2. **Resolve source locations offline.** Map each instruction to its function, file and line using the matching debug information. Check whether the rewriter supplies original or relocated addresses. If it moves instructions, preserve the mapping needed to recover original locations. Keep raw addresses and mark uncertain locations as unresolved.
3. **Check accuracy.** Use a fixture with conflicting accesses on two distinct, known source lines. Verify both locations after rewriting, in either order. Repeat without debug information and check that the verdict survives missing locations. A race-free control should produce no conflict record.
4. **Measure cost.** Compare elapsed time and peak memory with recording enabled and disabled using the same inputs and thread counts. Measure offline processing time separately.

The record format and symbolization tool remain open.
