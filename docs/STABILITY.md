# What stays as it is

For whoever builds on Strata: an app, a program that calls it, or a server somebody has to update. What is on this page is kept from
version to version, and tests hold it. [What each version changed](VERSIONS.md) is a list a tool makes from the same tests.

This is kept from **0.9.0** on. 1.0.0 will be the first version the owner calls finished; the promise does not wait for it.

## The version

`strata --version`, `GET /api` and About Strata in the menu under your name say it. It has three numbers:

| Version | What it may do |
| --- | --- |
| Patch: 0.9.0 to 0.9.**1** | Mends. Adds nothing, takes nothing away |
| Minor: 0.9 to 0.**10** | Adds, and says what will go |
| Major: 0.9 to **1**.0 | May take away what was said to go, a year or more before |

The interface apps are built for has a number of its own (now 20). A minor version may add to it. Only a major one stops taking old ones, said a
year ahead; the oldest one taken is 18, and a library built for one before it has to be rebuilt.

## What is kept

| | The promise |
| --- | --- |
| **A built app** | The library of an app built for interface 18 or later runs, not built again. It does what it did |
| **Compilers** | Plain C lies between an app and Strata: each may be built with its own compiler and version |
| **Names** | The models, fields and methods of the apps Strata ships keep their name, a field its type and what it links to, a method what it takes and gives |
| **Requests** | Every address under `/api` stays. A request that worked works, and its answer has the same keys with the same kind of value |
| **Named parts of screens** | A page, a group, a button or a filter that a shipped screen gives a name keeps it, or CHANGES.md says that it goes: what an app or somebody in Studio changed there is then left out, and told |
| **`strata.conf`** | A setting keeps its name, what it takes and what it means; so do its word on the command line and its variable |
| **Data files and views** | Every form that [README.md](../README.md) shows is read as before |
| **The database** | A newer version of the same major opens it where it is and keeps every record. The first start after the update changes it; the older version does not open it again |
| **Another app yours needs** | A later version of the same major is taken as it is. Another major is refused until your app is built for it |

Between two major versions, take a backup and bring it back into the new one, unless its notes in [CHANGES.md](../CHANGES.md) say that it may stay in place.

New things come beside the old: read an answer by its keys, and pass over those you do not know.

## What is not

- The source of the headers. An app that is built again may have to change a line. The headers of `include/Strata` and `apps/base/models` are
  all an app may use (`include/Strata/REFERENCE.md`, made by every build, lists what they have). `Host.h`, `Server.h` and everything in `src/`
  are Strata's own.
- Names that begin with `_`, the wording of messages, how screens look, and what a setting is when `strata.conf` does not say (a change of it is told).
- The names in apps others make: those are theirs to keep.
- How pages of an answer, limits on requests and errors look: that comes with its own description.
- A hole in the security. What has to go to close it goes at once, and CHANGES.md says so. An app built without a protection the server now asks
  for is refused until it is built again, or let through by the administrator: `strata apps check --run-anyway <app>`.

## How something goes

1. A minor version says that it will go, what to use instead and in which major version. From then on it still works, and whoever uses it is told:

   | Who | Where |
   | --- | --- |
   | A program that sends requests | Each answer has the header `Warning: 299 strata "field sale.order.name is deprecated and goes in Strata 2.0.0: use ..."` |
   | Who looks at `GET /api/models/<model>` | `deprecated` beside the field or method |
   | Who runs the server | A notice in Settings, once; for a setting, a line at the start |
   | Who built an app that overrides it or works something out from it | `strata apps check`, and the start |

   Code inside an app that only reads the field or calls the method is not seen by any of these. `VERSIONS.md` lists all that will go.
2. A year goes by at least.
3. The next major version leaves it out.

## Who watches

| What | Held by |
| --- | --- |
| Built apps, data files, views | Apps in `tests/released`, built with the headers of their day and run by the tests "released: ..." |
| The interface | `node tools/interface.mjs`: it is only added to |
| Compilers | `node tools/check.mjs --cross`: apps of other compilers run in the same tests |
| Names, settings, requests, parts of screens | The program writes them out (`tests/snapshots/promised-*.txt`), and `node tools/versions.mjs` compares them with those of every version released |
| Settings files and databases | One of each version in `tests/versions`, read by the tests "versions: ..." |

A line that goes without a word in CHANGES.md, or before its year is over, fails `node tools/check.mjs`.

**To say that something goes**, add a line to `Deprecations()` in `src/basics/Version.cpp`. That is all: the warnings, the lists and the check read it.

**To release a version**, run `node tools/versions.mjs --release <strata program> <database>` and, when it brings a new interface,
`node tools/interface.mjs --release`. Then raise `StrataVersion` in `src/basics/Version.h`.
