# Build Strata

How to build it, test it and take in new versions of the code it is built on.

## Build and test

Needs CMake 3.20+, a C++20 compiler, Node.js for the tools and the client, and OpenSSL 3.2 or newer (its libcrypto only). Targets are
Windows and Linux; it is developed and tested on Windows, and Linux support is new.

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
node tools/tests.mjs build/strata_tests   # every test in a process of its own, many at a time
node tools/check.mjs                      # the quick checks; --all --cross builds and tests everything (Windows)
tools\test.ps1 -Analyze                   # the static analyzers alone: cl /analyze, then clang-cl and clang-tidy
```

In Visual Studio (2022 or newer): put a PostgreSQL for Windows (its `bin`, `include` and `lib` folders) in `local/pgsql`, build the client
once (`npm run build` in `client/`), say in `local/strata.conf` which database ([its settings](SERVER.md#the-settings-file-strataconf)), then *File > Open > Folder* on this folder. Choose "Strata server" beside the green arrow
([launch.vs.json](../launch.vs.json)) and press F5: http://127.0.0.1:8700. `main` is at the end of `src/Cli.cpp`; a request
arrives in `Server::Handle` (`src/server/Server.cpp`).

- **PostgreSQL** (libpq) is found by CMake or named with `-DPostgreSQL_ROOT=<folder>`; Strata cannot serve without it. At run time
  `libpq` must be findable, for example with PostgreSQL's `bin` on `PATH`. Tested against PostgreSQL 19.0.
- **OpenSSL** is the first of: `OPENSSL_ROOT_DIR` (`-D` or environment), `-DPostgreSQL_ROOT` (the Windows package carries one), the environment variable
  `STRATA_PG_ROOT`, the system's on Linux. With none of them CMake stops and says so. It is searched again at every configure.
- **Tests on PostgreSQL**: set `STRATA_TEST_POSTGRES` to libpq settings (`host=127.0.0.1 dbname=strata_test user=postgres`, a
  superuser: some tests make users and databases). Each test drops what it made (schemas `strata_test_<run>_...`, and databases
  and users named so), and a run first drops what runs that were cut off left: a run says that it lives in the server's own
  database `postgres`, which the user must be able to connect to. Only names of the whole form the tests give are touched,
  never the database the tests work in. What earlier builds left (names without `_t`) is only said, by `strata_tests --tidy --old`,
  and dropped by `strata_tests --tidy --old drop`, which says each thing it dropped or kept. Still, use a throwaway database, on a
  server of its own with `fsync`, `synchronous_commit` and `full_page_writes` off (minutes instead of an hour); never set these
  where records matter. A run says at its start when the server has too few connections or locks for it.
- Every warning is on and stops the build (`/Wall`, `-Weverything`); the few left out are named with their reason in
  `cmake/StrataApp.cmake` and [.clang-tidy](../.clang-tidy).

## Sanitizers and protections

`strata_target_flags()` in [cmake/StrataApp.cmake](../cmake/StrataApp.cmake) gives the host, every app and the tests the same switches. Set with `-D`
when a build folder is made:

| Setting | Default | What it does |
| --- | --- | --- |
| `STRATA_PROTECT` | `all` | the protections below, or `none`, or a list of their names |
| `STRATA_SANITIZE` | empty | `address` (cl, clang-cl), `address;undefined` (clang-cl), and on Linux `thread` |
| `STRATA_WARNINGS_AS_ERRORS` | `ON` for the host, `OFF` for an app built on its own | a compiler warning stops the build |

| Name | Windows switch | What it stops |
| --- | --- | --- |
| `guard` | `/guard:cf` | a call through a damaged pointer (needs `aslr`) |
| `ehcont` | `/guard:ehcont` | an exception that returns somewhere no `catch` ends (needs `guard`) |
| `cet` | `/CETCOMPAT` | a return to an address other than the caller (the processor's shadow stack) |
| `stack` | `/GS` | a function returning after a buffer on its stack was overrun |
| `sdl` | `/sdl` | unsafe C functions and uninitialised reads at compile time; with cl also a pointer used after `delete` (clang-cl has nothing for that) |
| `aslr` | `/DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT` | code at a guessable address; data run as code |
| `stl` | `_MSVC_STL_HARDENING=1` | an index or size past the end of a standard container |

A name left out is switched off, also where the compiler has it on by itself. None costs more than 5% on the million-row benchmark; a bare
method call costs about half as much again with all of them. `node tools/check.mjs --all` proves them from the built files, and by a
program that breaks each rule and must be stopped. `tools\test.ps1 -Sanitize` runs the whole suite under the sanitizers.

## The code Strata is built on

Strata keeps in `third_party/` the libraries it compiles itself: cpp-httplib (HTTP), nlohmann/json (JSON), pugixml (XML), miniz
(compression), libHaru (PDF) and the Noto fonts. `third_party/pinned.json` holds each one's version, where it comes from and the SHA-256
of every file; `tools/check.mjs` ("pinned") fails when a file differs, is added or is gone. The web client's packages are exact versions,
and `package-lock.json` holds where each comes from (the npm registry only) and its SHA-512; `npm ci` installs just that and refuses
anything else, and `client/.npmrc` lets no package run a script when it is installed. OpenSSL (3.2 or newer, required by the build),
libpq and ICU come from the system or the PostgreSQL package and are taken up by building again: the build says which OpenSSL it used.

Taking in a security fix:

1. Read the library's advisory and its release notes, and download the release from the address in `third_party/pinned.json`,
   checking its signature or checksum where the project publishes one.
2. Put its files in place of the old ones, keeping those named `strataOwn` (Strata's own changes) as they are, unless the fix touches them.
3. `node tools/pinned.mjs --accept <name> <version>` lists the files that changed; read their diff, then correct `versionSaid`.
4. For a client package: `npm install <package>@<version>` in `client/`, then read what changed in `package-lock.json`.
5. `node tools/check.mjs --all --cross`: the build, every test, the sanitizers and the fuzzers.

## Code style

The C++ follows the Unreal Engine coding standard: `F` for classes and structs, `T` for templates, `E` and `I` for enums and interfaces, PascalCase for functions, variables, members and
namespaces, `b` before booleans, braces on their own line around every block, tabs. Model attributes (`_name`, `_inherit`) are written as Odoo writes them, a method's body is
`Name_Implementation`, and standard C++ types, data (`"res.partner"`), JSON keys and the plain C in `Abi.h` stay as they are. `clang-format -i <files>` applies the layout.
