# Proposed modernization roadmap

Only phase 1 is active. Track results in [PROJECT_STATUS.md](PROJECT_STATUS.md). See [DECISIONS.md](DECISIONS.md) for scope and deferred packaging.

1. **Establish a native baseline.** Build directly on the Google Cloud VM. Record the environment and commands, then verify both smoke cases from a clean checkout. Keep Dyninst 12.0.0 as the reference. Test 13.0.0 in a separate prefix after recording the reference result. Change the default only after comparing both smoke verdicts and a fixed DataRaceBench subset. Use the same checks for VM-based CI.
2. **Test detection rules.** Pair racy and synchronized examples for locks, barriers, task dependences, `taskwait` and `taskgroup`. Measure false positives and negatives across thread counts on a pinned DataRaceBench subset.
3. **Investigate correctness.** Test dependence chains and audit shared flags, task lifetimes and history pruning. Add a regression test for each confirmed defect.
4. **Modernize the toolchain.** Isolate OMPT and Dyninst integration. Upgrade one dependency at a time. Compare callbacks and verdicts against the baseline before replacing `romp-mod`.
5. **Measure overhead.** Repair benchmark scripts. Compare native and instrumented OmpSCR runs across revisions with fixed inputs and thread counts. Track elapsed time, peak memory and detection accuracy.
