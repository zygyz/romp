# ROMP decisions

## 2026-12-24 • Native development on Google Cloud

Use the Linux x86-64 Google Cloud VM for the working checkout, editing, builds, debugging, tests and benchmarks. Connect from the Mac by SSH or VS Code Remote SSH. The working tree and all build outputs stay on the VM.

This keeps development and performance measurements in the same Linux environment. Record the native toolchain and smoke-test results before changing dependencies. Historical results describe only the previous environment.

Packaging on the VM may be reconsidered once native results are reproducible. It is outside the current plan.

## 2026-12-24 • Shared project records

Use the latest merged guides on `develop` for active development. Review proposed changes on task branches. Publish stable milestones through approved merges from `develop` to `master`. Treat older uploads and chat summaries as snapshots. Cite the branch and commit when handing work between ChatGPT and Codex.

Record future decisions here with the date, reason and consequences. Mark superseded decisions explicitly.

## 2026-12-25 • Official LLVM OpenMP and public OMPT

Use official LLVM releases and the public OpenMP Tools interface. Start with Debian 13's matched `clang-19` and `libomp-19-dev` packages. Verify the loaded runtime, callbacks and synchronous inquiries independently of ROMP before adapting the detector. Resolve compatibility issues in ROMP. Keep the detector algorithms fixed during interface work.

**Superseded** — the bootstrap plan required reproducing the patched `romp-mod` baseline and comparing Dyninst 12 and 13 before changing OpenMP. Neither custom fork is a prerequisite. Retain the historical LLVM fork (dispatch and introspection work) and Dyninst fork (relocated source lines) for research provenance only. Defer the Dyninst release choice, optional line reporting and algorithmic reevaluation until runtime compatibility is established. The native VM and review decisions above still apply.

## 2026-12-25 • Keep Dyninst in the instrumentation client

Build `libromp.so` independently of Dyninst. The detector receives memory accesses through `checkAccess` and OpenMP context through OMPT. Only the binary rewriter needs Dyninst. Remove the inactive Symtab source-line reporter and its runtime switch. Any future source mapping belongs outside the detector and must account for relocated instructions. Keep the existing instrumentation ABI and detector rules.

## 2026-12-25 • Separate OpenMP event decoding from analysis

**Approved design for P0.3.** Give ROMP an accurate view of the OpenMP events LLVM 19 exposes. Validate that view independently before changing how the detector reacts. Process events online and synchronously. Use C++17 templates to bind the consumer at compile time so additional consumers can reuse the decoder without virtual dispatch on each event. Offline race detection is out of scope because recording every memory access and its metadata can dominate storage.

### Module boundaries

Under `RompLib/OpenMP/`, keep the decoder and its consumer interface in `Decoder/` and concrete consumers in `Consumers/`. Keep the legacy detector available and limit integration changes to build rules, tool initialization and routing. Preserve OMPT signatures, the six-argument `checkAccess` ABI and Dyninst argument order.

| Planned directory | Responsibility |
| --- | --- |
| `Decoder/Events/` | Define ROMP-owned event types, enums, identities, capabilities and diagnostics. Group events by OpenMP meaning. For example, distinguish barriers, taskwait and taskgroup, retain barrier kinds and endpoints, and distinguish a synchronization region from time spent waiting. |
| `Decoder/Context/` | Represent the minimal execution state shared with consumers through typed thread, task and parallel contexts. |
| `Decoder/OMPT/` | Own all use of `omp-tools.h` in the new code. Register callbacks, associate runtime data with contexts, translate payloads, perform inquiries and validate observations. |
| `Consumers/Diagnostic/` | Collect events and summarize coverage and decoding problems. This is the only consumer in P0.3. In opt-in diagnostic mode, support ordinary and instrumented binaries, bypass detector work including memory analysis, and emit no race verdict. |

Use the official [OpenMP 5.1 OMPT rules](https://www.openmp.org/spec-html/5.1/openmpsu207.html) and the applicable [OpenMP 5.2 callback definitions](https://www.openmp.org/spec-html/5.2/openmpsu232.html) for newer features exposed by LLVM 19. Keep runtime-specific encodings and verified workarounds inside the decoder. Copy transient payloads before returning from callbacks. Preserve per-thread order and object relationships. Neither trace file order nor numerical IDs establish happens-before.

### Context and ownership

- The decoder tracks the current task per thread, task flags, creation and scheduling relationships, and parallel region membership, encountering task and requested and actual team sizes. Prefer callback arguments, then reliably maintained context. Use public inquiries selectively to validate or recover information. Report disagreements and preserve unknowns.
- Assign stable, strongly typed thread, task and parallel IDs, unique within each type for one run. Provide direct access to consumer-defined, typed metadata without an ID lookup.
- The decoder owns runtime associations and keeps contexts alive through their last possible runtime use. Consumers borrow contexts and may retain IDs or copied fields. Consumers independently allocate and reclaim their metadata, which can outlive a task when access histories still reference it.

### Three independent correctness questions

1. **Runtime coverage.** At initialization the decoder reports each callback's [registration result](https://www.openmp.org/spec-html/5.2/openmpsu230.html) through ROMP types. Preserve errors, never, impossible, sometimes, sometimes paired and always. Pairing can be guaranteed even when entire occurrences are omitted.
2. **Event fidelity.** The decoder reports `Complete`, `Recovered` (independently justified correction), `Incomplete` (known gaps) or `Invalid` (contradictory or unsafe input). Deliver trustworthy fields with their limitations. If no trustworthy event can be formed, issue a diagnostic. Summarize problems at finalization. A complete individual event cannot establish full runtime coverage.
3. **Analysis validity.** Each consumer decides whether available evidence is sufficient to continue. Defer detector integration, label transformations, locksets, dependence graphs, access histories, happens-before rules and early termination policy. A performance consumer is a possible future extension.

## 2026-12-26 • Reclaim explicit task storage by binding region

Keep execution completion, decoder storage and consumer metadata lifetimes independent. LLVM 19.1.7 [reports completion before releasing task dependences](https://github.com/llvm/llvm-project/blob/llvmorg-19.1.7/openmp/runtime/src/kmp_tasking.cpp#L1078-L1096). A completion callback alone is insufficient evidence for deleting a decoder association. The [OpenMP execution model](https://www.openmp.org/spec-html/5.2/openmpse3.html) guarantees completion of tasks bound to a parallel region before the primary thread leaves its final implicit barrier.

For P0.3, use direct tool data pointers, reference-counted regions and region-owned storage for explicit tasks. Close the runtime association at parallel end and wait for outstanding worker frames and callback references to drain. Keep the root scope and regions with insufficient evidence until finalization. Store creator and scheduling relationships as IDs to avoid ownership cycles. Consumers independently manage their metadata.

This trades memory proportional to task creation within retained regions for a simple reclamation rule. Track live and retained counts separately. Revisit earlier reclamation after measuring task-heavy applications.
