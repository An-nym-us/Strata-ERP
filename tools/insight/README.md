# Strata Insight

Press or point at something in Strata, and a second window shows which functions run, in the order they run, each at its place in
the code: the web client's and, through the request, the apps' and the engine's.

```
node tools/insight.mjs -- -c local/strata.conf           builds the traced server and starts it, the client and the window
node tools/insight.mjs --client http://127.0.0.1:8700    the client's functions alone, against a server that runs already
```

Then open Strata at http://127.0.0.1:5174 and the Insight window at http://127.0.0.1:5175, side by side. The first build compiles
the whole server; later ones only what changed. `--no-build` starts it as it was built last. What stands after `--` goes to
`strata serve`. It needs the client's packages (`npm ci` in `client/`).

- **A press** shows what really ran. It walks through the steps by itself, and the code follows; Space stops it, Up and Down go
  step by step. A loop is one step with how many times it ran.
- **The pointer resting on something** shows what it did the last time it was pressed. If it was not pressed yet, it shows what the
  code says it would do. That is a guess: what stands under a condition is marked "only if", and a call that cannot be told by its
  name alone is left out.
- **Client, Apps, Engine** choose whose functions are shown. The engine is off at first: one press is easily a hundred thousand of
  its functions.

## How it works

The project's own files are only read. The server is built from a copy (in `build-insight/`, on Windows in the temporary folder;
`STRATA_INSIGHT` names another) in which each function begins with a line that says so. The client gets the same as Vite hands it to
the browser. A request carries a number, so what the server does stands under the function that asked.

## What it does not show

- Functions worked out while compiling, the engine's one-line functions, functions without a name that a list calls for each entry,
  and the code that counts memory or writes down a crash.
- Work the server does on other threads, as background jobs, and the editors that Studio and Website bring themselves.
- What functions are given or answer. Nothing typed into Strata is sent to the window.

Times are those of a build that is not optimised and writes everything down: good for comparing, not for measuring. Use a database
to try things in, not one that matters: a press does what it always does.
