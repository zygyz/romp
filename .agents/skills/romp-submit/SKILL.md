---
name: romp-submit
description: Prepare reviewed ROMP changes for a GitHub pull request. Use for submission checks, authorized commits and pushes, PR creation or updates, and resuming a partial submission.
---

# Submit reviewed ROMP changes

Invocation alone requests preparation only. Read `docs/PROJECT_STATUS.md` first,
then `AGENTS.md` and the relevant project guides. Follow `AGENTS.md` for policy.
Use `docs/README.md` and `docs/AGENT_WORKFLOW.md` in the implementation session.

## A. Verify the submission

- Run `git status --short --branch --untracked-files=all`. Record HEAD, inspect
  `git diff`, `git diff --cached`, untracked files and recent commits.
- Verify the task branch, configured GitHub remote and base. Use `develop` unless
  the maintainer explicitly names another permitted target. Fetch remote updates.
  Check divergence from the base and remote task branch, and potential conflicts.
- Compare the merge-base diff, every outgoing commit and proposed local changes
  with the approved scope. Check for unrelated changes, build artifacts, secrets,
  credentials and personal contact information. Never reproduce sensitive values.
- Identify any milestone from branch, objective and baseline. Stop on ambiguity.
  For substantial engineering work require the approved `DESIGN.md`. Verify
  scope, interfaces, invariants and every acceptance criterion against it.
  Include the design, concise `REVIEW.md` and relevant permanent guide updates.
  Check the record history for missing findings or unauthorized state changes.
- Reconstruct the candidate per the workflow, including relevant untracked files.
  For milestones require a **No blocking findings** round in `REVIEW.md` covering
  the entire current submission. For substantive changes outside milestones
  require equivalent independent evidence. Stop on missing, partial or stale
  review unless the maintainer explicitly grants a scoped review exception.
  Record the exception and risks in the submission summary. Never infer an
  exception from submission authorization.
- Check every P0–P2 ID for reviewer verification or explicit maintainer acceptance
  of that deferral. Disputes and proposed fixes do not clear blockers. Require
  justification for deferred P3s. Match required build, test, regression and
  benchmark evidence to the candidate. Verify documentation and acceptance
  criteria even with a review exception.
  Report gaps and blockers. Stop for conflicts, unresolved blockers or missing
  required evidence. Suggest `romp-review` or `romp-handoff` if needed. Do not
  automatically invoke them, fix files, resolve conflicts or rebase.

## B. Confirm authority

Show the proposed scope, exclusions, target and outstanding actions. Require final
maintainer sign-off for this scope. Design approval, independent review and final
sign-off alone grant no write permission. Require explicit maintainer authorization
for each commit, push, PR creation or description edit. Accept clear authorization in the
invocation. Pause before any unapproved action. Present scope changes for approval
before including them. Never bypass protections, approve a PR or merge.

## C. Commit and push

- Skip completed steps after verifying them. Before staging, confirm commit authority
  and verify attribution under `AGENTS.md`. Preserve unrelated staged, unstaged and
  untracked work. Stop before staging if unrelated entries are staged or approved
  and unrelated edits overlap. Never stash or reset to clear the way.
- Stage only approved paths. Inspect the entire staged diff against the reviewed
  or explicitly excepted changes. Recheck scope and candidate contents before
  each write, including retries. Stop on any mismatch. Commit with a descriptive
  message. Verify the SHA, diff, author, co-authors and committer. Distinguish
  them from the authenticated pusher.
- Recheck the outgoing range. Push only the approved task branch to the same
  branch on the verified remote. Never force-push or push to `develop` or `master`.
  Confirm the remote head SHA matches the approved commit before proceeding.

## D. Open or reuse the PR

Use an authenticated GitHub integration. Look up open PRs by source repository,
branch and target. Stop if authentication or lookup fails or the match is ambiguous.
Reuse a matching PR. Edit its description only when necessary and authorized,
preserving unrelated text. Create a PR only after confirming no match exists.

Include summary, motivation, scope, key design decisions, validation results,
limitations, unresolved issues, documentation changes, AI contributions and human
review responsibilities.

Omit the **Test plan** section for purely administrative changes, such as prose-only
documentation updates. Briefly summarize any applicable checks in the PR description.
For other changes, include a **Test plan** section with copy-pasteable commands in
fenced code blocks, in the order a reviewer should run them from the PR checkout.
State the working directory, toolchain and other prerequisites, and include any
required configuration, inputs and environment variables. Describe the expected
result for each check. Identify which commands actually ran and record their results.
Mark any skipped or pending checks and explain why.

Never invent results or attribution. Verify the PR number,
URL, base, head SHA and description on GitHub.

## E. Report and recover

On failure, stop dependent actions. Report the exact error with sensitive values
redacted. Recheck local HEAD, remote head and PR state where accessible. Mark
unknown outcomes explicitly. Preserve completed work and verify before retrying.

Report source and target, commit SHA or range, authorship, verified push and PR
status, PR number and URL if available, validation, limitations, blockers, final
output of `git status --short --branch --untracked-files=all`, preserved unrelated
changes and the next pending action. Claim success only for verified steps.
