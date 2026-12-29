# Print helper

A small program that does the work of the Print Station screen without a browser left open. It logs in to
Strata as the printing account, asks every three seconds for the documents sent to that account's printers, prints
them one after the other through the operating system and says a job is printed only when the print command succeeds.
It says so until the server has heard it, as the job would be printed again otherwise. A job that failed waits a minute
and is tried again. Several helpers, or helpers beside a Print Station screen, may use
one account: each job goes to one of them.

A printer that is deleted or given to another account while it runs does not stop the others. When the account cannot log
in any more (another password, archived, two-factor sign-in) the program ends, and names the job that printed without the
server having heard so, as that one may print again.

## Requirements

- Node.js 26 (the project's version, in .node-version); no npm packages are needed.
- The whole Strata checkout, not this folder alone: the helper uses a file of `client/src/shared` too.
- A Strata printing account with no two-factor sign-in and at least one printer whose **Printing account** is that
  account (Settings, Printers). The account works in the printer's company.
- Network access to a Strata server: `https://` anywhere, or plain `http://` only on `localhost`, `127.0.0.1` or
  `[::1]`.
- Windows: [SumatraPDF](https://www.sumatrapdfreader.org/) and a default printer in Windows. `SUMATRA_PDF` must be the
  full path of an existing `SumatraPDF.exe`; without it the helper refuses to start.
- Linux: CUPS with the `lp` command on `PATH`. `PRINTER_NAME` selects a printer with `lp -d`; without it `lp` uses the
  default printer.

The helper reads settings only from these environment variables: `STRATA_SERVER`, `STRATA_PRINT_LOGIN`,
`STRATA_PRINT_PASSWORD`, `SUMATRA_PDF` (Windows only) and `PRINTER_NAME` (Linux only). It never puts the password in
its command line, logs or files. Enter it through a prompt or configure it in the service's environment so it does not
end up in shell history.

## An account of its own

The helper hands whatever the server sends to the print program, which reads it with the rights the helper has. So that a server
somebody took over, or a flaw in the print program, reaches nothing else on the machine, give the helper an account of its own:

- **Windows:** a standard user (not an administrator) who owns no files and may read only the checkout, Node.js and SumatraPDF.
  Set its default printer once, then run the helper as that user, for example as a scheduled task "At startup" of that account.
- **Linux:** a system user without a login shell (`useradd --system --shell /usr/sbin/nologin strata-print`), and a service with
  `User=strata-print`, `NoNewPrivileges=yes`, `ProtectSystem=strict`, `ProtectHome=yes` and `PrivateTmp=yes`.

Run as root or with an administrator's full rights it warns at its start, and goes on.

## Start on Windows

In PowerShell, from the Strata checkout:

```powershell
$env:STRATA_SERVER = 'https://strata.example.com'
$env:STRATA_PRINT_LOGIN = 'print-station'
$env:SUMATRA_PDF = 'C:\Program Files\SumatraPDF\SumatraPDF.exe'
$given = Read-Host 'Printing password' -AsSecureString
$env:STRATA_PRINT_PASSWORD = [System.Net.NetworkCredential]::new('', $given).Password
node .\tools\print-helper\print-helper.mjs
```

## Start on Linux

In Bash, from the Strata checkout:

```bash
export STRATA_SERVER='https://strata.example.com'
export STRATA_PRINT_LOGIN='print-station'
read -rsp 'Printing password: ' STRATA_PRINT_PASSWORD
echo
export STRATA_PRINT_PASSWORD
# Optional: select a printer instead of the system default.
export PRINTER_NAME='FrontDesk'
node tools/print-helper/print-helper.mjs
```

Press Ctrl+C to stop (SIGTERM is handled the same way). Unfinished work is abandoned without marking it printed, that a
document did print is still said (for five seconds at the most), and the temporary folder is removed.
