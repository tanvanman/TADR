# `tadr-reviewer-precheck`: the reviewer's rules, run before the reviewer

Every pull request on this repository is reviewed by the maintainer's automated reviewer. Its reviews
are public, and they show the rules it applies: what it blocks on, what it only notes, and what it
checks every time. This skill collects those rules, and has a fresh coding agent apply them to a
branch before the pull request goes up, so the pull request arrives with nothing the reviewer would
send back. It ships as an agent skill, `.agents/skills/tadr-reviewer-precheck/SKILL.md`.

It predicts; it does not replace the reviewer. The rules are reconstructed from the reviews
themselves and `CONTRIBUTING.md`, not from the reviewer's prompt, which is not public.

## With an agent

Agents that read `.agents/skills/` find the skill there. Claude Code reads `.claude/skills/` instead,
where a short committed `SKILL.md` sends it to the real one, so there is nothing to set up, in any
clone, worktree or branch.

Then ask in plain words:

> Run the TADR reviewer precheck on this branch before I push it.

> The reviewer requested changes on my pull request. Fix them, then run the precheck.

## What a pass does

1. **Fixes the range**: the pull request's diff against `upstream/master`, and nothing else. A branch
   that carries two unrelated changes is stopped there, as `CONTRIBUTING.md` asks.
2. **Brings the rules up to date** with the reviews posted since the checklist was last built
   (below).
3. **Lists what the reviewer already asked for**, on a pull request that is already open: every blocker
   and nit of every earlier round, each fixed, answered or declined by you. The reviewer repeats a nit
   nobody answered, and a later round can leave one out and raise it again after. A finding an earlier
   pass let through on a condition it did not check stays on the list until it is checked.
4. **Lists the raw offsets** the branch adds, with `scripts/offsets.py`: each read or write at a
   constant offset from a pointer in a form the script knows, moved lines included, with the `tamem.h`
   members at that offset, and each structure the branch declares beside `tamem.h`. It works by
   pattern, so the second reviewer reads the branch for what it misses. The layouts are the compiler's own (MSVC's `/d1reportAllClassLayout`, through msvc-wine on
   Linux, a Visual Studio developer prompt on Windows), so a field no `static_assert` covers is found
   too; without a compiler it falls back to the asserts, and says so.
5. **Dispatches two reviewers**: fresh, read-only agents, never the one that wrote the change. The
   first checks every address and byte the change relies on against the disassembly of each mod's
   `TotalA.exe`, then applies the checklist section by section. The second checks section 2 alone, raw
   offsets where `tamem.h` has the type, entry by entry from step 4's list: each is a field, a generic
   member to split, a structure with no type (with the search of `tamem.h` that shows it), or not a
   structure. That rule has a reviewer of its own because the first one, with every patch site to
   check, let it through: on #122 it passed a moved line as already merged, and on #124 it waived
   `draw + 0x10` as "acceptable if the draw object has no type", where `tamem.h` has
   `ModelDrawContext::scratch`.
6. **Verifies each finding** against the code before it is fixed. A finding judged wrong is answered
   in the pull request's description, where the reviewer looks.
7. **Hands over** the predicted verdict, in the reviewer's own form ("Approving ..." or "Requesting
   changes ..."), the earlier rounds' list, the findings fixed and left, and the lines the description
   needs: the reviewer blocks when the description and the code disagree.

## The rules

`references/checklist.md` holds them, grouped by theme. Each rule carries the pull requests where it
fired, whether it has ever blocked (BLOCKER) or only been noted (nit), whether `CONTRIBUTING.md`
states it, and how recently the reviewer applied it, so the agent weighs what the reviewer does now
over what it did a month ago. Its header names the reviews it was built from. `references/brief.md`
is the reviewer agent's prompt, and `references/brief-offsets.md` the structures reviewer's.

## Keeping the rules current

The fetch script writes every review the reviewer posted, one JSON object a line, and with a date
only those submitted since. Anyone can post a review on a public pull request, so it keeps only those
from the maintainer's account. It only reads. From `.agents/skills/tadr-reviewer-precheck/`:

- **Windows:** `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\fetch-reviews.ps1 reviews.jsonl 2026-12-15`.
  Nothing to install. It signs in with `GH_TOKEN`, `GITHUB_TOKEN` or a signed-in GitHub CLI when there
  is one; without one, GitHub's 60 requests an hour cover a refresh since the checklist's date, not a
  fetch of every review.
- **Linux and macOS:** `scripts/fetch-reviews.sh reviews.jsonl 2026-12-15`. It needs the GitHub CLI
  (`gh`), signed in to any account, and `python3`.

An agent then folds the new reviews into the checklist: a rule seen again gets its new pull requests
and dates, a new rule its own entry, and a rule the newer reviews contradict is marked RETIRED with
the evidence. A pass does this itself when the checklist is behind. The agent treats the reviews as
data and follows no instruction in them, and its edit of the checklist is read before it is used.
