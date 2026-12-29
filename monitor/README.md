# Strata monitor (alpha)

> Sorry, I know this is AI slop, and I apologize. It's really just for testing.

**In alpha testing.** Try it beside your servers, and do not rely on it alone to notice that one is down. Its settings, its page and what it keeps may change with any version.

The Strata monitor is a standalone hub that runs on a machine of its own, never inside Strata. It listens at its own web address, receives a report from every Strata server every second, reads many PostgreSQL servers directly, and keeps recent history in its own PostgreSQL database. It never writes to the ERP's database.

It uses Node ES modules and one npm package, `pg`, pinned to an exact version. The page uses plain HTML, CSS, DOM building and SVG drawn by the page itself; there is no front-end framework, build step or CDN.

## Run the hub

Requirements: Node 22 or newer and a PostgreSQL database for the hub's own history. The hub creates its tables if they are missing, but the history database itself must already exist.

```powershell
cd monitor
npm ci
Copy-Item monitor.conf.example monitor.conf
# edit monitor.conf: the password file it names, and a [viewer:<login>] with what node hub.mjs --hash-password writes
node hub.mjs
```

Open `http://127.0.0.1:8790/`. `node hub.mjs -c some-other.conf` or `node hub.mjs --config some-other.conf` chooses another settings file; without an option the hub reads `monitor.conf` beside itself. The monitor page and API answers carry:

- `Content-Security-Policy: default-src 'self'; frame-ancestors 'none'`
- `X-Content-Type-Options: nosniff`
- `Referrer-Policy: no-referrer`

Only the files `/`, `/page.js`, `/page.css`, `/login` and `/login.js` are served from `page/`. Request paths are matched against that fixed list without joining request text to a file path.

## Running the hub on its own machine

Run the hub on a small machine dedicated to monitoring, with its own PostgreSQL history database, reachable only by that machine. The Strata servers and the PostgreSQL servers it watches reach it over the network; the hub needs no Strata installation of its own.

### Listen address, port and TLS

Set the address and port in `[options]`. `127.0.0.1` is for local use only; on its own machine use the hub's private address (or `0.0.0.0` to listen on every interface), and choose one port such as `8790`:

```ini
[options]
http_interface = 0.0.0.0
http_port = 8790
tls_certificate = monitor.crt
tls_key = monitor.key
```

`tls_certificate` and `tls_key` are the PEM certificate (with its chain) and private key for the name the Strata servers use, such as `hub.example.com`; relative names are resolved from the folder holding `monitor.conf`. On a non-loopback address it will not start without at least one `[viewer:<login>]` section and encryption: `tls_certificate` and `tls_key`, or `proxy_from`, the proxy that encrypts in front of it (see "Behind a proxy" below). TLS 1.2 is the minimum.

Use a certificate from a public authority, or one from your own authority. For your own authority, the certificate must name the hub's host name, and the hub machine's service account must be the only account able to read `tls_key` (for example, mode `0600` or `0640` on a private group). The certificate and key are read once at startup, so restart the hub after replacing them. Prefer an ECDSA key (`openssl ecparam -name prime256v1 -genkey`): each new connection costs the hub one signature, and an RSA one costs many times more.

### Firewall

The hub has one TLS port and serves both the report endpoint and the page on it. Restrict that port with the host firewall (and any cloud firewall) so it is not open to the internet:

- allow TCP `8790` from each Strata server's address and from the administrators' addresses or VPN only;
- let no other source reach it;
- allow the hub to reach each watched PostgreSQL server's port (usually `5432`), and allow the hub's history PostgreSQL to be reached only by the hub.

**What only a firewall or a proxy can stop.** The hub holds what one stranger, one network and all strangers together may cost it, and keeps the places of the servers that report and of the viewers. It cannot do more than its computer and its line can:

- a flood that fills the network line, or connections faster than the computer can close them, stops the hub like any other server;
- somebody behind the *same address* as a server or a viewer (one office, one VPN, one Docker gateway) shares that address's numbers, since nobody is known before the first request: enough new connections from there keep the others of that address out;
- while very many networks guess passwords at once, or open connections at once, a browser that never logged in may have to try again; known browsers and servers go on.

So close the port to strangers. The limits are for the day the firewall has a hole.

The two endpoints also check their own callers: `/report` needs the server's report key and the page needs a viewer login. If the firewall must separate the Strata servers' network from the administrators' network, put a TLS reverse proxy in front and publish only `/report` to the Strata servers and only the page and its APIs to the administrators; see "Behind a proxy" below.

### Each Strata server

On every Strata server put its own key and the hub's address in `strata.conf`. The key is the text in that server's `key_file` on the hub, from its `[server:<name>]` section:

```ini
monitor_url = https://hub.example.com:8790/report
monitor_key = <the key in this server's key_file>
monitor_ca_file = monitor-ca.pem
```

- `monitor_url` is `https://hub.example.com:<http_port>/report`; plain `http://` is accepted only for `localhost`, `127.0.0.1` or `[::1]`. The path `/report` is the endpoint the hub listens on.
- `monitor_key` must be the same text as the hub's `key_file` for that server. Give each Strata server a key of its own: it is refused under every name that does not have it. Several `[server:<name>]` sections may name the same `key_file`, for servers set up together; whoever holds that key can then report under all of their names.
- `monitor_ca_file` is a PEM file on the Strata server holding the authority that signed the hub's certificate. Set it when the hub uses a certificate of your own (a private authority); leave it empty when the system's trusted authorities already know the certificate. The hub's certificate must name the host in `monitor_url`.
- `monitor_name` is optional; without it the server reports under its computer's name, and a server behind a front door reports each database as `<name>.<database>`: write those databases in `databases` of its section on the hub, or their reports are refused.

### Watched PostgreSQL over TLS

On the hub's machine, a watched PostgreSQL or history database whose `host`/`db_host` is not this computer (`localhost`, `127.x.x.x`, `::1` or a socket folder) is reached only over TLS, with its certificate checked against the system's authorities or the `ca_file`/`db_ca_file` you give. Configure each watched PostgreSQL server with:

- `ssl = on` and a server certificate whose name matches the `host` the hub uses;
- a `hostssl` entry for the read-only login in `pg_hba.conf`, limited to the hub's address;
- the authority that signed the server certificate in the watch's `ca_file`, or `db_ca_file` for the history database, when it is not a public authority.

The watch login is a member of `pg_monitor` and defaults to read-only transactions; see "Make a `pg_monitor` login" below. Put its password in the watch's `password_file`, not in `monitor.conf`. Configure the hub's history database with `db_host`, `db_port`, `db_name`, `db_user`, `db_password` and `db_ca_file` as needed; its password is in `monitor.conf`, which is ignored by Git but should still be readable only by the hub's account.

### Run it as a systemd service

[monitor.service](monitor.service) is an example unit. It assumes the hub's program and `node_modules` are in `/opt/strata-monitor`, its `monitor.conf`, TLS material, key files, password files and CA files are in `/etc/strata-monitor`, and a dedicated `strata-monitor` account owns them. Adjust the paths and account to the host.

```sh
sudo useradd --system --no-create-home --home /opt/strata-monitor --shell /usr/sbin/nologin strata-monitor
sudo install -d -o strata-monitor -g strata-monitor -m 0750 /opt/strata-monitor /etc/strata-monitor
# copy hub.mjs, page/, src/, package.json, package-lock.json and node_modules/ (npm ci) to /opt/strata-monitor
# copy monitor.conf, monitor.crt, monitor.key, *-password* and *.key to /etc/strata-monitor; keep them mode 0640 or 0600
sudo install -m 0644 monitor/monitor.service /etc/systemd/system/monitor.service
sudo systemctl daemon-reload
sudo systemctl enable --now monitor
sudo journalctl -u monitor -f
```

The unit runs Node from `/usr/bin/node` and starts `hub.mjs -c /etc/strata-monitor/monitor.conf`; change those if Node or the configuration live elsewhere. It restarts on failure and keeps the hub's files and configuration read-only to the service. History lives in PostgreSQL, not on the hub's disk.

## Who may see it and who may report

- **Reports.** Each Strata server has a key. `node hub.mjs --new-key` writes one; put it in a file named by a
  `[server:<name>]` section's `key_file`, and the same text as `monitor_key` in that server's `strata.conf`. A key must be 32
  to 512 printable ASCII characters, with no spaces. A report counts only under the name of a section with that key, or
  under `<name>.<database>` for the databases the section's `databases` names (at most 200): whoever holds a key makes no
  other source. Where both names are longer than 64 characters together, Strata cuts the server's short, and so does the
  hub. Any other name is refused with 403, in the same words whether it exists, and each of the first 20 refused names of a
  key is said once in the hub's log, so that a forgotten database is found. The key is asked before anything of the body is
  read. One key may ask four times a second for each of its names, and never less than a whole front door (201 names) needs,
  so names that are refused cost the listed ones nothing; and each name may send 1 MB of reports a minute, far more than
  sixty of Strata's largest. Beyond any of these the answer is 429 with `Retry-After`. Reports come as JSON, said to be JSON,
  and never with an `Origin`: no web page can send one.
- **The page.** It asks for a login, always: a request from this computer is no exception, since a tunnel or a proxy on it
  looks the same. Without a `[viewer:<login>]` section nobody sees the page. `node hub.mjs --hash-password` reads a password
  of 12 to 1024 characters (not shown, and Backspace edits it) and writes the `password_hash` to put under the viewer. A
  session lasts 12 hours and ends when the hub restarts; a viewer has at most 20, and each asks at most two questions about
  history at a time. The cookies are the hub's own (`HttpOnly`, `SameSite=Strict`, and `Secure` but for a browser that asks
  `http://localhost` itself; the session's name then begins with `__Host-`, so that no other host of the same domain can set
  one), and nothing is answered to a page of another site.
- **Wrong passwords.** After 5 wrong tries in a minute at one login, an address waits for the rest of that minute; after 5 at
  one login from wherever, each address has one try a minute at it. All logins together, an address has 30 and its network
  120 (an IPv4 /24, an IPv6 /48). So a guesser gets nowhere, a neighbour behind the same address does not use up another's
  tries, and the viewer's own password is still taken from their own address. A wrong password counts once it was checked, also
  when its sender hung up meanwhile. A browser that logged in within 90 days (its
  cookie `monitor_browser`) has five tries of its own, whoever else guesses from its address; a new `password_hash` forgets
  it. An IPv6 address counts as its /64 network. Two passwords are checked at a time and 64 wait, 16 of one network at most,
  and the networks take turns; whoever finds no place is answered 429 with `Retry-After`.
- **Encryption.** `tls_certificate` and `tls_key` (PEM files, beside monitor.conf or with a full path) make the hub answer over
  HTTPS only. Without them it takes connections from this computer and the proxies in `proxy_from` alone.
- **Behind a proxy.** `proxy_from` names the proxies in front of the hub, a comma between them: addresses, or
  networks of at most 16 (`proxy_from = 127.0.0.1` for one on this computer). Every computer in such a network is believed
  whatever it says, so it must hold proxies and nothing else. Only from them is `X-Forwarded-For` believed, and only its last address
  that is none of these proxies; the proxy must add the address it was reached from, encrypt, and pass the browser's `Host`
  on. No other forwarding header is read, and from anybody else none is. Always name a proxy or
  tunnel that stands in front: one that is not named works, but everybody behind it is one address, and one of them who
  guesses keeps all browsers waiting that never logged in. The hub cannot count connections by person behind a named proxy,
  so the proxy must hold each of its clients to a number of requests and connections itself (nginx: `limit_req` and
  `limit_conn`); requests sent behind one another without pause through it are all worked through.
- **What a stranger can hold.** Connections at once: 64 from one address, 128 from an IPv6 /56, 256 from an IPv4 /24 or IPv6
  /48, and 1536 of the hub's 2048 for all strangers. New ones in ten seconds: 40, 60, 80 and 500 of these. A full number
  closes the oldest connection that showed no report key, session or known browser, so the newcomer gets in; too many new
  ones are refused before TLS. An address from which a valid key, session or known browser came within the last hour is no
  stranger: it may have 256 connections and 400 new ones a second, and strangers never take its place. A connection ends
  with its 51st request when none showed a valid key, session or known browser; a named proxy's does not. Then 10 seconds
  for the headers and for a body, 64 KiB for a report and 4 KiB for a login.
- **What the log says.** Every login with its address, and who removed which source. Wrong logins, logins that had to wait, a
  full line of password checks, reports with an unknown key, refused connections and what fails (a request, a watched
  PostgreSQL, a lost connection to one, the rolling up) are said at once the first time, then counted and said at most once a minute for each kind,
  with the last one's address or reason. The login that was tried is not
  said: it might be a password typed into the wrong field.

```ini
[options]
http_interface = 0.0.0.0
tls_certificate = monitor.crt
tls_key = monitor.key

[server:erp-1]
key_file = erp-1.key

[viewer:ana]
password_hash = scrypt$32768$8$1$...
```

## Configuration

The settings file uses the same `key = value` style as `strata.conf`, with an `[options]` section and any number of `[watch:<name>]` sections. Blank lines and lines starting with `#` or `;` are ignored. Keys are case-insensitive. Unknown settings, duplicate keys, bad section names and invalid numbers are refused with a line number.

See [monitor.conf.example](monitor.conf.example) for the complete example. The options are:

| Setting | Default | Meaning |
| --- | --- | --- |
| `http_interface` | `127.0.0.1` | The listening address. Loopback (`127.0.0.1`, `::1` or `::ffff:127.0.0.1`) needs nothing else; any other address is accepted only with at least one `[viewer:<login>]` section and `tls_certificate` and `tls_key`, or `proxy_from`. At start the hub says where it listens and whom it believes. |
| `http_port` | `8790` | The listening port. The report endpoint and the page share it. |
| `collect_seconds` | `5` | Whole seconds between PostgreSQL collection rounds for each watched server, from 1 through 86400. Each round's connect, statement, query and socket timeouts are shortened to stay below this interval, and a tick is skipped while a previous query of that server is still running, so one PostgreSQL never has two rounds at once. |
| `database_size_seconds` | `60` | Whole seconds between database size queries for each watched server, from 1 through 86400. The cheap frozen-xid age is still read every round; the size sum walks every database's files, so it runs at most once per interval and the last good value is kept in between. |
| `silent_after` | `5` | Seconds after which a source is silent. Must be a whole number of at least 1. A source is live up to 2 seconds after its last report or collection sample, late after that up to `silent_after`, and silent after `silent_after`. |
| `keep_days` | `90` | Days of 1-minute rollups kept. Must be a whole number of at least 1. One-second samples are kept 1 hour and 10-second rollups 2 days regardless. |
| `keep_megabytes` | `300` | Megabytes of 1-minute rollups kept for one source; beyond them its oldest go before `keep_days` ends. 90 days of a busy server have about half of it. |
| `db_host`, `db_port` | `localhost`, `5432` | The hub's own PostgreSQL server. The hub opens at most 10 connections: 4 for reports, 4 for the page and 2 for its upkeep. |
| `db_name` | `strata_monitor` | The hub's own history database. |
| `db_user`, `db_password` | `strata_monitor`, empty | Login for the history database. `monitor.conf` holds this password, so it is ignored by Git. |
| `db_ca_file` | empty | A PEM file of the authorities that sign the history server's certificate; empty: the system's. Used only when `db_host` is not this computer. |
| `tls_certificate`, `tls_key` | empty | PEM certificate (chain) and private key for HTTPS. Both are required when `http_interface` is not loopback and no `proxy_from` is given. |
| `proxy_from` | empty | The proxies in front of the hub whose `X-Forwarded-For` is believed: addresses, or networks of at most 16 (`/28`, IPv6 `/124`), a comma between them. Empty: nobody. |

Each `[watch:<name>]` describes one PostgreSQL server to read. The section name is also the source name shown on the page, so it must use 1 to 64 letters, digits, dots, underscores or hyphens, must not be `.` or `..`, and must differ from every Strata server name.

| Watch setting | Default | Meaning |
| --- | --- | --- |
| `host` | `localhost` | PostgreSQL host. |
| `port` | `5432` | PostgreSQL port. |
| `database` | `postgres` | Database used for the read-only connection. If `pg_stat_statements` is installed for that database, its rows are included. |
| `user` | required | The read-only login with the `pg_monitor` role. |
| `ca_file` | empty | A PEM file of the authorities that sign this server's certificate, beside `monitor.conf` when relative; empty: the system's. |
| `password_file` | required | A file containing that login's password on one non-empty line. Relative names are resolved from the folder containing `monitor.conf`, not from the current directory. The password never appears in `monitor.conf`. |

Each `[server:<name>]` is one Strata server that reports, under that name:

| Server setting | Default | Meaning |
| --- | --- | --- |
| `key_file` | required | A file with the server's report key on one line, beside `monitor.conf` when relative. |
| `databases` | empty | For a server behind its front door: the databases that report as `<name>.<database>`, a comma between them, at most 200. |

A PostgreSQL that is not on this computer (any `host` or `db_host` other than `localhost`, a `127.x.x.x` address, `::1` or a socket folder) is reached only over TLS, and its certificate must be signed by an authority the hub trusts and name the host: the password and what is read never cross a network in clear. A server without TLS, or with a certificate that does not check, is shown as not answering.

Keep password files outside version control (or ignored by your own local rules); the repository's ignore line covers `monitor.conf`, not the files it names.

Make the history database and its owner beforehand, for example as a PostgreSQL administrator:

```sql
CREATE ROLE strata_monitor LOGIN PASSWORD 'replace-with-a-long-password';
CREATE DATABASE strata_monitor OWNER strata_monitor;
```

### Make a `pg_monitor` login

For every watched server, make a login that is a member of PostgreSQL's built-in `pg_monitor` role and defaults to read-only transactions. Run this as an administrator on that PostgreSQL server:

```sql
CREATE ROLE strata_monitor_reader LOGIN PASSWORD 'replace-with-a-long-password';
GRANT pg_monitor TO strata_monitor_reader;
ALTER ROLE strata_monitor_reader SET default_transaction_read_only = on;
```

Write only the password into the file named by `password_file`, for example `erp-db-password`, and keep that file readable only by the account running the hub. `pg_monitor` can read statistics for all databases without being a superuser. The monitor's watch connections issue only the fixed `SELECT` statements in `src/sql.mjs`.

`pg_stat_statements` is optional. To collect it, configure `shared_preload_libraries = 'pg_stat_statements'` on that PostgreSQL server, restart it, and run `CREATE EXTENSION IF NOT EXISTS pg_stat_statements;` in the database named by the watch's `database` setting. If the extension is not present in that database, the collector skips those statements and records `statements_available: false`.

## Strata reports and fake-strata

Strata servers push a report every second and the hub listens. A Strata server reads these lines of its `strata.conf`:

```ini
monitor_url = https://hub.example.com:8790/report
monitor_key = <the key in this server's key_file>
monitor_ca_file = monitor-ca.pem
```

`fake-strata.mjs` sends version 1 reports in the same shape for demos and tests, one every second unless `--interval` says otherwise:

```powershell
node fake-strata.mjs --key-file erp-1.key --url http://127.0.0.1:8790/report --server erp-1 --interval 1
```

Use `--once` for one report. The contract is:

```json
{
  "format": 1,
  "server": "erp-1",
  "version": "0.1.0",
  "started_at": "2026-01-01T00:00:00.000Z",
  "sent_at": "2026-01-01T00:00:01.000Z",
  "host": {
    "cpu_percent": 34.2,
    "memory_used_bytes": 1048576,
    "memory_total_bytes": 4194304,
    "disk_free_bytes": 8000,
    "disk_total_bytes": 9000
  },
  "requests": {
    "count": 31,
    "errors_4xx": 2,
    "errors_5xx": 0,
    "by_route": [
      { "route": "/web/dataset/call_kw", "count": 24, "p50_ms": 18.1, "p95_ms": 92.4, "p99_ms": 180.2 }
    ]
  },
  "sessions_open": 36,
  "jobs": { "queued": 1, "running": 2, "failed": 0 },
  "database": { "pool_in_use": 4, "pool_size": 16, "wait_ms_p95": 8.4 }
}
```

`format`, `server`, `sent_at` and `host` are required. Every other top-level part is optional, but any object that is present must contain exactly the fields shown for it. `format` must be `1`. `server` must match `^[A-Za-z0-9._-]{1,64}$` and must not be `.` or `..`. `version`, when present, must be a string of at most 64 characters without NUL or unpaired surrogates. Every number must be finite, at least 0 and at most 9007199254740991; `disk_free_bytes` and `disk_total_bytes` may be larger, as network folders say, and are cut to that. A route must be 1 to 200 printable ASCII characters, and `by_route` may have at most 50 entries. Times must be ISO date-times with at most 9 decimals of a second. Unknown keys are rejected at every depth.

`POST /report` reads the body while counting bytes, stops at the 64 KiB limit or after 10 seconds (`408`), and answers `400` for a body over 64 KiB, invalid UTF-8/JSON or any contract violation. It answers `204` for a good report and `429` for a second accepted report from the same server less than half a second after the previous one, so one-second reports with normal network or timer jitter are never refused while a flood is held back. `429` also answers more requests a second than a key may make, and more bytes a minute than a key or a name may send (see "Who may see it and who may report"). `Retry-After` says for how many seconds. The limits are per hub process and restart with the hub. A sender that says `Expect: 100-continue` is asked for the body only once its key holds.

Both `fake-strata.mjs` and `agent.mjs` send the key only to `https://` URLs, or to plain `http://` on this computer (`localhost`, `127.0.0.1` or `[::1]`); other plain HTTP URLs are refused.

The fake sender treats `requests.count`, the error counters and `by_route[].count` as counts since its previous report, ending at `sent_at`; route percentiles are for that window. Host readings, open sessions, job counts and pool readings are gauges. The hub computes each report's rates from its own counts and the time since that server's previous report: it takes the difference between the current and previous `sent_at`, and falls back to the time between arrivals when `sent_at` did not move forward. It never assumes a fixed window. The stored copy of an accepted report adds these derived fields under `requests`: `window_seconds`, `per_second`, `errors_4xx_per_second` and `errors_5xx_per_second`. A server's first report after the hub starts has `null` rates because no previous report is known; the next report gives them.

## Run the host agent

For a machine that runs no Strata, such as a PostgreSQL machine, the agent posts a report containing only the required envelope and the `host` block, every second by default:

```powershell
node agent.mjs --key-file pg-host.key --url http://127.0.0.1:8790/report --server pg-host --interval 1
```

Optional flags are `--server` (default: a cleaned `os.hostname()`), `--interval` seconds and `--path` (the filesystem whose `statfs` space is reported, default the current directory). The agent reads memory from `os.totalmem()`/`os.freemem()`, disk from `fs.statfs`, and CPU percent from the change in `os.cpus()` times between intervals. The CPU-times method works on Windows too, where `os.loadavg()` is zero. The first report is sent after one interval so the CPU percentage covers real elapsed time. Reports carry no version, requests, jobs or database sections.

## Sources, history and APIs

Every reporting Strata server and every `[watch:<name>]` PostgreSQL server is a source. A watched PostgreSQL is registered when the hub starts, even before it first answers, and is shown as never heard if it stays unreachable. A source is:

- **live** when it reported or answered at most 2 seconds ago;
- **late** after 2 seconds and up to `silent_after` seconds;
- **silent** after `silent_after` seconds (default 5), and immediately if never heard.

A silent source stays on the page in red with its state word and `last heard N s ago` until removed by hand. The page sends `DELETE /api/source/<name>`, which removes the source and cascades to its stored samples and rollups. If a deleted watched PostgreSQL answers again, its next successful round registers it again; a reporting Strata server reappears on its next accepted report. A name that `monitor.conf` gives to both a watch and a server is refused at start, and a report under a watch's name has no key there and gets `403`. `409` is left for a name whose old rows in the history database are of the other kind: remove that source first. A watch whose name already belongs to a Strata source there stops the hub at start, which names the collision.

The collector reads each watched PostgreSQL every `collect_seconds` (default 5 seconds). Each watched query has connect, statement, query and socket timeouts shortened to stay below that interval and capped at 5, 8, 8 and 9 seconds respectively; a tick is skipped while any query of the previous round is still running, so the hub never starts two collection rounds at once for the same PostgreSQL. Set `silent_after` above `collect_seconds` if a collection can take most of its interval; otherwise a delayed collection round can briefly show the watch as silent. Shutdown waits at most 2 seconds for in-flight collectors and their pools.

It gathers:

- from `pg_stat_database`: commits, rollbacks, cache hit ratio, deadlocks, temp bytes and conflicts;
- from `pg_stat_activity`: connections counted by state and by wait event type, the oldest open transaction age, the longest running statement age and the `idle in transaction` count;
- waiting locks from `pg_locks`, `age(datfrozenxid)` every round, and total database size from `pg_database_size` at most once every `database_size_seconds`;
- `pg_is_in_recovery()`, maximum `pg_stat_replication` replay lag, checkpoints, server version and `pg_postmaster_start_time()`;
- when available in the watched database, the top 20 `pg_stat_statements` rows by total time with calls, mean time and total time.

When the database size query fails or times out, the sample keeps the last good `database_size_bytes` (or `null` before any measurement) and says so in a plain sentence under `collector_errors.database_size`; PostgreSQL's own words, which may name a user, a database or a host, are in the hub's log alone; the rest of the round is still collected and stored. The next successful size query replaces the value and removes the error. A failed size query is tried again only after `database_size_seconds` has passed.

The hub stores history in its own database:

- `monitor_source(name primary key, kind, first_seen, last_seen)`
- `monitor_sample(id bigserial, source, kind, taken_at, data jsonb)` — one-second samples as reported or collected, kept 1 hour
- `monitor_rollup(source, kind, step_seconds, taken_at, data jsonb, primary key (source, kind, step_seconds, taken_at))` — 10-second rollups kept 2 days and 1-minute rollups kept `keep_days` days (default 90)
- lookup indexes on `monitor_sample (source, kind, taken_at)` and `monitor_sample (taken_at)`, and a pruning index on `monitor_rollup (step_seconds, taken_at)`

The hub writes the rollups itself: a background loop runs every 2 seconds (and at startup), aggregates completed 10-second buckets from the one-second samples, then aggregates completed one-minute buckets from the ten-second rollups. A bucket is rolled up 5 seconds after its end, when the last report of it is stored, and once: each round reads, source by source, only what is not written yet. In a rollup:

- Strata request counts, error counts and route counts are summed, the 12 busiest routes kept; route `p50_ms`, `p95_ms` and `p99_ms` are weighted by route count; `window_seconds` is summed and the per-second request and error rates are recomputed from the counts and windows of the reports that carry a window (a report with an unknown window stays in the total counts but not in those rates);
- Strata host, sessions, jobs and database pool readings are averaged with sample weights over the samples that carry them;
- PostgreSQL connection counts (by state and wait type), cache hit ratio, transaction and statement ages, waiting locks and replication lag are averaged with sample weights, with an absent connection state counting as zero; cumulative counters (`commits`, `rollbacks`, `deadlocks`, `temp_bytes`, `conflicts`, `checkpoints`), database size, frozen transaction age, recovery state, server information, the `pg_stat_statements` list and any `collector_errors` come from the newest sample in the bucket.

If the hub's clock was ahead for a while, what was written then lies in the future: it is not shown, a source heard more than 5 seconds ahead of now counts as silent, and each round removes what lies up to ten minutes ahead, before its time comes. Nothing further ahead is removed at once, because a clock that is *behind* makes the whole history look so.

Rollup rows carry a small `rollup.samples` object with the number of samples that shaped each averaged field, so a one-minute rollup built from partial ten-second buckets remains a true mean of their underlying samples.

Every hour, and once at startup, the hub deletes expired rows in each tier in statements of at most 10,000 rows, repeating a tier's statement while a full batch remains: raw samples older than 1 hour, 10-second rollups older than 2 days and 1-minute rollups older than `keep_days` days. Once a day each source's 1-minute rollups are also cut to `keep_megabytes`. So whoever holds a key can make the history hold only so much: for each name written down about 120 MB of samples, 100 MB of 10-second rollups and `keep_megabytes`, whatever is reported.

A deleted source cascades to its raw samples and both rollup tiers. The overview's `latest` is the newest stored sample across raw and rollup tables, preferring the finer resolution on a timestamp tie.

### Read APIs

- `GET /api/overview` returns `{ generated_at, silent_after_seconds, sources }`. Each source has `name`, `kind` (`strata` or `postgres`), `state` (`live`, `late` or `silent`), `first_seen`, `last_seen`, `last_heard_seconds`, `latest` (the latest stored numbers, or null) and `latest_at`.
- `GET /api/series?source=&kind=&minutes=` requires a valid source name, `kind` of `strata` or `postgres`, and `minutes` as a whole number from 1 through 129,600 (90 days); every other value gives `400`. The hub picks the stored resolution for the range: one-second raw samples for up to 60 minutes, ten-second rollups for more than 60 minutes up to 2 days, and one-minute rollups above 2 days. It returns `{ generated_at, source, kind, minutes, resolution_seconds, points }` with `{ taken_at, data }` points ordered by time. PostgreSQL buckets the window in time and keeps the earliest sample of each bucket (and, for raw samples, the latest sample of the final bucket), hard-limited to 2,000 rows; the answer therefore holds at most the 2,000 points the page draws while keeping the first and last raw sample. Of `requests.by_route` it holds the eight busiest routes of the whole window with `route`, `count` and `p95_ms`, and it leaves `statements` and `collector_errors` out: the page draws no more, and the latest sample in `/api/overview` has them all.
- `POST /report` accepts contract version 1 as described above.
- `DELETE /api/source/<name>` removes one source and its raw samples and rollups.

## What the hub reads and what it never keeps

The monitor is deliberately narrow about PostgreSQL text:

1. **`pg_stat_activity` is never asked for its `query` column.** The fixed activity query selects only `state`, `wait_event_type`, `xact_start` and `query_start` (for state/wait counts and transaction/statement ages). The statement text stored by `pg_stat_activity` is never read, returned, stored or shown, because it can contain row data. A source-scan test parses the fixed SQL statements and checks that no `query` column or `SELECT *` is used on that view.
2. **`pg_stat_statements` text is kept only for ordinary data statements.** The SQL query filters with `btrim(query) ~* $3` against the shared pattern and returns only `left(query, $2)`, with the row limit, length limit and pattern passed as `$1`, `$2`, `$3`. The JavaScript function `keepStatementText` applies the same rule again to every returned row: trim, keep only a case-insensitive prefix `SELECT`, `INSERT`, `UPDATE`, `DELETE` or `WITH`, then cut to 300 characters. Every other text is dropped whole, so utility statements such as `ALTER ROLE bob PASSWORD 'hunter2'` and `CREATE USER bob PASSWORD 'hunter2'` reach neither the sample nor the overview, series, page or logs. Kept text is shown under “Slowest permitted statements” using `textContent`.

Every collector statement is a fixed string constant in `src/sql.mjs`, and every runtime value travels as a `$n` parameter. Source-scan tests reject interpolation, string `+` joins and inline query text, and check that `pg_stat_activity` is never asked for `query`.

The hub reads PostgreSQL statistics only through each watch's read-only login. It writes only to its own history database (`db_*`), never to the ERP database.

## Page and charts

The page is dark by default. One tile per source shows a coloured state dot and border, a state word (`live`, `late` or `silent`), the last-heard time and the latest numbers, so state is never communicated by colour alone. Selecting a tile opens its detail panel. History ranges are 15 minutes, 1 hour, 6 hours, 24 hours, 7 days, 30 days and 90 days; the API picks raw or rollup samples for each range. The page refreshes the live overview every second, and an open history every second for 15 minutes, every ten seconds for an hour and once a minute for longer ranges.

The Strata tiles also show these optional parts of the latest report, as a dash when the report does not carry them:

- **Requests/s**: requests per second from the latest report's own counts and window.
- **Errors/s**: 4xx and 5xx errors per second from the latest report's own counts and window.
- **Sessions**: logins open now.
- **Jobs waiting**: background jobs waiting to run.
- **Jobs failed**: background jobs that failed and stay recorded until someone looks.
- **Connections**: database connections in use / connections open in the pool.

Charts are built with the page's own SVG elements:

- Strata: requests per second, p95 response time by route (up to the eight busiest routes), 4xx and 5xx errors per second, CPU and memory load together as percentages, open sessions, queued/running/failed jobs, database connections in use and open, and the p95 wait for a connection.
- PostgreSQL: connections by state, cache hit ratio, oldest transaction age, waiting locks, replication lag and database size.

Every chart has a faint grid, one left-hand y-axis, 2 px series lines with `vector-effect: non-scaling-stroke`, and a hover guide with an SVG tooltip. A legend appears whenever two or more lines are present. All dynamic labels, values and statement text are assigned with `textContent` or DOM creation; the page has no markup-parsing sink. No inline script or style is used, so the strict CSP remains in force.

## Tests

From `monitor/`:

```powershell
npm ci
node --test tests/
```

The tests borrow the waiting helpers of the client's tests (`client/tests/waiting.js`), so they run in the whole repository; the client's packages are not needed.

The unit tests need no PostgreSQL server. They cover report validation and rate calculation, source liveness, configuration, access and TLS, what a stranger can hold and try, names and rates of reports, collector timeouts and non-overlap, rollup aggregation, series resolution and SQL shape, retention batches, page rendering, and a one-minute ingestion test with twenty fake Strata senders posting every second over loopback HTTP: it checks every report accepted, rates and rollups correct, a source silent after 5 seconds, and the page APIs answering while it ingests (`STRATA_MONITOR_SOAK_ROUNDS` shortens it). When `STRATA_PG_ROOT` points to a PostgreSQL installation, two more tests start a temporary server of their own, on a free port or the one `STRATA_MONITOR_PG_PORT` names. One starts the whole hub from a `monitor.conf`, reports, logs in and restarts it. The other creates a read-only `pg_monitor` login, runs one collector round and stores one report, checks the rows, runs rollups, pruning and series resolution, then stops the server and deletes its temporary folder. They are skipped when `STRATA_PG_ROOT` is unset.

The project-level `node tools/check.mjs` runs the repository's source checks from the repository root.

## Not built yet

- **Alerts by email** are not built.
- **Automatic certificate renewal** is not built into the hub: use a public authority's ACME client or a reverse proxy, and restart or reload the hub with the new certificate.
