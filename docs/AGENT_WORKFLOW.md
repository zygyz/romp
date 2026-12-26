# Two-agent engineering workflow

The maintainer runs two independent Codex sessions on the **same VM worktree**.
Keep both sessions for the milestone by default. Select GPT-6.3 Astra High for
implementation and GPT-6.3 Astra Extra High for review. The maintainer switches
sessions manually after the active one has finished, including any background
checks. Only one session works at a time. Both see the same files and Git index.

## Run a milestone

| Session | Command or decision | What happens next |
| --- | --- | --- |
| Implementation | [`$romp-start <milestone objective>`](../.agents/skills/romp-start/SKILL.md) | Identify or draft the design and show the plan and checks. |
| Maintainer | Approve a specific design revision and scope | The implementer records approval, implements and tests. |
| Implementation | [`$romp-handoff`](../.agents/skills/romp-handoff/SKILL.md) | Record the candidate for independent review or explain what still prevents review. |
| Review | [`$romp-review`](../.agents/skills/romp-review/SKILL.md) | Inspect the candidate independently and record a round with the next action. |
| Implementation | [`$romp-fix`](../.agents/skills/romp-fix/SKILL.md) | Address findings, record evidence and refresh the candidate. Return directly to `$romp-review`. |
| Maintainer | Review the current diff, verification and remaining risks | Give final sign-off for the specific submission scope or request changes. |
| Implementation | `$romp-handoff` then [`$romp-submit`](../.agents/skills/romp-submit/SKILL.md) | Recheck freshness, sign-off and separate write permissions. Stop at the PR. |

For example, after final sign-off the maintainer can request the permitted operations
in one message.

```text
$romp-submit I authorize committing, pushing, and creating a PR targeting develop. Do not merge.
```

## Find the work and respect ownership

After [project status](PROJECT_STATUS.md), check [policy](../AGENTS.md), the
[index](README.md), branch, worktree, HEAD, staged and unstaged diffs and untracked
paths. Inspect existing `docs/milestones/*/DESIGN.md` files, including local ones.
Match the objective, task branch, base and history to a single record. Read its
design and any sibling review before acting. A stale status note alone cannot
select a milestone. If mappings conflict, multiple candidates fit or existing
work might be disturbed, stop and ask the maintainer. Never switch away from
pending work, reset, stash or stage it to simplify a handoff.

Use the [record formats](milestones/README.md) for substantial engineering work,
including new features, significant refactors and changes to detector or runtime
semantics. Start a unique directory only for a new milestone. Routine maintenance,
trivial fixes and small documentation changes can use the existing status and
diff workflow. Preserve testing, review and authorization requirements at either
size. A standalone review of a selected diff, commit, range or PR can report in
chat without changing any files. It covers only the inspected scope.

- **Implementation** owns source, build changes, tests, permanent guides,
  `DESIGN.md` and the handoffs and responses in `REVIEW.md`. Draft designs are
  **Proposed** with approval pending. Record **Approved** only on explicit
  maintainer approval of that revision. Stop affected work on a material change,
  record the proposed revision and its impact, and seek fresh approval. Keep
  earlier approval history. Neither the roadmap nor an old approval settles it.
- **Review** owns rounds, findings, resolution checks and dispositions. Write
  only those parts of `REVIEW.md` unless separately authorized. Keep the index,
  source, tests, build files, design and permanent documentation untouched.
  Use isolated check outputs. Never implement a fix in the review session.
- **Maintainer** decides design, significant tradeoffs, exceptions and final
  acceptance. Record explicit decisions with date, scope and rationale in the
  relevant section via its owner. Neither agent may overwrite the other's work.
  Never infer write permission from a milestone record or an example command.

For an interrupted session, re-establish the role and mapping, read both records
where present and compare the latest handoff and round with the live checkout.
Resume the unfinished step, preserving partial responses and round numbers.
Confirm uncertain approvals with the maintainer. Do not count an interrupted
round as a completed review.

## Identify the candidate

HEAD alone misses local edits. At handoff, review and submission, independently
reconstruct the same candidate from the checkout root.

1. Record task and target branches, full baseline and HEAD IDs, and the verified
   merge base with the target. Explain any difference from the design baseline.
   Inspect outgoing commits, `git diff --cached`, `git diff`, the full change from
   the merge base and `git status --short --branch --untracked-files=all`.
   Use `git diff --no-renames --name-status <merge-base>` for tracked paths and
   `git ls-files --others --exclude-standard` for untracked paths.
2. List included changes and unrelated exclusions. For each changed path relative
   to the base, record the final Git mode and blob ID or deletion. Include relevant
   untracked files, both sides of renames and the approved design. For ordinary
   files use `git hash-object -- <path>` and check the executable bit. For a commit
   use `git ls-tree <revision> -- <path>`. A digest of a sorted list of mode, blob
   and path is fine if the exact reproduction method and scope are recorded.
   Compare staged modes and IDs with `git ls-files --stage -- <path>`.
   Identify staged-only differences separately. Stop on overlapping unrelated
   edits or if the proposed contents cannot be isolated or verified.
3. Exclude the review record itself from its own fingerprint. List purely
   administrative status edits separately and inspect them before submission.
   Include all substantive inputs, including tests, build configuration and
   relevant instructions. Check that unrelated local files did not affect results.
   Compare staged and outgoing contents again before each write. Unrelated
   staged work blocks staging for submission. Leave it for the maintainer.

A change to reviewed inputs, approved design or comparison scope makes the prior
disposition **stale** immediately, even if HEAD is unchanged. Keep the historical
round. Refresh the handoff, rerun affected checks and review the delta in context.
A change of HEAD from committing identical reviewed content is safe only after
verifying the base, scope and contents still match. An unverified match blocks
submission until reconciled or explicitly excepted below. Updating a response
or recording progress cannot renew a review.

## Close a round

Count the initial review as round 1. A new candidate or new evidence to assess
requires another round before relying on the result. Reuse a current result
on an unchanged repeat request.
The reviewer records one disposition per assessed round.

| Disposition | Condition and next action |
| --- | --- |
| Awaiting implementation | Work is incomplete or no candidate is ready. Return to implementation. |
| Changes requested | Blocking defects remain. Return to `$romp-fix` or escalate a dispute. |
| Inconclusive | Evidence or required verification is missing. Identify the gap, obtain evidence and re-review. |
| No blocking findings | Required checks and criteria are satisfied and blockers are verified resolved or explicitly deferred. Present residual risks for maintainer sign-off. |

P0–P2 block by default. Only the maintainer can accept a blocking deferral for
the specified scope and risk. The reviewer records that decision separately
from technical resolution. A reviewer may defer P3 with a clear justification.
Disputed or partly fixed blockers remain blocking. Record missing checks even
when defects already require changes. Never claim completion with missing
required verification.

Escalate repeated unresolved findings, algorithmic or design disagreements and
unavailable required verification to the maintainer promptly. Stop before a
sixth round by default. The maintainer can explicitly change session or round
defaults. Record the decision. Never lower rigor or close a finding to meet a limit.

## Finish

Require current independent review of substantive changes, including those
outside a milestone. Only a specific, explicit maintainer exception can waive
review for identified changes. Record its scope and risk. It cannot resolve
findings, waive required checks or grant write permission. Reconfirm final
sign-off if the submission scope changes. Each commit, push and PR creation or
edit needs explicit authorization. Neither session automatically merges.

Before submission, promote durable behavior, approved decisions, verified results
and future proposals to the relevant [project guides](README.md). Retain the
final design and concise review history with the change. Preserve findings,
resolutions and verification limits. Link evidence instead of copying logs,
transcripts or discarded brainstorming. Never store secrets, credentials,
private access details or personal contact information. Never automatically
delete historical records.
