# Working on ROMP

## Every task

- Read [PROJECT_STATUS.md](docs/PROJECT_STATUS.md) first. Check `git status --short` and preserve existing work.
- Develop, build, debug, test and benchmark ROMP directly on the Google Cloud VM. Use the Mac for remote access and review only. If VM access is unavailable, report the blocker before starting development.
- Implement the requested scope using design decisions the user shares from ChatGPT. [ARCHITECTURE.md](docs/ARCHITECTURE.md) describes current behavior. [DECISIONS.md](docs/DECISIONS.md) records agreed decisions. [ROADMAP.md](docs/ROADMAP.md) lists proposals.
- After meaningful work, the implementer updates `docs/PROJECT_STATUS.md` with changes, test results, unresolved issues and the next step. Remove stale notes.
- Show changes for review. Require final maintainer sign-off and explicit authorization for each commit, push, PR creation or edit, and merge. Design approval and independent review grant no write authority.

## Git branching and repository workflow

- `master`: stable, validated ROMP milestones. Do not commit directly to this branch.
- `develop`: active integration branch and canonical source of current development documentation.
- `feature/<name>`: new features, modernization and substantial refactoring.
- `fix/<name>`: bug fixes and correctness improvements.
- `docs/<name>`: standalone documentation changes.

Before starting a new task, check the current branch and working tree, fetch remote updates, and create a task branch from up-to-date `develop`. Resume and review existing work on its task branch. Preserve existing work and report conflicts or blockers. Merge task branches into `develop` after review and validation. Merge `develop` into `master` only at user-approved stable milestones.

Preserve the original research implementation with an annotated `pre-modernization` tag after verifying the intended baseline revision and obtaining user approval. Keep `master` as the public-facing default branch.

Obtain user approval before committing, pushing or merging. Do not force-push shared branches or perform destructive Git operations without explicit approval.

## Documentation management

Keep `AGENTS.md` and `README.md` at the repository root. Maintain the project guides in `docs/`. The latest merged versions on `develop` are the single source of truth for active development and coordination between ChatGPT and Codex.

- Use the [documentation index](docs/README.md) after project status. Read the project guides before substantial work and keep task branch documentation consistent with `develop`.
- Follow the [two-agent workflow](docs/AGENT_WORKFLOW.md) sequentially in one worktree. For substantial engineering milestones the implementer owns code, tests, `docs/milestones/<id>/DESIGN.md` and responses in `REVIEW.md` from first review onward. Obtain explicit maintainer approval before implementing a design or material revision.
- The independent reviewer may write only findings, verification and review decisions in `REVIEW.md` unless separately authorized. Only the reviewer verifies resolutions. Only the maintainer approves blocking deferrals and exceptions.
- Include implementation-related documentation updates in the same task branch and pull request as the code changes.
- Use a `docs/<name>` branch from `develop` for standalone documentation changes.
- Propagate documentation to `master` through approved milestone merges. Do not maintain independent copies manually.
- Before merging, reconcile conflicting documentation updates and remove stale status notes.
- Never include personal email addresses, phone numbers, physical addresses, credentials or secrets in repository documentation. Public GitHub links and non-sensitive machine information are permitted.

## C++ conventions

- Match nearby C++17 code. Prefer two-space indentation, `PascalCase` types and `lowerCamelCase` functions.
- Preserve the `checkAccess` C ABI, Dyninst argument order and OMPT callback signatures. Separate refactoring from detector rule changes.

## Native build and tests on the VM

Use official LLVM releases and public OMPT. Start with Debian 13's `clang-19` and `libomp-19-dev`. The historical LLVM and Dyninst forks are for provenance only. Keep runtime compatibility work separate from algorithm changes. Run the independent [OMPT diagnostic](README.md#standalone-ompt-diagnostic) for runtime changes.

For the full detector, confirm Linux x86-64 and the dependencies in `docs/ARCHITECTURE.md`. Run CMake from the VM checkout root. The legacy `install.sh` deletes `build/` and `install/`.

```sh
cmake -S . -B build -DCMAKE_CXX_STANDARD=17
cmake --build build
```

- Smoke-test code and build changes natively with two threads. Expect `data race found:` for shared writes and `data race not found` for disjoint writes. Explain skipped checks.
- For detector changes, add a focused regression test and a race-free control.
- Record the revision, toolchain, dependency versions and patches, flags, inputs, thread settings and results for reproducibility.
- Run relevant correctness tests before merging code changes and appropriate performance benchmarks when changes affect detector runtime performance. Document failed or skipped checks.
- For documentation alone, verify paths and commands and review the diff.

Defer Docker work until the VM results are ready to reproduce. Do not run Docker on the Mac.

## AI-assisted development and authorship

- Treat AI agents as engineering collaborators operating under the project maintainer's direction.
- The maintainer retains responsibility for technical direction, architectural decisions, correctness, licensing compliance, and release approval.
- Git commit authorship must accurately reflect who implemented the committed changes.
- When Codex independently writes the entire diff, attribute the commit solely to Codex as the author.
- When both the maintainer and Codex make substantial implementation contributions, use appropriate primary author and co-author attribution.
- Do not attribute AI-generated implementations to the maintainer solely because the maintainer requested, directed, reviewed, or approved the work.
- Use a verified AI attribution identity. Never fabricate an identity or impersonate another contributor.
- Distinguish Git author, committer, authenticated pusher, pull request reviewer, and merger identities.
- The maintainer reviews and approves AI-authored changes through pull requests before merging them into shared branches.
- AI-generated code must satisfy the same correctness, performance, testing, documentation, and review requirements as human-written code.
- Never fabricate test results, benchmark measurements, citations, or correctness guarantees.
- Clearly distinguish verified results from hypotheses and proposed improvements.
- Document substantial AI-assisted contributions and human review responsibilities in pull request descriptions.
- Preserve the distinction between original research contributions and subsequent AI-assisted modernization.
- Obtain explicit maintainer approval before committing, pushing, or merging changes.
