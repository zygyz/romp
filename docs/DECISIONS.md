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
