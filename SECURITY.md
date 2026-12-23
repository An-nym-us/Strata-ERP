# Reporting a security hole

Please do not open a public issue for a security hole. Report it privately through GitHub:
**Security › Report a vulnerability** on this repository
(https://github.com/An-nym-us/Strata-ERP/security/advisories/new).

Say what you found, how to make it happen again, and what someone could do with it. A short proof is welcome; please do not
read, change or delete other people's data to make one, and do not test against a server that is not yours without its owner's
permission.

You will hear back within a week. When the hole is fixed, the fix is described in CHANGES.md, and you are named there if you
wish.

## What is covered

The code on the `prometheus` branch: the server, the apps in `apps/`, the web client in `client/`, the installer and the tools
that ship with them. Strata has no released version yet, so only the newest code receives fixes.

## Where Strata stands

Strata is young and has not been reviewed by anyone from outside. Its checks (tests on every changed line, fuzzing of what it
reads, sanitizers, static analysis) find a great deal, but they do not prove it safe. Do not run it where a break-in would
hurt until an outside review has been done.
