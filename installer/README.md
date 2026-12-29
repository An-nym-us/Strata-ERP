# Strata installer

Two scripts that set up a Strata server on a fresh computer and update one that is there:

- `installer/install.ps1` for Windows 10 and 11 and Windows Server (Windows PowerShell 5.1, as administrator)
- `installer/install.sh` for Debian and Ubuntu (bash, as root, with apt and systemd)

They ask before each step, show or describe the plan before anything is applied, and let each step be skipped. `-Check` and `--check` ask and change nothing and
say what a run would do. **Neither has been run on a real computer yet**: [TRY-IT.md](TRY-IT.md) is how to do that on a virtual
machine to throw away. Their parts are tested by `tools/tests/install-*.test.mjs`.

## 1. Make a release

Build Strata and its web client, then:

```
node tools/release.mjs <build folder> <new folder>
```

It copies what belongs to a release and writes `strata.sha256`, the hash of every file in it:

```
strata.exe or strata     the program
*.dll or *.so*           the libraries it needs beside it
apps/                    the apps (*.dll or *.so)
client/dist/             the built web client
strata.sha256            as sha256sum writes it: <64 hexadecimal digits>  <path>
```

The installers copy exactly what stands in that list, refuse a file that is not in it or has another hash, and never copy settings, data or keys.

- **Windows:** `strata.exe` needs the Microsoft C++ runtime, which a fresh Windows does not have, and libpq, OpenSSL and their own libraries. The tool takes the runtime from Visual Studio and refuses to make a release that lacks a library.
- **Linux:** build on the same release of the same distribution as the server's: the program uses that distribution's ICU, C and C++ libraries. It needs **OpenSSL 3.2 or newer**. Debian 13 and Ubuntu 26.04 have one; Ubuntu 24.04, 22.04 and Debian 12 have 3.0. There, build against an OpenSSL of your own (`-DOPENSSL_ROOT_DIR=<folder>`): the build puts `libssl.so.3` and `libcrypto.so.3` beside the program, which looks there first, the tool puts them in the release, and bringing them up to date is then yours to do.

The server loads only the app libraries a list names (`apps_allowed`). A release whose program does not know that setting is refused.

### Where the release has to lie

Who can change the release can have the administrator run anything, so it is refused unless nobody else can write in it, in any file of it, or replace it from a folder above. A folder made in `C:\` or on a data disk is **not** such a place: Windows lets every user change what lies there. Copy it as administrator:

```powershell
Copy-Item D:\strata-release "$env:ProgramFiles\Strata-release" -Recurse
```

```bash
sudo cp -r strata-release /opt/strata-release
```

Links, junctions and files with a second name (hard links) are refused.

## 2. Run it

```powershell
# Windows PowerShell opened with "Run as administrator"
powershell -NoProfile -ExecutionPolicy Bypass -File .\installer\install.ps1 -Check -ReleaseDir "$env:ProgramFiles\Strata-release"
powershell -NoProfile -ExecutionPolicy Bypass -File .\installer\install.ps1 -ReleaseDir "$env:ProgramFiles\Strata-release"
```

```bash
sudo bash installer/install.sh --check --release-dir /opt/strata-release
sudo bash installer/install.sh --release-dir /opt/strata-release
```

Keep the scripts too where only administrators can write while they run: they run as administrator.

Before anything of Strata is changed, the release's program is started once in a folder of its own, writes a settings file and seals a throwaway password. A missing library, or an OpenSSL that is too old, is found there and not by a service that cannot start. On Linux the installer first offers to install the packages the program lacks (`libpq5`, `libicu`).

### Who may reach the server

Strata answers this computer only (`127.0.0.1`) unless you choose another `http_interface`. Neither script touches the firewall by itself; at the end it says which port is reachable from where. To let others in, name them:

```
-AllowFirewallFrom LocalSubnet            Windows: also Any, an address or a network, several with commas
--allow-firewall-from 10.0.0.0/8          Linux: also any or an address; may be given again; needs ufw, switched on
```

## 3. What it asks and does

First install: PostgreSQL yes, Redis no, program yes, settings yes, service yes. Update: only the service yes, and the program when `-ReleaseDir` or `--release-dir` names a release or an update before failed after it may have changed the database; and, where a database manager has none yet, the user that backups are brought back as.

Before Strata starts, every port it will open has to be free: the HTTP port, and with ACME also the one where the certificate authority asks (80).

### PostgreSQL

It installs a server or uses one that is there. An old one is used with a warning: the least releases without a security hole known in December 2026 are 18.7, 17.12, 16.16, 15.20 and 14.25.

- **Windows, new server:** takes an official EDB installer, by its `https://` address or as a file. Its name and SHA-256 have to stand in the table at the top of `install.ps1` (**whoever looks after Strata fills that in**; without it every installer is refused) and its signer has to be EnterpriseDB. It is copied into a new folder only administrators can change, and held open from the hash check until it has run. It gets a throwaway `postgres` password on its command line; the one you typed is set as the very first thing afterwards, so that a run that fails later can be repeated with it. When even that fails, the installer says that the new PostgreSQL has to be removed first. PostgreSQL then listens on `localhost` only.
- **Linux, new server:** the distribution's `postgresql` and `postgresql-client`, unchanged, on port 5432 of this computer.
- **Role:** may log in, and may make databases when `dbfilter` or `list_db` needs it; never a superuser. Passwords become SCRAM-SHA-256 verifiers on this computer, so no password is sent in SQL. A role that is there is checked and left alone, password included; one with more rights is refused.
- **Database:** with `db_name`, one of the role's own, closed to `PUBLIC`. With `dbfilter` none is made; the database manager makes them.

Database passwords may hold only printable ASCII characters without spaces.

### The database manager

The database manager (`dbfilter` with `list_db`) brings no backup back without a PostgreSQL user of its own for it: a backup is SQL that somebody else may have written, and that user is as far as it gets. The installer makes it, on a first install and on an update, unless the settings name one in `db_restore_user`; one that is named stays as it is, password included. A server with one database has no manager, and none is made. On PostgreSQL 14 none is made either, for Strata brings no backup back there: the installer says so and goes on, and asks again on its next run.

- **Name:** `db_user` with `_restore` behind it, so `strata_restore` as a rule. Another installation on the same PostgreSQL has another `db_user`, and so a user of its own.
- **Rights:** it may log in, and nothing else: no superuser, no databases, no roles, no replication, a member of nothing. `db_user` is made a member of it, which the server needs to take over what a backup made. At the end the installer asks PostgreSQL what the server asks before each restore, in the same words.
- **Password:** made at random. It is shown nowhere, goes to PostgreSQL as a SCRAM-SHA-256 verifier over standard input, and stands in `strata.conf` alone.
- **`temp_file_limit`,** what its temporary files may take of PostgreSQL's disk: a quarter of what is free there when it is made, between 100 MB and 50 GB. Building an index sorts in such files, so it cannot be small; and a wrong backup must not fill the disk every database is on. PostgreSQL counts each of its processes by itself and builds a large index with up to three, hence a quarter. When PostgreSQL is on another computer, or will not say where its data is, it is 10 GB. To change it, as a superuser in `psql`: `ALTER ROLE strata_restore SET temp_file_limit = '20GB';`
- **`log_min_messages = 'fatal'`,** so that no backup can fill the disk with PostgreSQL's own log: what is in a backup may write there as often as it likes, and neither Strata nor `temp_file_limit` counts that. What goes wrong in a restore is in Strata's log all the same.

This needs PostgreSQL's administrator. Step 1 asks for that anyway; an update asks for it alone, and on Linux not even that when the PostgreSQL is on this computer and lets root in as `postgres`. An administrator who is no superuser, as with a hosted PostgreSQL, can make the user but not set these two: the installer goes on and shows the statements for whoever can.

A role of that name that is there already is taken over, with a new password, when it is what the server would accept and `db_user` is its only member: an earlier run that failed left it. Any other is left alone with a warning; make a user as above by hand then, and write its name and password into the settings. The same goes for a `db_restore_user` in the settings that the PostgreSQL you moved to does not know.

### Redis

Only for several servers that share one. On Windows nothing is installed; give the address of one. On Linux it can install the distribution's `redis-server` (6 or newer) and give Strata a user that may only send and hear on the channels `strata:*`, with the default user switched off. **A Redis that is already there is never changed**, for other programs may use it: the script prints the `ACL SETUSER` line for whoever looks after it.

### Program

Goes to `C:\Program Files\Strata\program` or `/opt/strata/program`. The one before stays beside it as `program.previous`, one that failed as `program.failed`.

`apps.allowed` in it lists the apps of the release with their hashes. For an app of your own, put the library into `apps` there and run `strata apps allow -c <settings> --library <file>` as administrator or root. An update keeps such apps and says so; one no list allows stops the update before it begins.

### Settings

`C:\ProgramData\Strata\strata.conf` or `/etc/strata/strata.conf`. Only administrators and the service can read it. An update changes the settings below and keeps every comment, section and other setting; the file before it stays as `strata.conf.previous`. The master password is sealed by Strata itself.

| Setting | Default shown / rule |
| --- | --- |
| `db_host` | Existing value, else `localhost` |
| `db_port` | Existing value, else `5432` |
| `db_user` | Existing value, else `strata`. A new one is a lower-case PostgreSQL name; the one the settings have may also hold capitals, dots and hyphens |
| `db_password` | Hidden. Existing value kept on Enter; a new/changed value is asked twice and must be at least 12 characters |
| `db_sslmode` | Existing value when the host is unchanged, else `prefer` for a loopback host and `verify-full` for another host; one of `disable allow prefer require verify-ca verify-full`. Used for both application and administrator connections |
| `db_name` | Existing value, else `strata`; empty when `dbfilter` is used. The rule for names is that of `db_user` |
| `dbfilter` | Empty for one database; when serving many, existing value or `%d` |
| `list_db` | Existing value, else `True`; controls the database manager (mainly with `dbfilter`) |
| `db_restore_user`, `db_restore_password` | Not asked for. Existing values are kept; else, where there is a database manager, the user made for bringing backups back (above). No line without one |
| `redis_url` | Only when the servers share a Redis: `redis://` to this computer only or `rediss://` to another; database 0 to 15; no credentials in it |
| `redis_user` | Only with shared Redis: the Redis ACL user name; may stay empty |
| `redis_password` | Only with shared Redis: hidden. Existing value kept on Enter; `-` clears; a new value is asked twice; may stay empty |
| `redis_ca_file` | Only with shared Redis: absolute path to an existing PEM file for a private CA, readable by Strata; empty for the system's |
| `http_interface` | Existing value, else `127.0.0.1` |
| `http_port` | Existing value, else `8700` |
| `https` | Derived from the HTTPS mode: `False` for plain loopback HTTP, `True` with Strata's own certificate, a provided certificate or ACME |
| `certificate` | Empty unless HTTPS mode is `certificate`; full path to a PEM certificate |
| `certificate_key` | Empty unless HTTPS mode is `certificate`; full path to its private key, which no ordinary account may read. The service must be able to: on Windows the installer gives `StrataSvc` read access to the certificate, the key and the Redis CA file; on Linux it checks, and says which `chgrp strata` and `chmod 0640` are missing |
| `acme_directory` | Empty unless HTTPS mode is `acme`; default `https://acme-v02.api.letsencrypt.org/directory` |
| `acme_names` | Empty unless ACME; comma-separated internet names; required for ACME |
| `acme_email` | Empty unless ACME; may stay empty |
| `acme_agree_terms` | Empty unless ACME; an `https://` terms URL you explicitly type after reading and agreeing |
| `data_dir` | Windows `C:\ProgramData\Strata\data`; Linux `/var/lib/strata/data`; full path |
| `files_dir` | Existing value, else blank: then Strata keeps files in `<data_dir>/filestore/<db_name>`; always blank with `dbfilter` |
| `secrets_dir` | Windows `C:\ProgramData\Strata\secrets`; Linux `/var/lib/strata/secrets`; full path for the key that seals stored secrets |
| `pg_path` | The folder with `pg_dump` and `pg_restore`, which the database manager needs for backups: the existing one while it has both, else that of the PostgreSQL found here; empty, with a warning, when there is none that only root or administrators can change |
| `apps_allowed` | Always `<program folder>/apps.allowed`, the list of the app libraries the server may load (section 3) |
| `addons_path` | Existing value, else `<program folder>/apps`; must be inside the Administrators-only (Windows) or root-owned non-writable (Linux) program folder |
| `client_dir` | Existing value, else the built client folder in the new/current program: `<program>/client` or `<program>/client/dist`; must be inside the same protected program folder |
| `admin_passwd` | Not written in plain text. Sealed by `strata master-password -c <configuration>`; on an update the existing sealed value is kept unless you choose to change it |
| `limit_time_real` | Existing value, else `120`; whole number `0` to `86400` |
| `limit_memory_mb` | Existing value, else blank: Strata works out what suits the computer; whole number `0` to `1048576`. `0` is no limit, and every start warns of it. Installers before 2026-12-23 wrote it by themselves: an update that finds one says so and offers blank |
| `max_cron_threads` | Existing value, else `2`; whole number `0` to `64` |
| `sentry_dsn` | Hidden, optional, empty if not set; Enter keeps existing, `-` clears |
| `monitor_url` | Existing value, else empty (disabled) |
| `monitor_key` | Hidden, empty if no URL; otherwise required, 32–512 printable ASCII characters without spaces |
| `monitor_name` | Empty if no URL; otherwise optional, 1–64 letters/digits/dots/underscores/hyphens |

The data, files and secrets folders have to lie below `C:\ProgramData\Strata` or `/var/lib/strata`, and the secrets apart from the other two. The installer moves no data: it refuses another folder while the present one holds anything.

A certificate must not lie in `/home`, `/root`, `/run/user` or `/tmp`: they are closed to the service. `/etc/strata` is a good place.

### The first login

Where it starts a server with one database, the installer asks for **the password of Strata's administrator** (login `admin`, at least 12 characters) and has Strata set it before the first start. Without it nobody gets into a new database but with a code, which on Linux stands in the journal and on Windows nowhere. The password is on no command line and in no file: it goes to `strata passwd admin` over standard input, on Windows through a pipe that `StrataSvc` alone may read. A later run asks too: Enter means yes as long as the administrator has no password of their own, and no after that.

To set it later, which also helps an administrator who is locked out:

```powershell
# a window opened as administrator
& "$env:ProgramFiles\Strata\program\strata.exe" passwd admin -c C:\ProgramData\Strata\strata.conf
```

```bash
sudo -u strata /opt/strata/program/strata passwd admin -c /etc/strata/strata.conf
```

With `dbfilter` you make the first database in the database manager, with a login and password of your own for it. It asks for the master password, and its address has a key that is new at each start, in `database-manager.txt` in `data_dir`. At its end the installer prints the command that shows it.

### Service, Windows

A scheduled task, `Strata Server`, that starts with the computer and runs as the local account `StrataSvc` (`strata.exe` is no Windows service of its own yet, ROADMAP 471).

- The account has a random password that is shown nowhere. It is no administrator, may run as a batch job, and may not log on at the keyboard, by remote desktop or over the network. A domain's group policy can replace these rules; then the task does not start.
- `C:\ProgramData\Strata` is changed by administrators and Windows alone. In the data, files and secrets folders the service may change everything inside, and not the folders themselves.
- Task Scheduler keeps nothing of what the server says, sets no limit on memory (`limit_memory_mb` does), and stops it without warning; PostgreSQL then undoes the unfinished transaction.
- A folder `C:\ProgramData\Strata` that somebody made before the installer is refused, and so is anything in it that others own or can change.

### Service, Linux

`strata.service`, as the system account `strata`, which has no shell and no other group. It may write in its home, data, files and secrets folders and nowhere else, has no capability but, for a port below 1024, the one to open it, and reaches no cloud metadata address. The whole list is in `service_unit_text` of `install.sh`. Change it with `systemctl edit strata.service`, which updates leave alone. What the server says: `journalctl -u strata`.

| Path | Owner and rights |
| --- | --- |
| `/opt/strata` | `root:strata`, the service reads |
| `/etc/strata`, `strata.conf` | `root:strata`, `0750` and `0640` |
| `/var/lib/strata` | `root:strata`, `0750` |
| home and secrets below it | `strata:strata`, `0700` |
| data and files below it | `strata:strata`, `0750` |

## 4. Run it again

**To update,** give the new release. The order is: check the release and that no app is lost; switch the service off and stop it, in whatever state it is; on Windows refuse to go on while anything else runs as its account; `pg_dump` of every database, the database manager's own (`strata manager <db_user>`) too, into `C:\ProgramData\Strata\backups` or `/var/backups/strata`, for administrators only; switch program and settings; start, and wait until Strata answers. Only then does it start with the computer again. For a server that was off before, it asks whether to start it; Enter leaves it off, unless an unfinished run switched it off.

**When the new version fails,** program and settings come back and the old server starts again. If the new version may already have changed the database, the old one is **not** started over it and stays switched off: run the installer again with a repaired version, which starts Strata again, or restore the backup that is named and then switch it on. The next run knows of this, after a power cut too: Enter alone then never starts the old program, for it asks for a release, and without one it leaves Strata off. PostgreSQL, Redis and packages set up in the same run stay.

**A first run on a database that already holds data** (of another computer, or of settings that were lost) backs it up too before Strata starts with it. When it cannot look, it stops.

**From one database to many, or back:** the installer goes through the settings again, for those of the one do not fit the other.

**After a first install that failed,** put right what it named and run it again. The account stays, because the folders are its own; on Windows it gets a new password. A database role that was made keeps the password you gave, so give the same one.

**The environment** of whoever starts the installer is not used: settings of PostgreSQL, Strata, OpenSSL, Kerberos and the like are taken out of it, and on Windows the `PATH` is Windows' own, but for finding `psql.exe` in a folder only administrators can change.

**`--upgrade`** (one database only): names of apps whose data files are to be loaded again. Leave it blank for a normal update, which upgrades by itself. Name them once for a database of before 23 December 2026 whose apps changed without a new version: Strata only notes their builds at its first start. It runs as the service's account; on Windows in a task of its own, `Strata Upgrade`, which is removed afterwards.

## 5. Take it off

[TRY-IT.md](TRY-IT.md) has the commands for both: first those that take off the program and the service and keep everything people entered, then, under a heading of their own, those that delete it.

## Known gaps

- `strata.exe` is no Windows service of its own (ROADMAP 471).
- The Windows PostgreSQL installer's name and hash are to be filled in (ROADMAP 357).
- Other distributions are refused. What differs there is only the packages (`install_postgres_packages`, `invoke_redis_step`, `library_package`).
- Places that need a judgement about safety are marked `# review:` in both scripts.
