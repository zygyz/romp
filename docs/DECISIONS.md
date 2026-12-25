# ROMP decisions

## 2026-12-24 • Native development on Google Cloud

Use the Linux x86-64 Google Cloud VM for the working checkout, editing, builds, debugging, tests and benchmarks. Connect from the Mac by SSH or VS Code Remote SSH. The working tree and all build outputs stay on the VM.

This keeps development and performance measurements in the same Linux environment. Record the native toolchain and smoke-test results before changing dependencies. Historical results describe only the previous environment.

Packaging on the VM may be reconsidered once native results are reproducible. It is outside the current plan.

## 2026-12-24 • Shared project records

Use the latest merged guides on `develop` for active development. Review proposed changes on task branches. Publish stable milestones through approved merges from `develop` to `master`. Treat older uploads and chat summaries as snapshots. Cite the branch and commit when handing work between ChatGPT and Codex.

Record future decisions here with the date, reason and consequences. Mark superseded decisions explicitly.
