# Run a server

Settings, updates, databases, logging in and the HTTP interface.

```
build/strata serve -c strata.conf --install sale      # one server for each database
```

starts a server on `http://127.0.0.1:8700/api`. Every request is a transaction of its own, kept if it succeeds.

## The settings file: strata.conf

```
[options]
addons_path = build/apps
db_host = localhost
db_port = 5432
db_user = strata
db_password = ...
db_name = mydb
data_dir = data
http_port = 8700
```

It is written as Odoo's `odoo.conf` is, with Odoo's names where Odoo has the setting. `strata config` writes one with every setting explained, and `strata` alone lists the
options that do the same on the command line.

- The file is the one after `-c`, or the one `STRATA_RC` names, or `strata.conf` beside the `strata` program.
- The command line counts before the environment (`PGHOST`, `PGPORT`, `PGUSER`, `PGPASSWORD`, `PGSSLMODE`, `STRATA_DATABASE`), and that before the file.
- A folder in the file is meant from where the file is. `False` or nothing after the `=` leaves a setting as it is by itself.
- **A save is in PostgreSQL before it is answered.** Without a database (`db_name`, `-d` or `--db`) the server does not start.
- `dbfilter = %d` in place of `db_name` serves many databases, each under a web address of its own: `acme.example.com` opens the database acme. Each has
  a server process of its own behind one front door, so nothing of one can get into another. `%h` is the whole address.
  [The database manager](#the-database-manager) makes, copies, backs up, brings back and removes them.
- A name Strata does not know is warned of and left out; a value that cannot be meant is refused with its line.
- Files people add are in `data_dir`. Several servers that share no folder keep them in an S3 store instead (Amazon S3, or another that speaks as it does):
  `s3_endpoint = https://s3.eu-central-1.amazonaws.com`, `s3_region`, `s3_bucket`, `s3_access_key` and `s3_secret_key`. The bucket is made beforehand and closed to the
  public; the key may read, write, list and delete in it and nothing else. Files already in the folder are read from there and brought over in the night. From then on the
  database says its files are in that bucket, and a server without it does not start. Each database has a name of its own in the bucket, so several can share one.
- Several servers of one database tell each other at once, through a Redis they share, which records changed (so screens open on the
  others show it) and that a job was saved: `redis_url = rediss://cache.example.com:6380/0` (`redis://` only to this computer itself),
  with `redis_user` and `redis_password` when Redis asks for them and `redis_ca_file` for a certificate of your own. Redis is optional
  and never keeps the only copy of anything: without it, or while it is away, each server learns of the others' changes from the
  database a little later, and who may do what is never asked of it.
- `db_password`, `s3_secret_key` and `redis_password` cannot be typed as an option, where others on the computer could see it. Whoever can read the file can read the password.
- `limit_time_real` (120 seconds, as in Odoo; 0 for none): a statement a request sends to PostgreSQL that takes longer is stopped and the
  request refused ("This took too long and was stopped"), so nobody holds the database with one request. Background jobs (imports,
  exports) have no limit: what is long goes there.
- `proxy_from` (nothing by itself): the addresses of the proxies or tunnels in front of this server, a comma between them
  (`proxy_from = 127.0.0.1` for one on this computer). Only a request that comes from one of them is believed about who sent it:
  `X-Forwarded-For` is read from its end, and the first address there that is not one of these proxies is the visitor's; what a
  visitor writes into that header themselves is never taken, and anything that is not an address leaves the proxy's own. Logins
  are then recorded, and slowed, by the visitor's address. Without it everybody behind the proxy is one address: the login
  history shows the proxy, and one stranger's wrong guesses keep everybody waiting. With or without it, a request that carries
  a forwarder's header (`X-Forwarded-For`, `Forwarded`, `Via` and the like) is not taken as coming from this computer, where
  the password a new database begins with and the database manager are open; a tunnel that adds no such header is not told
  apart from this computer.

## Updating to a new version

Read [CHANGES.md](../CHANGES.md) first: it says at its top what is different after the update.

1. Stop **every** server of the database, those on other computers too. An old and a new version on one database at the same time
   can give two records the same number.
2. Back up the database, the files in `data_dir` and the key that seals passwords (`--secrets`). A database a newer version has opened does not open
   with the old one any more: the backup is the way back.
3. `strata apps check <apps folder> --db <database>`, with the new version, says what stands in the way of your own apps, and changes nothing about them.
4. Start **one** server and let it upgrade; start the others once it serves. Of two that begin the upgrade at the same moment one stops with
   an error. Nothing is damaged by it: start it again.

## The database manager

With `dbfilter`, an address that opens no database shows the database manager (`/#/databases`), which Odoo has too. It is there for whoever runs the server:

- `strata master-password` asks for its password and keeps it sealed in strata.conf (`admin_passwd`). Without one it does nothing. The password is asked for
  again with every change; a wrong one makes the next guess wait longer.
- It answers this computer alone, unless `db_manager_everywhere = True`. `list_db = False` switches it off: then nothing says it was ever there.
- **A copy can be silent**: it sends no mail, fetches none and starts no scheduled actions, and every screen says "Silent copy", until an administrator ends that
  in the Settings. Nobody can work in a database while its records are copied.
- **A backup** is one zip: the records as PostgreSQL's own `pg_dump` writes them, and the files. `pg_dump` and `pg_restore` have to be on the server's computer
  (`pg_path` names their folder). Files kept in an S3 store stay there: a backup with files is refused then.
- **Bring back only a backup you trust**: what is in it runs as the PostgreSQL user of this Strata. That user may be no superuser, or nothing is brought back;
  `create role strata login createdb` is all it needs.
- A new database is made under a name no address opens and gets its own once it is whole. What was left half made is cleared away the next time.

| Request | Body | Answer |
| --- | --- | --- |
| `GET /api`, `/api/apps`, `/api/models` | | the server, its apps (administrators only), the models that are the user's |
| `POST /api/apps/<app>/what_goes` | `{}` | `{"records": [{"model", "description", "count"}]}`: what uninstalling it would delete (administrators only) |
| `POST /api/apps/look`, `/api/apps/<app>/install`, `upgrade`, `uninstall`, `run_anyway` | `{}`; for `uninstall`, `{"confirm": "<app>"}` | `{"apps": [...]}`, every app with its state, the version that waits and why one is refused (administrators only) |
| `GET /api/models/<model>` | | fields (type, label, choices, ...) and methods (arguments, result) |
| `POST /api/models/<model>/search` | `{"domain": [["name", "like", "A%"]], "order": "name desc", "offset": 0, "limit": 100, "fields": ["name"]}` | `{"ids": [...], "more": false, "records": [...]}` |
| `POST /api/models/<model>/count` | `{"domain": [...]}` | `{"count": 42}` |
| `POST /api/models/<model>/read` | `{"ids": [1, 2], "fields": ["name"]}` | `{"records": [{"id": 1, "name": "Ada"}]}` |
| `POST /api/models/<model>/create` | `{"values": {"name": "Ada"}}` | `{"id": 1}` |
| `POST /api/models/<model>/write` | `{"ids": [1], "values": {"name": "Ada L."}}`, or `{"each": [{"id": 1, "values": {...}}, ...]}`: each its own, all or none | `{"ok": true}` |
| `POST /api/models/<model>/unlink` | `{"ids": [1]}` | `{"ok": true}`; more than the setting "Records deleted in one go" also give `"job": 12`: they are gone, and that job (`ir.job`) removes them in steps |
| `POST /api/models/<model>/call/<method>` | `{"ids": [1], "args": [...]}` | `{"result": ...}` |
| `POST /api/models/<model>/resequence` | `{"ids": [...], "moved": {"id": 7, "values": {"stage_id": 3}}}`: in this order by the model's `sequence` (or another whole number, `"field"`), and the moved one gets its values | |
| `POST /api/models/<model>/export` | `{"domain": [...]` or `"ids": [...], "fields": ["name", "partner_id/city"], "format": "xlsx"}` (or `"csv"`) | `{"name", "data", "rows"}`, the file in base64. For holders of `base.group_allow_export` |
| `POST /api/models/<model>/import` | `{"fields": ["name", "partner_id/id"], "rows": [["Ada", "base.main_partner"]], "mode": "test"}`; `"save"` saves all or nothing, `"good"` the rows that can be | `{"created", "updated", "ids", "failed", "problems": [{"row", "column", "message"}]}` |
| `POST /api/models/<model>/print` | `{"ids": [12], "document": 7}`: up to 200 records as one PDF; `"keep": true` makes it a file of the person's, to go with a message | `{"name": "Quotation S00012.pdf", "data"}` (base64), or `{"id", "name", "kind", "size"}` |
| `POST /api/live` | `{"open": {"model", "id"}, "questions": [{"model", "action", "body", "basis"}]}`: at most 60 questions whose body had `"live": true` and whose answers came with a note | `{"wait": 1000, "others": [{"id", "name"}], "answers": [{"basis", "answer"?}]}`; `{"gone": true}` for one with no note any more; `{"later": true, "wait"}` when too many ask at once, `{"off": true}` when switched off |
| `POST /api/sheets/read` | `{"data": "<base64>"}`, an Excel workbook or a CSV file | `{"sheets", "sheet", "separator", "rows"}` |
| `POST /api/sheets/write` | `{"name", "rows": [[...]], "format"}` | `{"name", "data"}`, rows a client has, as a file |

An error is `{"error": {"message": "...", "name": "UserError"}}` with status 400 (the request is wrong), 404 (no such model or method), 422 (a model refused) or 409 (the changes
could not be saved). `name` is there when a model refused: `FUserError`, `FValidationError`, `FMissingError` (404), `FAccessError` (403), as Odoo names them.

- Searches return at most 100 records unless `limit` says otherwise (`0`: all of them); `"more"` says whether there are more, and `offset` fetches them.
  Paging in id order by adding `["id", ">", <last id>]` stays fast however deep the page is.
- A domain is written as in Odoo, with `"|"`, `"&"` and `"!"` before what they apply to: `["|", ["amount", "<", 15], ["amount", ">", 25]]`.
- A many2one is read as `{"id": 3, "name": "Ada"}` and written as an id. A list of records is read as ids and written as a list (replace), `{"add": [...]}` or `{"remove": [...]}`. Taking out (by name, by a command, or by emptying the list) reaches only records the user may see: a link to any other stays, and the answer is the one for an id that was never there.
- Methods whose name starts with `_` cannot be called from outside.
- A request body is 32 MB at most and nested 64 deep at most; over 64 KB is read only from somebody logged in.

## JSON-RPC 2.0, with batches

```
POST /api/rpc
[{"jsonrpc": "2.0", "id": 1, "method": "res.partner.create", "params": {"values": {"name": "Ada"}}},
 {"jsonrpc": "2.0", "id": 2, "method": "sale.order.confirm", "params": {"ids": [7]}}]
```

`method` is `<model>.<action>` (search, count, read, create, write, unlink, or a method of the model) and `params` the body the plain route takes; `info`, `apps`, `models` and `model` describe the
server. The calls run in the order given, each its own transaction; on `/api/rpc/atomic` the whole batch is one.

## Logging in

Every request carries the cookie that logging in gave, or an API key; without one the answer is 401 (`"code": "login_required"`), for every route but the ones a
user logs in and out through. "For managers" is for someone who manages users (Access Rights). Routes below start with `/api/session`:

| Route | What it does |
| --- | --- |
| `POST /login` `{"login", "password", "code"?, "trust"?}` | opens a session and sets its cookie. Anything wrong is answered 401 "Wrong login or password" |
| `POST /logout`; `GET /api/session` itself | ends the session; who the request is for: uid, login, name, `companies`, `allowed_company_ids` (the current one first), roles, `is_admin`, `must_change_password` |
| `POST /companies` `{"ids": [...]}` | the companies to work in from now on, the current one first |
| `POST /password` `{"old", "new"}` | changes one's own password and ends one's other sessions. `"old"` is not wanted while `must_change_password` is set |
| `POST /password/give` `{"id", "new"?, "password"}` | for managers: gives a user a password, giving their own again; the user must choose a new one at the next login. Without `"new"` the server makes one up and answers it once |
| `GET /apikeys`; `POST /apikeys` `{"name", "password", "expiration"?}` | one's own keys; makes one and shows it once |
| `POST /apikeys/revoke` `{"id"}`; `/apikeys/of` `{"id"}` | takes a key away (one's own, or anyone's for managers); for managers: the keys of user `id` |
| `GET /twofactor` | `on`, `required`, `codes_left`, and `lately`: what was done to the way they log in, and by whom |
| `POST /twofactor/begin` `{"password"}`; `/confirm` `{"code"}` | makes the phone's secret and shows it once; switches it on and answers ten codes to write down |
| `POST /twofactor/codes` `{"password"}`; `/off` `{"password", "id"?}`; `/of` `{"id"}` | ten new codes; switches it off (that of user `id` for managers); for managers: how it stands |
| `GET /passkeys`; `POST /passkeys/begin` `{"password"}` | the user's passkeys; what the browser makes one with (`challenge`, `host`, `user`, `known`) |
| `POST /passkeys` `{"name", "client_data", "authenticator_data", "public_key"}` | keeps the one it made |
| `POST /passkeys/remove` `{"id", "password"}`; `/passkeys/of` `{"id"}` | takes one away (anyone's for managers); for managers: those of user `id` |
| `POST /passkeys/question`; `/passkeys/login` `{"id", "client_data", "authenticator_data", "signature"}` | without being logged in: `challenge` and `host`; logs in with the answer (bytes as URL-safe base64) |
| `GET /logins`; `POST /logins/end` `{"id"}` or `{"others": true}`; `/logins/of` `{"id"}` | where the user is logged in, and browsers still trusted; ends a login or a trust (anyone's for managers; not with an API key); for managers: those of user `id` |
| `GET /agents`; `POST /agents` `{"name", "password", "apps": [{"app", "look", "change", "delete"}], "expiration"?}` | the user's AI agents and the apps there are to tick; makes one and shows its key once (at most 20 run) |
| `POST /agents/change` `{"id", "password", "apps"}`; `/agents/stop` `{"id"}` | other ticks, from its next step on; stops one for good (anyone's for managers) |
| `POST /agents/did` `{"id", "before"?}`; `/agents/of` `{"id"}` | what one's own agent did, 200 at a time; for managers: the agents of user `id` |

**Sessions.** The cookie (`session_id`) is hidden from scripts (`HttpOnly`) and never sent for another site's page (`SameSite=Strict`). The database keeps only its SHA-256. A
session ends after the days without use that Settings, or the person's roles, say (7 at first), at logout, when its user is archived, and when their password changes.

**The first login** is `admin` with the password `admin`. Until it is changed the session reaches nothing else (403, `"password_change_required"`), and it works only on the server's
own computer (`"first_password"`). Behind a proxy on that computer every visitor looks local, so change it before the proxy lets anybody in. A password has 8
characters or more and is not the login, `admin`, or the one before. An administrator who is locked out gets a new one from the console:
`strata passwd <login> -c strata.conf`.

**Two-factor login** is switched on in "My account" with any authenticator app (`otpauth://`, RFC 6238). The password alone is then answered 401 `"code_required"`, and the login is sent
again with `"code"`. Each of ten written codes works once. `"trust": true` asks this browser no code for 90 days; logging out does not end that, ending the login does.
After five wrong codes the next waits a minute, then longer, up to an hour (429, `"code_locked"`). A lost phone: a written code, a manager, or `strata passwd ... --two-factor-off`.
The settings can require it of nobody, administrators or everyone (403, `"two_factor_required"`). API keys need no code. The phone's secret can be read by who can read the database.

**Passkeys** (WebAuthn) stand beside the password, ask for no code and pass where two-factor login is required. One works only on the server name it was made for. Browsers offer
them on `http://localhost`, or over an encrypted connection whose certificate they trust, reached by a name, on the server's own port. **A new password does not take passkeys,
API keys or AI agents away**: whoever resets one because somebody else had it looks through all three on the user's page.

**Wrong passwords** slow the next attempt on that login: 1 second, then 2, 4, 8, 16, and 30 from there on. The right one is never refused, only answered after the wait. A browser that logged in as
the user before has a count of its own. At most 4 attempts wait at once for known browsers and 4 for all others; one more is answered 503 with `Retry-After: 1`. A count is
forgotten after 15 minutes.

**API keys** are for scripts: `Authorization: Bearer <key>`. A key works as its user until it is revoked, past its date, its user is archived or must choose a new password. It cannot change the password
or make or revoke keys. One of somebody who manages users leads to everything they may do: such a person does best with none, or one that ends soon.

**AI agents** connect over the Model Context Protocol at `POST /api/mcp`, each with a key of its own:
`claude mcp add --transport http strata <address>/api/mcp --header "Authorization: Bearer <key>"`. Where the server uses its own certificate the program has to be told to trust it (for Claude Code,
`NODE_EXTRA_CA_CERTS=<the certificate file>`).

| What | How it is held |
| --- | --- |
| what it may do | what its person may, and of that only what they ticked: for each app look, change (make, and press buttons), delete. What an app's code does under `Sudo()` is the app's |
| the database's own records | "Contacts, companies and currencies" is all there is to tick; companies, and the contact of a company or a user, can only be looked at. Users, roles, keys, settings, apps and agents are never there |
| a link to a record that was not ticked | its name is shown, nothing more; the agent cannot make such a link |
| its key | opens `/api/mcp` and nothing else, until its date, until it is stopped, and not while its person is archived or has a password to choose |
| stopping it | counts at once |
| what it did | each change is a line: tool, model, records and fields, never the values. What it looked at or was refused is one line a day for each tool and model. Its person reads the list |

Its tools are `list_models`, `describe_model`, `search_records` (20 records unless it asks for up to 200), `read_records`, `total_records`, `create_record`, `change_records`, `delete_records` and
`call_method`. A tool works in all the person's companies unless `companies` says which. One message a request, no streams. No server can promise that a program does
not take a text in a record for an order, so tick what the work needs and no more.

**What the server adds to the core's checks**: a record a request links to must be one the user may read, else the answer is that of one that does not exist. Records are
checked once more before they are sent, whatever read them. An onchange runs only for someone who could save the form. The context may not say who the
request is for (`uid`, `su`), and companies in it must be the user's. The name of a linked record is shown also when the record itself is hidden, as in Odoo.

## Who may ask

Unless told otherwise the server only listens on this computer. `--address 0.0.0.0` lets other computers connect, always encrypted (HTTPS, TLS 1.2 and 1.3):

```
strata serve -c strata.conf --address 0.0.0.0                                      Strata's own certificate
strata serve -c strata.conf --address 0.0.0.0 --name erp.example.com               the same, also for a name people use
strata serve -c strata.conf --address 0.0.0.0 --certificate erp.crt --key erp.key  one that was bought or given out
strata serve -c strata.conf --https                                                this computer only, encrypted as well
```

Strata's own certificate is made at the first start and kept in the data folder of the user it runs as (`%LOCALAPPDATA%\Strata`, `~/.local/share/strata`), and made anew 30 days before it ends
(after 397 days) or when a name is added. Nobody has vouched for it, so a browser asks once: compare what it shows with the fingerprint `strata serve` prints. The
server answers only under the names its certificate is for, and refuses what a web page of another site could make a browser send.

A Settings administrator can also give the company's own certificate on the Settings screen, under Encrypted connections: a
certificate with its key (PEM), or one `.pfx`/`.p12` file, with the password if it has one (used once, kept nowhere). The
server says in plain words what keeps it from being used (another certificate's key, ended or not yet begun, one in between
missing, an authority this computer does not trust, not made for web servers, a key too short, or not made for the address
the screen was opened under) and changes nothing until all is right. It is then kept in the database with its key sealed,
never shown or sent out again, comes before `--certificate` and Strata's own, is shown at once by the server it was given to,
and by the other servers of the database within the hour.

Or the server asks for its certificate itself, from Let's Encrypt or another certificate authority that speaks ACME, and gets a
new one when a third of its time is left (30 days of Let's Encrypt's 90):

```
acme_directory = https://acme-v02.api.letsencrypt.org/directory
acme_names = erp.example.com
acme_email = it@example.com
acme_agree_terms = <the address of the authority's terms, once read>
```

Each name has to reach this server from the internet on port 80 (`acme_http_port`, plain HTTP), where the authority asks to be
shown an answer before it gives anything out; that port answers nothing else and sends everyone else to the encrypted address.
Until the first certificate comes, the server shows its own. The account key and the certificate's key are made here and kept
sealed in the database; one server of the database asks at a time, every server answers the authority, and all take up what it
gave within the hour, without a restart. After a failure nothing is asked for an hour (authorities count failures), and whoever
runs the server finds a notice. When the authority's terms change, nothing is asked for until `acme_agree_terms` is changed too.
This works for one database (`db_name`), not with `dbfilter`.

## Crash reports

When the server ends unexpectedly (a fault, an abort, an exception nobody caught), it writes down what happened in the `crashes`
folder of its files. The next start shows it to whoever runs the server as a notice, and keeps the ten newest reports. To have them
sent to Sentry, Sentry's own servers or one of your own that speaks its protocol:

```
sentry_dsn = https://<key>@<host>/<project>
sentry_ca_file = <a PEM file with who signed that server's certificate, for one of your own; empty: the system's>
```

What leaves the house, over an encrypted connection whose certificate is checked: the kind of fault, where it was in the code (the
file name of each module and an offset in it, never a folder), Strata's version and the operating system. Never the words of the
error (they may hold a name), the memory, a request, a login, a record, the computer's name or an address. A report is sent once at
the next start, on a thread of its own: a server that cannot be reached never stops or slows a start, and what was not sent is sent
at the start after. On Windows an exception nobody caught is told as "a C++ exception nobody caught", and one in a thread of its
own as an abort.

A monitor hub beside Strata, which shows how every server is doing at once, is in `monitor/README.md`; a server reports to it with
`monitor_url` and `monitor_key`.
