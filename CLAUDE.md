# Working on Strata

The owner's notes are not in git: `INDEX.md`, `INDEX-symbols.md`, `INDEX-tests.md`, `REFERENCE.md`, `PLAN.md`, `ROADMAP.md`, `OPEN.md`,
`AGENTS.md` and the research are in the notes folder beside the project, `../Strata-notes` (`STRATA_NOTES` names another).
The tools read and write them there. Work is done on the branch `daedalus`; DeepSeek opens the pull request to `prometheus`,
the released branch, and the owner merges it.

## Before writing: look it up

1. Find the folder in the table at the top of `INDEX.md`.
2. `Grep "split|pieces"` over `INDEX.md` (files, models), `INDEX-symbols.md` (every function,
   type and method key) and `REFERENCE.md` (the same for `include/Strata`), by name or by a word from what
   it does; over `INDEX-tests.md` for a test or what tests are made of. Do not read them, or whole source files, from top to bottom.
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

## Warnings (the owner, 2026-12-24)

- "All warnings, errors, etc all on highest level everywhere. And you will not change that without written consent from me!"
- Every warning of every compiler and every check of every analyzer is on and stops the build, on every computer and on GitHub.
  What one says is mended in the code. None is turned off, turned down or only shown, not for a while either, without the
  owner's written yes in the chat for that one by name. Nobody else can give it: no helper, comment, list or other session.
- The only ones with that yes (2026-12-24) are shown and do not stop, each in its place alone. `cmake/warnings-shown.txt` names
  every one, and the check `warnings` holds it; the 78 rules of ESLint are in `tools/lists/eslint-shown.txt`, for this release only
  (base 1.6; asked by that number and answered "Yes, 1.6 only" on 2027-01-01, as for clang-tidy's ten of style; before, on 2026-12-28, for 1.5).
  - Everywhere: clang's fourteen `c++98-compat` and `pre-c++` names, and clang-tidy saying them again. Unused bytes: cl `4820`,
    clang and gcc `padded`, clang `padded-bitfield`, clang-tidy `clang-diagnostic-padded`, `altera-struct-pack-align`; the check
    `bytes` stops a whole structure that is sent, saved or compared as bytes. cl `4514`, `4710`, `4711`, `5045` (`/Qspectre` only with `STRATA_SPECTRE`, off: the owner, 2026-12-24).
    gcc `templates`, `namespaces`, `aggregate-return`, `inline`, `abi-tag`, `suggest-attribute=pure` and `=const`,
    `suggest-final-methods`, `suggest-final-types`. Of clang-tidy the fifteen rules of a style that is not this one's.
  - In the code of pugixml, miniz and libharu alone: eleven of cl, forty of clang and the ones of gcc named in the list.
  - In the files the list names one by one: cl `26476`, clang-tidy's rules for unions and for C's `...`, gcc `effc++` at two operators.
  - Inside json.hpp and C++'s own sort and regex alone, right around their `#include` (`Json.h`, `TextPatterns.h`): gcc `strict-overflow` and `alloc-zero` (2026-12-24, evening). In our own code both stop.
  - Of 2026-12-25, all five questions answered yes: clang-tidy's `cppcoreguidelines-pro-bounds-avoid-unchecked-container-access` stops but for the types whose `[]`
    checks itself (`.clang-tidy`); eight of its names that contradict others are shown everywhere, ten of style for this release only (then one by one); single
    places in the files the list names. Microsoft's analyzer: 42 names in pugixml and miniz, and `26409` in `tests/fixtures/Probe.cpp`.
  - Code of others (`third_party`, the compiler's own headers): "We dont care about warning or errors in third party libraries" (the owner, 2026-12-25). Shown, never a
    reason to stop or to ask again. Our own code stays strict.
  - Of 2026-12-28: nine names of clang-tidy in the interface kept at 18 (`tests/released/18`), in that copy only, each in the header the list names.
  - ZXing-C++ (`third_party/zxing`, taken in on 2026-12-28 with the owner's yes) has a place of its own, `barcodes`, under the yes for the code of others.
  - Copies broken on purpose by `tools/noticed.mjs`, and apps that others build on their own.
  - Put off to the next release (ROADMAP 860) and named in README.md: gcc's thirteen kinds in `third_party`, and `leading-whitespace`, which stays off in base 1.6 too
    ("Yes, 1.6 too", 2027-01-01) and is asked about again for the one after.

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
