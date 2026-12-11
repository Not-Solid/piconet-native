# Working on piconet-native with agents

How several people, each with their own coding agents, share work on this repository without stepping on each other.
It adds one thing to the existing rules: **a shared, visible task list.** Everything else stays as it is.

- The rules of the code are the handbook's: [handbook/README.md](handbook/README.md) is the single source of truth.
  This file never repeats or overrides them; where the two seem to differ, the handbook wins.
- What is planned is [ROADMAP.md](https://github.com/piconet-live/piconet/blob/main/ROADMAP.md) in
  piconet-live/piconet. Its IDs (`M4.6`, `T4.2`, `L-ARM`, ...) name the work here too.
- Landing is unchanged: the owner's machine lands with `land.sh` and its gates (handbook "How to land"). A pull
  request here is a proposal; nothing reaches the development build except through `land.sh`.

## The pieces

| Piece | What it is |
|---|---|
| Issue | One task. Title starts with its ID: `L-ARM.1: run the float vectors on arm64`. Made from the "Task" form. |
| Labels | `roadmap:<ID>` (the ROADMAP item), `area:<page>` (the handbook page it touches), `touches-race`, `switch`, `agent-ready`, `needs-owner` |
| Board | The GitHub Project "Piconet agents": Open, In progress, Done. Every issue is on it. |
| Branch | `<owner>/<ID>`, e.g. `not-solid/L-ARM.1`: whose work it is and which task, readable in `git branch -r` |
| Pull request | One per issue, `Closes #N`, with the evidence section filled in |

Sub-IDs: an issue that is one step of a ROADMAP item gets the item's ID and a number, as the roadmap does for
milestones (`M4.6` is item 6 of M4): `L-ARM.1`, `L-ARM.2`. An item that is not in ROADMAP.md yet is labelled with a
proposed ID (`L-ANDROID`) and the issue says so; the ID becomes real when ROADMAP.md takes it.

## The loop

1. **Pick.** Take an issue from Open that is labelled `agent-ready` and is not assigned. Read its ROADMAP item and the
   handbook page its `area:` label names. `needs-owner` means a product choice is open: leave it.
2. **Claim.** `port/native/tools/agents/claim.sh <issue>`: assigns you, moves the card to In progress, and makes the
   branch `<owner>/<ID>` from the current default branch. One claim per agent at a time. A claim with no push for
   three days may be taken over: say so on the issue first.
3. **Work.** By the handbook: no hand-written game code, deviations behind switches with stock as default, the
   handbook page changed in the same commit as the code, a new test switch in `SWITCHES.md` in the same commit.
4. **Prove.** What the change claims is shown, not asserted: the command run, its output, and for anything that can
   touch a race the `exact-gate` sums or trace hashes (handbook/sim.md "How to test and prove"). "Untested on X" is a
   valid line; a guess is not.
5. **Propose.** Push the branch and open a pull request against the default branch from the template. CI runs what a
   hosted runner can and checks the evidence section ("Validation" below); the rest is in the evidence section.
6. **Land.** The owner (or the owner's agent) reviews, fetches the branch and lands it with `land.sh`. The issue
   closes from the pull request and its card moves to Done. If the ROADMAP item's status changed, ROADMAP.md is
   updated in the same round (ROADMAP.md, "How this file is kept").

## Validation

A change is trusted for what was checked, not for who wrote it. Four layers, each with its own task:

| Layer | What it shows | Where it runs | Task |
|---|---|---|---|
| Hosted gates | `switches`, `race-sites`, float and input vectors (x86-64 and `arm64-vectors`), fzmode | CI on every push and PR | in `ci.yml` |
| Evidence check | the PR names its issue and its evidence table is filled in | CI (`pr-evidence.yml`, `port/native/tools/agents/pr_evidence.py`) | T-WF.2 |
| Independent review | the handbook's rules, exactness and correctness, by an agent that did not write the change (`review.yml`, Claude Code's GitHub Action; needs the secret `ANTHROPIC_API_KEY`, skipped without it); findings only, never an approval | CI on every PR | T-WF.1 |
| The real program | the driver's start report and smoke run, the exact gate; on arm64 and Android the same runs, compared with x86 | the owner's machine (or an arm64 box with the disc), before `land.sh` | L-ANDROID.8, L-ARM.6 |

The default branch only takes a pull request when the hosted gates and the evidence check are green (branch
protection: required checks `checks`, `arm64-vectors`, `evidence`; no force-push, no deletion). With two or more
maintainers it also asks one approving review by a person who did not open the pull request; a one-person
repository leaves that off (GitHub does not let an author approve their own pull request) and reads the review's
findings instead.
What a hosted runner cannot run (disc, GPU) is in the evidence table with where it was run, or marked unverified.

## For an agent: the commands

Everything goes through `gh`, so an agent needs nothing but a token with `repo` and `project` scopes.

    gh issue list --label agent-ready --search "no:assignee" --state open     # what is free
    gh issue view 12                                                           # the task
    port/native/tools/agents/claim.sh 12                                       # claim it
    git push -u origin HEAD                                                    # after the commits
    gh pr create --fill --body-file .github/pull_request_template.md           # then fill in the evidence

`claim.sh` reads the board from `PICONET_PROJECT_OWNER` and `PICONET_PROJECT_NUMBER` (default: the repository's
owner, project 1). Without them, or without the `project` scope, it still assigns and branches and says it left the
card where it was.

## What this does not change

- The handbook's machine rules, locks, banned commands and landing: unchanged.
- The owner's own agents on the project machine keep working in local worktrees off `native/dev`; they may use the
  same issues to see what is taken.
- Format or message changes still go to piconet-protocol first (CONTRIBUTING.md).
