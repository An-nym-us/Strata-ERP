# Working on Strata

The owner's notes are not in git: `INDEX.md`, `INDEX-symbols.md`, `REFERENCE.md`, `PLAN.md`, `ROADMAP.md`, `OPEN.md`,
`AGENTS.md` and the research are in the notes folder beside the project, `../Strata-notes` (`STRATA_NOTES` names another).
The tools read and write them there. Work is done on the branch `daedalus`; DeepSeek opens the pull request to `prometheus`,
the released branch, and the owner merges it.

## Before writing: look it up

1. Find the folder in the table at the top of `INDEX.md`.
2. `Grep "split|pieces"` over `INDEX.md` (files, models), `INDEX-symbols.md` (every function,
   type, method key and test) and `REFERENCE.md` (the same for `include/Strata`), by name or by a word from what
   it does. Do not read them, or whole source files, from top to bottom.
3. Open only the file named, at that name, and reuse what is there. Write something new only when nothing listed does the job.
4. A helper two files need is written once: in its folder's header, in `src/basics` when several parts of the host need it, in
   `include/Strata/Sdk.h` for apps, in a module under `client/src/` for the client.

## While writing

- The index is made from the comments: every file opens with one saying what it is for, and every function or type that is
  not obvious from its name has one above it.
- C++ is in Unreal Engine style, formatted by `.clang-format` (the index depends on it).
- Names say what a thing does or holds, in two to four whole words: `MakePermanentName`, not `Intern`. No jargon, no private
  abbreviations. Unclear names in code you touch are changed: a line in `tools/lists/renamed.txt`, then `node tools/rename.mjs`.
- What nothing uses is deleted. No block of code is written twice: merge a repeat, do not reword it past the check.
- A function has 60 lines at the most, a file 1500 (tests apart). The older, longer ones are in `tools/lists/long-functions.txt`
  and `long-files.txt` and only shrink: split what you touch, then `node tools/check.mjs --shorter`. Split a file by subject; what
  its parts share goes in a header of their own (`EnvParts.h`, `SessionParts.h`).
- A part of `src/` uses only the parts named before it in `tools/parts.mjs`, never one built on it. Each folder has headers of
  its own; there is no header for everything. Classes keep their data private and say what they do.
- Host code that reads storage directly says in a comment `// access:` which check covers it. Server files never make the
  system's environment: a request is always a user's.
- While apps are made the engine is read-only. An app lane is a branch `app/<name>` that changes only its apps and their
  tests (`tools/frozen.mjs` and an edit hook refuse the rest). What it finds wrong or missing in the engine goes to the engine
  agent, which fixes it in an engine lane; the app merges that commit and moves `branch.app/<name>.engineBase` to it.

## Plan and lists

- `PLAN.md` is the whole project on one page, and the owner's board (`node tools/plan.mjs --board`). One step is under way at
  a time. A new wish is written there first and interrupts the work only when the owner says so. When a step ends, bring PLAN.md
  up to date and publish the board again.
- What is open stands in `ROADMAP.md`: a tick box under its heading, or a problem that ends with `State: Open` or `State: Kept`.
  `node tools/open.mjs` writes `OPEN.md` from it. Every list of what is done, open or next is read from OPEN.md, never from memory.
- A part that is hard, risky or a matter of judgement gets `// review: <what to look at>` beside it, or a line under "For a stronger
  model to review" in ROADMAP.md. Fable goes through them.

## Helpers

- DeepSeek, on the owner's computer, does work of about Sonnet's level through its bridge (`mcp__deepseek__*`; skill
  `deepseek-helper`). Every plan says which parts it does: code from a pattern already there, tests, stubs, documentation,
  mechanical changes, research. Security, access, SQL, design and review stay Claude's. Its rules are in `AGENTS.md`.
- Nothing of DeepSeek's joins the project before Claude has read the diff and the tests have passed on both storages. Its commits
  keep its co-author line; a pull request names it as a helper beside Claude.

## Tests: only those that notice something

- Every changed line of C++ is broken on purpose (`tools/noticed.mjs`) and some test must fail. Test the behaviour at its edges
  (none, one too many, the wrong user, the wrong company). If no test could see the break, simplify the code or write beside it
  `// untested: <why>`, or `// untested (always so): <why>` for one kind of break.
- A new path, model, field or role is tested by being there (`tests/whole/EveryModelTests.cpp`, `tools/journeys/screens.mjs`).
- Who may do what, and what is stored, are files in `tests/snapshots/`. Read a change, tell the owner, then `tools\test.ps1 -Accept`.
- Tests run in processes of their own, in memory and on PostgreSQL; none leans on another. One that notices no break
  (`node tools/noticed.mjs --whole --tests`) is removed.
- No test may fail because the computer is busy. A wait is short only where nothing can come however long one waits (a server
  that stays silent); what is to answer is waited for without hurry. `tools\test.ps1` runs the mail tests once more with their
  pretended servers late on purpose (`STRATA_TEST_LATE`): a test that needs a quick server fails every time, not once in hundreds.

## After writing

```
node tools/index.mjs                    rewrite the index (never edit INDEX*.md or REFERENCE.md by hand)
node tools/check.mjs                    the quick checks, a few seconds: after every change
tools\test.ps1 -Quick [-Match <words>]  build and run the tests on both storages, one or two minutes
node tools/check.mjs --all --cross      everything, sanitizers, fuzzing and browser included: before every commit
```

A check that fails is fixed at its cause. `tools/check.mjs` lists at its top what each check asks. PostgreSQL is tested when
`STRATA_PG_ROOT` and `STRATA_TEST_POSTGRES` are set. Inputs that made a fuzzer find something stay in `tests/fuzz/finds/`.

The checks do not prove the code is safe: sanitizers see only what tests run, fuzzers only what their targets read. Nobody
from outside has reviewed it (ROADMAP.md, "Security").
