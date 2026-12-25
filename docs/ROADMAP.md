# Proposed modernization roadmap

Follow the [official LLVM decision](DECISIONS.md) and record evidence in [project status](PROJECT_STATUS.md). The former fork-first baseline sequence is superseded.

1. **P0.1 — Establish the official environment.** Confirm Debian 13 LLVM 19 packages, header selection and runtime resolution on the Google Cloud VM.
2. **P0.2 — Characterize public OMPT.** Run an independent tool with repeated two- and four-thread fixtures. Map registrations, events, payloads, lifetimes and synchronous query results to ROMP's assumptions. Separate observed behavior from untested features.
3. **Proposed next — Isolate and adapt the runtime.** Separate the detector library from instrumentation and optional source-line reporting. Validate a library-only build. Adapt callback handling and inquiry guards in focused changes with regression fixtures. Preserve the instrumentation ABI and detector rules. Evaluate released Dyninst separately with parallel parsing disabled. Verify both instrumented smoke verdicts before claiming end-to-end compatibility.
4. **Reevaluate correctness.** Pair racy and synchronized examples for worksharing, locks, barriers, task dependences, taskwait and taskgroup. Audit dependence chains, shared flags, lifetimes and pruning. Measure false positives and negatives on a pinned DataRaceBench subset across thread counts.
5. **Measure overhead.** Repair benchmark scripts. Compare native and instrumented OmpSCR runs with fixed inputs, tracking elapsed time, peak memory and accuracy. Revisit packaging after native validation.
