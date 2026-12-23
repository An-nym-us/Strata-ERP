# Strata monitor

The Strata monitor is a standalone hub that runs beside Strata, never inside it. It listens at its own web address, receives pushed reports from many Strata servers, reads many PostgreSQL servers directly, and keeps recent history in its own PostgreSQL database. It never writes to the ERP's database.

It uses Node ES modules and one npm package, `pg`, pinned to an exact version. The page uses plain HTML, CSS, DOM building and SVG drawn by the page itself; there is no front-end framework, build step or CDN.

## Run the hub

Requirements: a modern Node version and a PostgreSQL database for the hub's own history. The hub creates its tables if they are missing, but the history database itself must already exist.

```powershell
cd monitor
npm ci
Copy-Item monitor.conf.example monitor.conf
# edit monitor.conf and create the password file it names
node hub.mjs
```

Open `http://127.0.0.1:8790/`. `node hub.mjs -c some-other.conf` or `node hub.mjs --config some-other.conf` chooses another settings file; without an option the hub reads `monitor.conf` beside itself. The monitor page and API answers carry:

- `Content-Security-Policy: default-src 'self'; frame-ancestors 'none'`
- `X-Content-Type-Options: nosniff`
- `Referrer-Policy: no-referrer`

Only the files `/`, `/page.js`, `/page.css`, `/login` and `/login.js` are served from `page/`. Request paths are matched against that fixed list without joining request text to a file path.

## Who may see it and who may report

- **Reports.** Each Strata server has a key. `node hub.mjs --new-key` writes one; put it in a file named by a
  `[server:<name>]` section's `key_file`, and the same text as `monitor_key` in that server's `strata.conf`. A key must be 32
  to 512 printable ASCII characters, with no spaces. A report counts
  only with the key of the server it names; one without, or with another server's, is refused with 403 whatever the name.
  Reports come as JSON, said to be JSON, and never with an `Origin`: no web page can send one.
- **The page.** Without a `[viewer:<login>]` section the page is for this computer only, under `localhost`, `127.0.0.1` or
  `[::1]`. With viewers it asks for a login: `node hub.mjs --hash-password` reads a password of 12 to 1024 characters (not
  shown, and Backspace edits it) and writes the `password_hash` to put under the viewer. A session lasts 12 hours and ends
  when the hub restarts; after 5 wrong tries in a minute from one address or for one login, that address or login waits a
  minute. The cookie is the hub's own
  (`HttpOnly`, `SameSite=Strict`, `Secure` over TLS), and nothing is answered to a page of another site.
- **Encryption.** `tls_certificate` and `tls_key` (PEM files, beside monitor.conf or with a full path) make the hub answer over
  HTTPS only. The hub will not listen beyond this computer (`http_interface` other than loopback) without them and a viewer.
- **Behind a proxy.** A request that a proxy passed on (it carries `Forwarded`, `X-Forwarded-For`, `X-Forwarded-Host`,
  `X-Forwarded-Proto` or `X-Real-IP`) is from wherever the proxy was reached, not from this computer: without viewers the
  page answers it with nothing. Wrong passwords then count against the login alone, since every browser has the proxy's
  address, and the cookie is `Secure` when the proxy says the browser came over HTTPS. Give the hub viewers before putting
  a proxy in front of it.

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

See [monitor.conf.example](monitor.conf.example) for the complete example. The history database settings are:

| Setting | Default | Meaning |
| --- | --- | --- |
| `http_interface` | `127.0.0.1` | The listening address. Loopback (`127.0.0.1`, `::1` or `::ffff:127.0.0.1`) needs nothing else; any other address is accepted only with `tls_certificate`, `tls_key` and at least one `[viewer:<login>]` section. |
| `http_port` | `8790` | The listening port. |
| `silent_after` | `30` | Seconds after which a source is silent. Must be a whole number of at least 15. |
| `keep_days` | `30` | Days of samples kept. Must be a whole number of at least 1. |
| `db_host`, `db_port` | `localhost`, `5432` | The hub's own PostgreSQL server. |
| `db_name` | `strata_monitor` | The hub's own history database. |
| `db_user`, `db_password` | `strata_monitor`, empty | Login for the history database. `monitor.conf` holds this password, so it is ignored by Git. |
| `db_ca_file` | empty | A PEM file of the authorities that sign the history server's certificate; empty: the system's. Used only when `db_host` is not this computer. |

Each `[watch:<name>]` describes one PostgreSQL server to read. The section name is also the source name shown on the page, so it must use 1 to 64 letters, digits, dots, underscores or hyphens, must not be `.` or `..`, and must differ from every Strata server name.

| Watch setting | Default | Meaning |
| --- | --- | --- |
| `host` | `localhost` | PostgreSQL host. |
| `port` | `5432` | PostgreSQL port. |
| `database` | `postgres` | Database used for the read-only connection. If `pg_stat_statements` is installed for that database, its rows are included. |
| `user` | required | The read-only login with the `pg_monitor` role. |
| `ca_file` | empty | A PEM file of the authorities that sign this server's certificate, beside `monitor.conf` when relative; empty: the system's. |
| `password_file` | required | A file containing that login's password on one non-empty line. Relative names are resolved from the folder containing `monitor.conf`, not from the current directory. The password never appears in `monitor.conf`. |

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

Strata servers push and the hub listens. A Strata server reads two lines of its `strata.conf`:

```ini
monitor_url = https://monitor.example.com:8790/report
monitor_key = <the key in this server's key_file>
```

`fake-strata.mjs` sends version 1 reports in the same shape for demos and tests:

```powershell
node fake-strata.mjs --key-file erp-1.key --url http://127.0.0.1:8790/report --server erp-1 --interval 10
```

Use `--once` for one report. The contract is:

```json
{
  "format": 1,
  "server": "erp-1",
  "version": "0.1.0",
  "started_at": "2026-01-01T00:00:00.000Z",
  "sent_at": "2026-01-01T00:00:10.000Z",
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

`format`, `server`, `sent_at` and `host` are required. Every other top-level part is optional, but any object that is present must contain exactly the fields shown for it. `format` must be `1`. `server` must match `^[A-Za-z0-9._-]{1,64}$` and must not be `.` or `..`. `version`, when present, must be a string of at most 64 characters without NUL or unpaired surrogates. Every number must be finite and at least 0. A route must be 1 to 200 printable ASCII characters, and `by_route` may have at most 50 entries. Times must be ISO date-times. Unknown keys are rejected at every depth.

`POST /report` reads the body while counting bytes, stops at the 64 KiB limit, and answers `400` for a body over 64 KiB, invalid UTF-8/JSON or any contract violation. It answers `204` for a good report and `429` for a second accepted report from the same server less than 2 seconds after the previous one. The 2-second limiter is per hub process and restarts with the hub.

Both `fake-strata.mjs` and `agent.mjs` send the key only to `https://` URLs, or to plain `http://` on this computer (`localhost`, `127.0.0.1` or `[::1]`); other plain HTTP URLs are refused.

The fake sender treats `requests.count`, the error counters and `by_route[].count` as counts in the 10-second report window ending at `sent_at`; route percentiles are for that window. Host readings, open sessions, job counts and pool readings are gauges. The page's request-rate chart divides the request count by that 10-second window.

## Run the host agent

For a machine that runs no Strata, such as the PostgreSQL machine, the agent posts a report containing only the required envelope and the `host` block:

```powershell
node agent.mjs --key-file pg-host.key --url http://127.0.0.1:8790/report --server pg-host --interval 10
```

Optional flags are `--server` (default: a cleaned `os.hostname()`), `--interval` seconds and `--path` (the filesystem whose `statfs` space is reported, default the current directory). The agent reads memory from `os.totalmem()`/`os.freemem()`, disk from `fs.statfs`, and CPU percent from the change in `os.cpus()` times between intervals. The CPU-times method works on Windows too, where `os.loadavg()` is zero. The first report is sent after one interval so the CPU percentage covers real elapsed time. Reports carry no version, requests, jobs or database sections.

## Sources, history and APIs

Every reporting Strata server and every `[watch:<name>]` PostgreSQL server is a source. A watched PostgreSQL is registered when the hub starts, even before it first answers, and is shown as never heard if it stays unreachable. A source is:

- **live** when it reported or answered at most 15 seconds ago;
- **late** after 15 seconds and up to `silent_after` seconds;
- **silent** after `silent_after` seconds, and immediately if never heard.

A silent source stays on the page in red with its state word and `last heard N s ago` until removed by hand. The page sends `DELETE /api/source/<name>`, which removes the source and cascades to its stored samples. If a deleted watched PostgreSQL answers again, its next successful round registers it again; a reporting Strata server reappears on its next accepted report. A report that uses the name of a watched PostgreSQL is refused with `409`; if a configured watch name already belongs to a Strata source, the hub refuses to start and names the collision.

The collector reads each watched PostgreSQL every 10 seconds. Each watched query has an 8-second statement timeout, an 8-second query timeout and a socket timeout while the query is checked out, all below the poll interval, so a stuck query ends, `busy` is cleared and the next poll runs. Shutdown waits at most 2 seconds for in-flight collectors and their pools.

It gathers:

- from `pg_stat_database`: commits, rollbacks, cache hit ratio, deadlocks, temp bytes and conflicts;
- from `pg_stat_activity`: connections counted by state and by wait event type, the oldest open transaction age, the longest running statement age and the `idle in transaction` count;
- waiting locks from `pg_locks`, total database size from `pg_database_size`, and `age(datfrozenxid)`;
- `pg_is_in_recovery()`, maximum `pg_stat_replication` replay lag, checkpoints, server version and `pg_postmaster_start_time()`;
- when available in the watched database, the top 20 `pg_stat_statements` rows by total time with calls, mean time and total time.

The hub stores history in its own database:

- `monitor_source(name primary key, kind, first_seen, last_seen)`
- `monitor_sample(id bigserial, source, kind, taken_at, data jsonb)`
- an index on `monitor_sample (source, kind, taken_at)`

Every hour the hub deletes samples older than `keep_days`, in statements of at most 10,000 rows each, repeating the statement for that run while a full batch remains. It also attempts a cleanup at startup.

### Read APIs

- `GET /api/overview` returns `{ generated_at, silent_after_seconds, sources }`. Each source has `name`, `kind` (`strata` or `postgres`), `state` (`live`, `late` or `silent`), `first_seen`, `last_seen`, `last_heard_seconds`, `latest` (the latest stored numbers, or null) and `latest_at`.
- `GET /api/series?source=&kind=&minutes=` requires a valid source name, `kind` of `strata` or `postgres`, and `minutes` as a whole number from 1 through 1440; every other value gives `400`. It returns `{ generated_at, source, kind, minutes, points }` with `{ taken_at, data }` points ordered by time. PostgreSQL buckets the requested window by time and keeps the earliest sample of each bucket, with the latest sample of the final bucket, hard-limited to 2,000 rows; the answer therefore holds at most the 2,000 points the page draws while keeping the first and last sample.
- `POST /report` accepts contract version 1 as described above.
- `DELETE /api/source/<name>` removes one source and its history.

## What the hub reads and what it never keeps

The monitor is deliberately narrow about PostgreSQL text:

1. **`pg_stat_activity` is never asked for its `query` column.** The fixed activity query selects only `state`, `wait_event_type`, `xact_start` and `query_start` (for state/wait counts and transaction/statement ages). The statement text stored by `pg_stat_activity` is never read, returned, stored or shown, because it can contain row data. A source-scan test parses the fixed SQL statements and checks that no `query` column or `SELECT *` is used on that view.
2. **`pg_stat_statements` text is kept only for ordinary data statements.** The SQL query filters with `btrim(query) ~* $3` against the shared pattern and returns only `left(query, $2)`, with the row limit, length limit and pattern passed as `$1`, `$2`, `$3`. The JavaScript function `keepStatementText` applies the same rule again to every returned row: trim, keep only a case-insensitive prefix `SELECT`, `INSERT`, `UPDATE`, `DELETE` or `WITH`, then cut to 300 characters. Every other text is dropped whole, so utility statements such as `ALTER ROLE bob PASSWORD 'hunter2'` and `CREATE USER bob PASSWORD 'hunter2'` reach neither the sample nor the overview, series, page or logs. Kept text is shown under “Slowest permitted statements” using `textContent`.

Every collector statement is a fixed string constant in `src/sql.mjs`, and every runtime value travels as a `$n` parameter. Source-scan tests reject interpolation, string `+` joins and inline query text, and check that `pg_stat_activity` is never asked for `query`.

The hub reads PostgreSQL statistics only through each watch's read-only login. It writes only to its own history database (`db_*`), never to the ERP database.

## Page and charts

The page is dark by default. One tile per source shows a coloured state dot and border, a state word (`live`, `late` or `silent`), the last-heard time and the latest numbers, so state is never communicated by colour alone. Selecting a tile opens its detail panel. History ranges are 15 minutes, 1 hour, 6 hours and 24 hours. The page refreshes overview and open history every 5 seconds.

The Strata tiles also show these optional parts of the latest report, as a dash when the report does not carry them:

- **Sessions**: logins open now.
- **Jobs waiting**: background jobs waiting to run.
- **Jobs failed**: background jobs that failed and stay recorded until someone looks.
- **Connections**: database connections in use / connections open in the pool.

Charts are built with the page's own SVG elements:

- Strata: requests per second, p95 response time by route (up to the eight busiest routes), 4xx and 5xx errors per report, CPU and memory load together as percentages, open sessions, queued/running/failed jobs, database connections in use and open, and the p95 wait for a connection.
- PostgreSQL: connections by state, cache hit ratio, oldest transaction age, waiting locks, replication lag and database size.

Every chart has a faint grid, one left-hand y-axis, 2 px series lines with `vector-effect: non-scaling-stroke`, and a hover guide with an SVG tooltip. A legend appears whenever two or more lines are present. All dynamic labels, values and statement text are assigned with `textContent` or DOM creation; the page has no markup-parsing sink. No inline script or style is used, so the strict CSP remains in force.

## Tests

From `monitor/`:

```powershell
npm ci
node --test tests/
```

The unit tests need no PostgreSQL server. When `STRATA_PG_ROOT` points to a PostgreSQL installation, the integration test starts its own temporary server on port `54360`, creates a read-only `pg_monitor` login, runs one collector round and stores one report, checks the rows, then stops the server and deletes its temporary folder. It skips when `STRATA_PG_ROOT` is unset. Port `54360` must be free, and it is never 54331, 54332 or 54340.

The project-level `node tools/check.mjs` runs the repository's source checks from the repository root.

## Not built yet

- **Alerts by email** are not built.
- Connections to watched PostgreSQL servers are not encrypted yet: watch servers on this computer or a trusted network.
