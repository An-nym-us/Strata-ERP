# Strata

**An ERP you host yourself, with Odoo's way of building apps and the speed of C++.**

> **Still in development.** There is no released version yet, and nobody from outside has reviewed its security.
> Try it, build on it, but don't run a business on it yet.

![The home screen, with an icon for each app](docs/pictures/home.jpg)

## What it does

- **Apps:** Contacts, Sales, Projects and Help Desk, installed and removed while the server runs.
- **Screens:** lists, forms, boards, calendars, timelines, charts and pivots, on a computer or a phone.
- **Live:** when someone saves a change, everyone else's open screens show it.
- **Teamwork:** comments, a change log, planned activities, files and email on the records themselves.
- **Companies and roles:** several companies in one database, with the server deciding what each person can see and change.
- **Logins:** two-factor codes and passkeys.

![A month of four projects on a timeline, with arrows between tasks that wait for each other](docs/pictures/gantt.png)

## Coming next: Studio

Change screens, build a website and set up automations by dragging, without writing code. **These pictures show the design. Studio is
not built yet.**

| Change a screen | Build a website |
| --- | --- |
| ![Design of Studio: fields to drag onto a sales order](docs/pictures/studio-screens.png) | ![Design of Studio: blocks to drag onto a web page](docs/pictures/studio-website.png) |

## Try it

You need CMake 3.20+, Ninja, a C++20 compiler, Node.js, OpenSSL 3.2+ and a running PostgreSQL. Strata is developed and tested on
Windows; Linux support is new.

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
cd client && npm ci && npm run build && cd ..

createdb strata_try
build/strata serve build/apps -d strata_try --install project_demo --client client/dist
```

Open http://127.0.0.1:8700 and log in as `admin` with the password `admin`. You choose a new password right away, and a few sample
projects are waiting for you.

If the build can't find PostgreSQL or OpenSSL, open "Build and test Strata" below. For a real server,
open "Run a server" below and see the [installers](installer/README.md).

## Write an app

An app is a folder. A model is a class, and its fields are members:

```cpp
struct FTask : TModel<FTask>
{
	static constexpr auto _name = "todo.task";

	FChar    Name = Char("name").Required();
	FBoolean Done = Boolean("done");
};
```

Apps extend each other the way they do in Odoo, and one you built keeps working with later versions of Strata.
Open "Write an app" below to start.

## More

- [Installers](installer/README.md) and [the monitor](monitor/README.md), which watches several servers at once
- [Trying it out](docs/TRYING.md): the newer features, click by click
- [Changes](CHANGES.md) and [Timeline](TIMELINE.md): what is new and what comes next

## Security

Found a hole? Please report it privately: [SECURITY.md](SECURITY.md).

## Contributors

- **[An-nym-us](https://github.com/An-nym-us)**: the owner, who decides what Strata is and how it works
- **[Claude](https://claude.com/claude-code)** (Anthropic): AI assistance with design, code, security review and tests
- **[DeepSeek](https://www.deepseek.com/)**: AI assistance with code generation, refactoring, tests and documentation

The full list is in [CONTRIBUTORS.md](CONTRIBUTORS.md).

## License

Free to use, change and host for your own organization. You may not sell it, use it for military or harmful purposes, or host it for
others without written approval. The [license](LICENSE.md) has the exact terms.

## Everything in detail

Odoo's app system in C++. Apps declare models, fields, methods and screens; the server builds its model classes from the apps that are
installed. Apps are separate libraries, mounted at run time. A running server has exactly one database, with one set of installed apps.

Every function and type an app may use is in the headers of [include/Strata](include/Strata). Whoever works on Strata itself
starts with [CLAUDE.md](CLAUDE.md).

For trying what phase two added on the demo, see [docs/TRYING.md](docs/TRYING.md).

`third_party/` holds what was not written here: cpp-httplib 0.70.0 and nlohmann/json 3.12.0 (the server only), pugixml 1.15 (views and
data files), miniz 3.0.2 (the zip in a workbook, the packing in a PDF or PNG), libHaru 2.4.6 (PDF files) and the fonts Noto Sans and
Noto Serif, which are built into the server.

Click a subject to open it.

<details>
<summary><b>Install a server</b></summary>

### Install a server

First-version installers for Windows and Debian/Ubuntu live in [installer/README.md](installer/README.md). They ask before each step:
optional PostgreSQL and Redis, copying a built release into a program folder, writing `strata.conf` with a sealed master password, and
registering a service at boot; running them again offers an update. Both have a no-change dry run (`installer\install.ps1 -WhatIf` and
`installer/install.sh --dry-run`). Read the scripts and their safety notes before running either as administrator; this version has not
been run against a real installation yet.

</details>

<details>
<summary><b>Run a server: settings, updates, databases, logging in, the HTTP interface</b></summary>

### Remote calls

```
build/strata serve -c strata.conf --install sale      # one server for each database
```

starts a server on `http://127.0.0.1:8700/api`. Every request is a transaction of its own, kept if it succeeds.

#### The settings file: strata.conf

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

#### Updating to a new version

Read [CHANGES.md](CHANGES.md) first: it says at its top what is different after the update.

1. Stop **every** server of the database, those on other computers too. An old and a new version on one database at the same time
   can give two records the same number.
2. Back up the database, the files in `data_dir` and the key that seals passwords (`--secrets`). A database a newer version has opened does not open
   with the old one any more: the backup is the way back.
3. `strata apps check <apps folder> --db <database>`, with the new version, says what stands in the way of your own apps, and changes nothing about them.
4. Start **one** server and let it upgrade; start the others once it serves. Of two that begin the upgrade at the same moment one stops with
   an error. Nothing is damaged by it: start it again.

#### The database manager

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

#### JSON-RPC 2.0, with batches

```
POST /api/rpc
[{"jsonrpc": "2.0", "id": 1, "method": "res.partner.create", "params": {"values": {"name": "Ada"}}},
 {"jsonrpc": "2.0", "id": 2, "method": "sale.order.confirm", "params": {"ids": [7]}}]
```

`method` is `<model>.<action>` (search, count, read, create, write, unlink, or a method of the model) and `params` the body the plain route takes; `info`, `apps`, `models` and `model` describe the
server. The calls run in the order given, each its own transaction; on `/api/rpc/atomic` the whole batch is one.

#### Logging in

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

#### Who may ask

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

#### Crash reports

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

</details>

<details>
<summary><b>Companies, users and roles: who may see and change what</b></summary>

#### Several companies

A user is given the companies they work in and ticks in the bar the ones to work in now; the first ticked is the current company, where new
records start. Multi-company is a switch in Settings, off at first.

| | |
| --- | --- |
| A record of one company | `Many2one("company_id", "res.company").DefaultFrom("_default_company")` |
| A record shared by chosen companies | `Many2many("company_ids", "res.company")`: none listed means every company (`res.partner`) |
| The rule | `FDomain{{"company_ids", ST_EQ, FValue()}} || FDomain{{"company_ids", ST_IN, UserCompanies}}`, global |
| A link that must stay inside the company | `.CheckCompany()`: the linked record must be shared with every company of this record, or with all; otherwise the save is refused |
| Which companies a session works in | `POST /api/session/companies {"ids": [3, 1]}`; until then the user's own company |
| For one request, and for an API key | `"context": {"allowed_company_ids": [3, 1]}`; a key without it works in all of its user's companies |
| In C++ | `Core::WorkIn(Env, Ids)`, `Core::WorkingIn(Env)`; `Env().Company()` is the current one |

Whoever manages users gives and takes companies, from the user (**Works in**, `company_ids`) or the company (**Users**, `user_ids`). It holds at
once, for open sessions too. A user's own company (**Starts in**, `company_id`) must be one of theirs.

#### Users and roles

`res.users` (a user is a contact), `res.groups` (a role), `ir.model.access`, `ir.rule`, `res.users.apikeys` and `res.users.session` have Odoo 19's
tables. User 1 (`__system__`) is the system itself and never logs in. `base.user_admin` starts with the password `admin`. Base ships the roles
Internal User, Contact Creation, Access Rights (manages users, roles and companies) and Settings (the administrators).

A role built on others (`implied_ids`) has what they have. Its own access rows say what it changes: `mode` allow, remove (takes back
an allow of a base, for this role only) or forbid (wins over every allow). Record rules are switched on per role the same three ways (`rule_groups`,
`remove_rule_ids`, `forbid_rule_ids`). A role that contradicts itself or what it is built on is refused when saved. Roles, access rows, rules and
external ids an app ships change with the app only: people may change who holds such a role, nothing more.

| Odoo | Strata |
| --- | --- |
| `records.sudo()`, `records.sudo(False)` | `Records.Sudo()`, `Records.Sudo(false)` |
| `self.env.su`, `self.env.uid`, `self.env.user` | `Records.IsSudo()`, `Env.Uid()`, `Env.User()` |
| `self.env.user.has_group('base.group_system')` | `Env.HasGroup("base.group_system")` |
| `records.check_access('write')` | `Records.CheckAccess(EPerm::Write)` |
| `<record model="ir.rule">` with `domain_force` | `FRecordRule Mine = Rule("order_personal_rule", LOCTEXT(...), FDomain{{"user_id", ST_EQ, Strata::UserId}}).OnFor({"sale.group_sale_salesman"});` |
| `user.id`, `user.partner_id.id`, `company_id`, `company_ids` in a rule | `Strata::UserId`, `UserPartner`, `UserCompany`, `UserCompanies` |
| `fields.Char(groups=...)` for a password | `FChar Password = Char("password").Secret();` |
| `fields.Float(groups="sale.group_sale_salesman")` | `.Groups("sale.group_sale_salesman")` |
| `<page groups="...">`, `<field groups="...">`, `<menuitem groups="...">` | the same attribute |

- `Sudo()` gives the same records with rights and rules not checked; what is reached from them carries it, and nothing carries into the
  next request. `create_uid` and `write_uid` always name the real user.
- A rule is `.Global()` for everyone, `.Perms(...)` for some operations, `.OnFor({...})` or `.ForbidFor({...})` for roles. It becomes a row
  `<app>.<key>`, goes with the app, and comes from C++ only: a data file that makes an `ir.rule` fails the install.
- A refusal throws `FAccessError` (status 403). A `Secret()` field is never sent, described, written, searched, sorted or grouped by from outside,
  for an administrator either; a user's own code needs `Sudo()` to search by one.
- A list of roles on a field or part of a screen is separated by commas; whoever holds one passes. In a view `!` keeps the thing from a role's
  holders: `groups="base.group_user,!sale.group_sale_manager"`. Holding a role counts with the roles built on it. A field's `.Groups` takes no `!`.
- A role can stand under a heading (`privilege_id`, Odoo 19's `res.groups.privilege`), `sequence` orders the levels, and `access_summary` says as JSON
  what it may do.

**Roles that count in some companies only** (the user's Roles page; model `res.groups.limit`). A record of a company is held to the roles that
count in that company; a record of none, `HasGroup` and what is kept for a role, to the roles that count in every company worked in; a
menu, to those that count in one of them. A role with no line counts everywhere. Roles that manage users cannot be limited.

#### What is not there for a user

What is kept from someone is answered exactly as what does not exist, and left out of everything that lists.

| What | For whom it is not there |
| --- | --- |
| a model | whoever is allowed none of read, write, create and delete on it |
| a menu entry, a window action | whoever holds none of its `groups=`, or may not read what it opens; a menu with nothing under it |
| a field with `.Groups(...)`, a part of a screen with `groups=` | whoever's roles do not pass the list |
| a field that lists records | whoever may not read the model listed |
| a `Secret()` field | everyone outside |
| New, Save, Delete | whoever's roles do not allow it: the server says what the user may do (`may`), the client leaves the rest out |
| the list of apps, the tables that say what exists (`ir.model`, `res.groups`, `ir.rule`, menus, ...) | whoever does not administer the database, or manage users |

Someone who is allowed something on a model is told plainly what they may not do with it. A kept field is still worked out and stored: code
reads and writes every field.

#### What a user may do and see

An environment made for a user (`Host::NewEnvAs(uid)`) is checked in the core at every read, search, create, write and delete. The system's
(`Host::NewEnv()`) and anything done through `Sudo()` are not. Every request to the server is the logged-in user's.

- **The model.** An operation is allowed if a role they hold allows it, or a row with no role does, or nobody is given anything on the
  model and they are an administrator; and no role they hold forbids it. An archived user may do nothing.
- **The records.** Every global rule, and one of the rules switched on for their roles (if any is), and none of those forbidden to a role
  they hold. A rule no installed app declares chooses no record.

| Where | What is checked |
| --- | --- |
| search, count, read_group, name_search, `ForEachBatch` | the right to read; hidden records are in no result, count or sum |
| a search through a link (`order_ids.amount`) | the right to read the linked model, and its rules |
| reading a value | the right to read; a hidden record is refused in the words of one that does not exist, and `Exists()` leaves both out |
| following a list, or a link to one record | the list shows what the user may read; a link gives the id, reading it is refused if hidden |
| create | the right to create; the stored record must pass the create rules, or it is taken back |
| write, delete, `Increment` | the right, and the rules, before the change. What the record is after it is not checked |

Stored computed values, related fields and the part kept on a delegated parent are worked out with everything in reach; other computed
fields run as the user. A company the context names must be one of the user's. A committed change of roles, rights, rules, companies or settings
reaches every server of the database by the next transaction, whoever made it: PostgreSQL notes it in the table `strata_change`.

</details>

<details>
<summary><b>Screens: views, actions, menus and the web client</b></summary>

### Views, actions and menus

Screens are Odoo's XML, kept in `ir.ui.view` and shipped as data files. The kind of view is its outermost element.

```xml
<record id="view_order_form" model="ir.ui.view">
    <field name="name">sale.order.form</field>
    <field name="model">sale.order</field>
    <field name="arch" type="xml">
        <form string="Sales Order">
            <header>
                <button name="confirm" string="Confirm" type="object" invisible="state != 'draft'"/>
                <field name="state" widget="statusbar"/>
            </header>
            <sheet>
                <group name="order"><field name="name" readonly="1"/><field name="partner_id"/></group>
                <notebook>
                    <page string="Order Lines" name="lines">
                        <field name="line_ids"><list editable="bottom"><field name="name"/><field name="price"/></list></field>
                    </page>
                </notebook>
            </sheet>
        </form>
    </field>
</record>
<record id="action_orders" model="ir.actions.act_window">
    <field name="name">Orders</field>
    <field name="res_model">sale.order</field>
    <field name="view_mode">list,form</field>
</record>
<menuitem id="menu_sale_root" name="Sales" sequence="20"><menuitem id="menu_orders" action="action_orders"/></menuitem>
```

Any app can change any other app's screen. A view with `inherit_id` holds changes, each naming a place in the other view; the lowest `priority` number goes first:

```xml
<field name="inherit_id" ref="contacts.view_partner_form"/>
<field name="arch" type="xml">
    <data>
        <xpath expr="//group[@name='contact']" position="inside"><field name="credit_limit"/></xpath>
        <field name="kind" position="after"><field name="revenue"/></field>
    </data>
</field>
```

| `position` | What happens at the place named |
| --- | --- |
| `inside` (the default), `after`, `before` | what the change holds is added at the end inside it, or next to it |
| `replace` | it takes its place (nothing inside: the element is removed); an element whose whole text is `$0` gets a copy of the element replaced there, so a change can wrap it: `<xpath expr="//field[@name='x']" position="replace"><div class="w">$0</div></xpath>` |
| `attributes` | `<attribute name="readonly">1</attribute>` sets one; `add=` and `remove=` change a list like `class` |
| `move` | on an element inside a change: the element it names is moved there instead of copied |

A view is checked when it is saved, for a data file at install: well-formed, every change finds its place, every `<field>` is a field of the model. A
model nobody wrote a view for gets a plain list, form and search. A button (or a board card's `<a>`) with `type="object"` names a method the model has, not
starting with `_` and taking no arguments; in a field's sub-view it is the linked model's. In a form, `<label for="x">` names a field that is in the form, and
a label with neither `for` nor `string` is refused.

| For a client | |
| --- | --- |
| `GET /api/menus` | the menu as a tree; each entry has its action's model and id |
| `GET /api/actions/<id>` | a window action: model, kinds of view, conditions and context as JSON |
| `POST /api/models/<model>/get_views` | `{"views": [[false, "list"], [false, "form"], [false, "search"]]}` gives each view's XML, combined, the model's fields, `may` (which of create, write and unlink the user's roles allow), and `documents` (what its records can be printed as: `id` and `name`) |

In C++: `Base::GetView(Env["sale.order"], 0, "form")`. Conditions written the Odoo way are kept and, where they are plain values, also given as JSON in `domain-json`.
A link whose records have a `color` says `"colored": true`.

- **`<graph>` and `<pivot>`**: `<field name="amount_total" type="measure"/>` is added up, `type="row"` and `type="col"` in a pivot, other fields of a graph group, `interval="month"` on a
  date, `invisible="1"` leaves a field out of the choices. A bar or cell opens the records it counts. Measures must be stored.
- **`<calendar>` and `<gantt>`**: `date_start`, `date_stop` (or, in a calendar, `date_delay`, hours), `all_day`, `color`, `mode` or `default_scale` (year, quarter, month, week, day, hour),
  `scales`, `quick_create="0"`; in a Gantt chart `default_group_by`, `progress` (a percentage), `dependency_field` and `dependency_inverted_field` (the arrows). With more than
  1,000 records in sight their numbers are shown instead.
- **`<kanban>`**: a card is written in `<card>` and its menu in `<menu>` (no QWeb: no layout holds code), with `default_group_by`, `highlight_color`, `quick_create`, `<progressbar>`.
  `GroupExpand("<method>")` on a many2one gives the groups to show although they are empty (`read_group` with `"expand": true`).
- **`<activity>`**: what is planned as a table: `<activity><field name="project_id"/></activity>`, and `activity` in the action's `view_mode`.
- `create="0"`, `edit="0"`, `delete="0"` on a `<list>` or `<form>` take buttons away; they never give a right.
- A button with `type="action"` and `name="%(app.action)d"` opens another screen, with the record's `active_id` in its conditions and defaults.
- In a search view, filters next to each other are alternatives; a `<separator/>` starts a set that must hold as well.
- `precision="minute"` (second, minute, hour, day) or `options="{'show_seconds': False}"` says how exact a time is shown; `widget="float_time"` shows and takes hours as 7:30.

**Numbers above a view**: a board or a list can begin with a strip of them. Each counts records of an action, and a press opens those:

```xml
<tiles>
    <tile string="Late" action="%(action_tickets)d" domain="[('late', '=', True)]" tone="danger"/>
    <tile string="Hours to close" action="%(action_tickets)d" domain="[('close_date', '&gt;=', 'today -30d')]" measure="close_hours:avg" widget="float_time"/>
    <tile string="Satisfied" action="%(action_tickets)d" domain="[('rating', '=', 'good')]" of="[('rating', '!=', False)]" tone="success"/>
</tiles>
```

`measure` is a total instead of a count, `of` makes it a share of those records, `tone` is info, success, warning or danger. On a card,
`<div class="card-numbers"><span><field name="open_count"/> open</span></div>` puts numbers side by side.

The sample app `apps/project` shows all of these; `apps/project_demo` fills it with 5 projects and about 200 tasks, and has a method that makes a million.

#### The chatter: messages, changes and activities on a record

A model that takes the mixins of the app `mail` has a chatter: the parents, the fields whose changes are told, and one tag in the form.

```cpp
static constexpr auto _inherit = "mail.thread, mail.activity.mixin";
Strata::FMany2one StageId = Many2one("stage_id", "project.task.type").Tracking();        // a change is told
Strata::FMany2many UserIds = Many2many("user_ids", "res.users").Tracking().Assigns();    // and these people follow
```

```xml
<form> <sheet> ... </sheet> <chatter/> </form>
```

Not as in Odoo, each model has message and activity tables of its own with a real link (`project.task.message`, `project.task.activity`).

| What | Who may |
|---|---|
| read messages and activities, comment, write a note, follow | whoever may open the record |
| plan, change, tick off an activity | whoever may change the record |
| change or delete a comment or a note | the one who wrote it |
| be named with `@`, be given an activity | whoever may open the record; nobody else is offered |
| see the old and new value of a field kept for some roles | those roles |

Messages are written only by the methods `message_post(body, "comment" or "note", [user ids])`, `message_update`, `message_delete`, `message_subscribe` and
`message_unsubscribe`. A comment goes to the followers' inboxes, a note only to the people it names; who asks for it is told by email instead
([Email](#email)). `tracking_disable` in the context, from code only, keeps all of it silent.

For other apps with the same need:

| | |
|---|---|
| `One2many("message_ids", "mail.message", "res_id").OwnTable()` | on an abstract model: each model that takes it gets a line model of its own, `<model>.<last word>`, whose rights are those of the record it belongs to |
| `_by_code = true` | the model is written by its methods under sudo alone, whatever the access rights say |
| `Relation("%_follower_rel", ...)` | `%` is the model's own table, so that each has its own relation table |
| `.Tracking()`, `.Assigns()`, `FieldsWith("tracking")` | marks on fields, and the fields with a mark that the user may see |
| `Records.AllowedFor(uid, EPerm::Read)` | those of the records another user may read |

### The web client

`client/` is a Vue 3 application that draws the installed apps from the menu, the window actions and the views the server sends. Nothing is written in
JavaScript per app.

```
cd client && npm ci && npm run build && cd ..
createdb mydb
build/strata serve build/apps -d mydb --install sale --client client/dist
```

A PostgreSQL database is required ([strata.conf](#the-settings-file-strataconf) says how to reach it): every save is in it before it is answered, and without one the
server does not start.

Then open `http://127.0.0.1:8700/` and log in: the first time as `admin` with the password `admin`, which the next screen has you replace. While working on the
client, run `strata serve` without `--client` and, in `client/`, `npm run dev`. `npm test` runs its unit tests.

| Screen | What it does |
| --- | --- |
| Home | every app the user has a menu of; type to narrow, Enter opens the first |
| Board | cards in columns by any field or day; a card dragged is saved at once, with Undo; columns of stages are changed by whoever may change stages |
| List | search, filters, group-by; click a heading to sort; sums where the view says `sum=`; tick rows (all of them to 100,000) to delete |
| Form | `invisible=`, `readonly=` and `required=` are worked out as you type; leaving a record with changes saves it |
| Company picker | in the bar: tick the companies to work in, click a name to work in that one alone |
| Settings | the apps' settings with a search box; for whoever manages users also Users, Roles and Companies |
| My account | password, two-factor login, passkeys, logins (each can be ended), API keys, AI agents |

Roles are chosen one line per app ("Sales: None / Own Documents Only / All Documents / Administrator"). What a role may do comes from the apps, so it is looked at and
assigned there, not made. `<widget name="user_access"/>` (a user's password and keys) and the field widgets `roles` and `role_rights` are the client's own.

**The address is where the person is**: `#/a/6` is the list of window action 6, `#/a/6/12` record 12 in it, `#/a/6/12/m/res.partner/7` the contact reached from it
through a link. The search, filters, grouping, order and page are in it too, so back, forward, breadcrumbs and a copied address all lead to the same
screen.

It is dark by default, with a switch in the bar. Movement is one shared set (`motion.js`, `style.css`, `CountUp.vue`); a screen gets it by being built from the same
pieces, and someone whose system asks for less motion gets none. The browser runs only scripts that came from the server, and text from records is always put on
screen as text.

#### Live screens

What somebody else saves shows by itself on every open screen, within a few seconds. Nothing in a model, an app or a view says so. The answer to a
question comes with a sealed note of what it was made from; the client sends the notes of all that is on screen every 1 to 4 seconds (`POST /api/live`), and only
what changed is asked again, with that person's rights.

- A changed row changes in place and lights up. New rows wait behind "3 new" while the screen is being used. A form does not change by itself: it says who
  saved the record and offers the new version, and shows who else has it open. What a person changed themselves is never offered to them: the server
  says with an answer whether they had a hand in it (`mine`), and it simply shows.
- A view asks with `live.ask` (from `useSearch`, or `useLive` in `client/src/server/live.js`). A question asked once says why in a comment `// asked once: ...`; a test
  refuses any other.
- Saving waits for none of it. With 5,000 open screens and ten saves a second a change showed after 1.8 s (half) to 3.9 s (95 of 100); measure with
  `node tools/journeys/crowd.mjs <build folder> --db "postgres:..."`.
- The switch is "Live Screens" in the settings. What a window asks by itself is sent with `Asked-By-Itself: 1` and does not keep a login alive.
- Not heard: what another program, or another Strata server, writes into the database; a linked record that only a condition looks at, for totals.

</details>

<details>
<summary><b>Email, help desk, printing and files</b></summary>

### Email

Written and answered from the record it is about, in its chatter (app `mail`), for every model with `mail.thread`. A letter waits 10 seconds (it can be
taken back), then goes from the writer's own mailbox, else the company's server. An answer goes on its record; a letter to an address that makes records
makes one; from somebody known it goes to Emails to Sort; a stranger is told in a few fixed words that it was not delivered.

| What | Where it is set |
|---|---|
| the company's sender address, for "Ada (Your Company)" | Settings |
| servers that send (SMTP), tried by priority | Settings, Mail Servers |
| mailboxes letters are fetched from (IMAP), and addresses that make records | Settings, Incoming Mailboxes and Email Addresses |
| signing in with Google or Microsoft instead of a password | Settings, Mail Providers: the form says step by step how Strata is registered there |
| texts to use again, with fields of the record, in several languages | Settings, Email Texts |
| one's own mailbox, signature, and whether news comes by email or inside Strata | Preferences |
| who sorts what fits nowhere | the role "Sorts incoming emails" |

- Whoever may see a record may write to its customer. Nobody is added unasked. A letter shows nothing its writer may not see.
- Passwords and permissions are sealed (AES-256-GCM) with a key in the file `secrets.key`, in the data folder of the account the server runs as
  (or where `--secrets` says), not in the database. **A backup needs both.**
- A letter is shown as its words only: no pictures are fetched and nothing in it runs.
- A letter over 50 MB stays in the mailbox. More than 20 letters in two hours from one address go to the emails to sort.
- A stranger's notice carries none of the stranger's words. An address gets one a day (whatever stands behind a `+` in it), a domain five a
  day, all together sixty an hour; over that the letter goes to the emails to sort and no notice is sent. Lists, machines, `noreply` and
  `postmaster` are never answered. Who really sent a letter is not checked (no SPF, DKIM or DMARC): a notice can reach somebody who never wrote.
- What a provider permitted is sent to the mail server the provider's own form names and to no other.

A model whose records are made of letters takes `mail.alias.mixin` and says what to fill in:

```cpp
static constexpr auto _inherit = "mail.thread, mail.alias.mixin";
STRATA_METHOD("_message_new", MakeFromLetter)
int64_t MakeFromLetter_Implementation(Strata::FSuper Super, std::string_view Letter, std::string_view Defaults);
```

After the letter stands on the record, `_message_made(Letter)` is called. `Mail::SendAutomatic` (`apps/mail/MailOut.h`) sends a letter by itself: from the
company, in the customer's language, with buttons that lead to a page; one address gets ten in two hours at the most, and the addresses nobody
here has written to thirty an hour together.

#### Pages opened from an email

The **only page without a login** is the one behind a secret link in an email: `/open/<secret>/<choice>`, for one record and some days. Opening it changes
nothing; what is pressed on it does. A wrong link, an old one and a deleted record are answered alike. A model has such a page with the mixin
`ir.open.page` (`base/models/ir_open_page.h`): `_open_page` says what stands on it, `_open_answer` takes the answer, and `Base::OpenLinkTo(Record, Days)` makes the link.
There is none until an administrator has logged in over an encrypted connection, or `web.base.url` was written down.

`Base::Worded(Record, "partner_id.name")` (`base/models/ir_wording.h`) writes a field out as a person reads it: in the language and on the clock of the
work, and empty where the user may not see it.

### Help Desk

The app `helpdesk`: an email to a team's address becomes a ticket on a board of stages, and the conversation goes on there.

| | |
| --- | --- |
| Handing out | off, everybody gets as many, everybody has as many open ones, or by tag |
| Time promises | "urgent tickets reach Solved within 8 hours": in the team's working hours, without the time in stages such as On Hold |
| Silent tickets | closed after so many days without a word, if the team wants it |
| Ratings | the letter that says "solved" has three faces; the page behind them takes a comment, for 30 days, once |
| Reports | tickets, promises kept, ratings, as charts and pivot tables |

Two roles: User works on tickets and cannot delete them, Administrator also keeps teams, stages and promises. A team can be for its members only;
whoever a ticket is assigned to sees it in any case. **Working hours** are in the app `resource` (Settings, Working Hours); `apps/resource/WorkingTime.h` counts with them.

### Printed documents

The server makes the PDF itself. An app describes a document as a view whose outermost element is `<document>`, changed by others as screens are:

```xml
<document string="Quotation / Order" address="partner_id" lang="partner_id.lang">
    <title string="Quotation" domain="[('state', '=', 'draft')]"><field name="name"/></title>
    <group><field name="date_order" string="Date" widget="date"/><field name="user_id"/></group>
    <field name="line_ids"><list><field name="name"/><field name="price" widget="monetary"/></list></field>
    <group class="totals"><field name="amount_total" string="Total" widget="monetary"/></group>
    <field name="note"/>
    <p>Thank you for your order.</p>
</document>
```

| Element | On the paper |
|---|---|
| `<title>` | what it is called, and the file with it; of several the last whose `domain` the record meets |
| `<group>` | facts side by side; with `class="totals"` sums at the right end, the last one the sum of all |
| `<field>` with a `<list>` in it | a table, its headings repeated on every page |
| `<field>`, `<p>` | a text under its label (`nolabel="1"`: without), and words for everybody |

Any of them takes a `domain`; what is empty is left out. `address` names the link to whom it goes to, `lang` whose language it is in. Every model with such a view
has Print in its gear menu and on its form, and the document goes along with an email at one click. It shows only what whoever prints it may see.

A company's look is on its form, under Documents: one of four looks, two colours, the letters, the paper (any size from 5 cm to 1.20 m), a tagline, a
footer; the logo is a PNG or JPEG up to 4 MB. The fonts have the Latin, Greek and Cyrillic letters; others print as empty boxes.

A document can also go straight to a printer on another machine. A Settings administrator adds the printer (Settings, Printers) and names the account
of the machine beside it, which works in the printer's company; that machine keeps the Print Station screen open in Chrome or Edge in its silent printing mode (or runs `tools/print-helper`
where no browser stays open), and prints what comes. Only that account takes the printer's documents, at most 50 wait, and a document is deleted with
its PDF as soon as the machine says that it printed. Several stations may be open for one account: each takes one document at a time for itself (`claim_job`),
for two minutes or until it says how it went (`end_claim`); one that did not print waits a minute.

### Files and pictures

```cpp
FMany2one Photo = Image("photo");       // a picture
FMany2one Contract = File("contract");  // one file
FMany2many Papers = Files("papers");    // any number
```

- Whoever may see the field of the record may open its files; whoever may change the record may add and remove them. Nobody has a right to the rows of
  `ir.attachment` themselves. A file nobody's record takes within a day goes, and so do those of a deleted record.
- A file can be 2 GB, sent in pieces of up to 8 MB that go on from where they stopped. What it is is told from its first bytes: PNG, JPEG, GIF and WebP
  pictures, PDFs, MP4 video and UTF-8 text are shown where nothing in them can run; sound files are not recognised and are only downloaded, as is all else.
- Every model with the chatter has a place for files (`attachment_ids`). `widget="avatar"` draws a picture round, `widget="attachment_image"` across a card,
  `class="oe_avatar"` puts it in the corner of a form.
- The bytes are in the folder given with `--files` (`strata-files` where the server runs, unless said), the rest in the database. **A backup needs both.** When the
  folder is away or full, adding a file is refused and everything else goes on.

</details>

<details>
<summary><b>Write an app: models, inheritance, and what stays the same between versions</b></summary>

### Writing an app, step by step

```
build/strata new todo            # creates apps/todo
```

An app is a folder with `app.json` (see [App dependencies](#app-dependencies)), a five-line `CMakeLists.txt` and one or more `.cpp` files. A
model is a class, declared the way Odoo declares one:

```cpp
#include <contacts/Contacts.h>   // the contacts app's classes: FContactsPartner adds to base's FResPartner
using namespace Strata;

struct FSalePartner : TExtend<FSalePartner, FContactsPartner>     // _inherit = 'res.partner'
{
	FFloat     CreditLimit = Float("credit_limit").Default(100.0);
	FSelection Kind        = Selection("kind").SelectionAdd({{"reseller", "Reseller"}}).Required(); // declared again: only what is named changes

	STRATA_METHOD("greeting", Greeting)              // contacts defines it; this overrides it
	std::string Greeting_Implementation(FSuper Super)
	{
		return Super() + " <" + Email + ">";         // Super(): the version this one replaces
	}
};

struct FSaleOrder : TModel<FSaleOrder>
{
	static constexpr auto _name = "sale.order";
	static constexpr auto _description = "Sales order";
	static constexpr auto _order = "name";

	FChar                     Name        = Char("name").Required();
	TMany2one<FSalePartner>   PartnerId   = Many2one("partner_id", "res.partner").Required().OnDelete(Restrict);
	FSelection                State       = Selection("state", {{"draft", "Draft"}, {"sale", "Confirmed"}}).Default("draft");
	TOne2many<FSaleOrderLine> LineIds     = One2many("line_ids", "sale.order.line", "order_id");
	FFloat                    TotalAmount = Float("total_amount").Compute("_compute_total").Depends({"line_ids.price"}).Store();

	STRATA_METHOD("_compute_total", ComputeTotal)
	void ComputeTotal_Implementation()
	{
		for (FSaleOrder& Order : *this)
		{
			Order.TotalAmount = Order.LineIds.Sum(&FSaleOrderLine::Price);
		}
	}

	STRATA_METHOD("action_confirm", Confirm)
	bool Confirm_Implementation()
	{
		for (FSaleOrder& Order : *this)
		{
			if (Order.TotalAmount > Order.PartnerId->CreditLimit)
			{
				throw FError("order " + Order.Name + " is over the customer's credit limit");
			}
		}
		return Write({{"state", "sale"}});
	}
};

STRATA_APP()
{
	App.Register<FSalePartner, FSaleOrder>();
}
```

| Odoo | Strata |
| --- | --- |
| `_name`, `_description`, `_order`, `_rec_name`, `_table` | the same names: `static constexpr auto _name = "sale.order";` |
| `_inherit = 'res.partner'` | `struct FSalePartner : TExtend<FSalePartner, FContactsPartner>` with the other app's class, or `static constexpr auto _inherit = "res.partner";` without it |
| `_inherit = ['mail.thread', 'portal.mixin']` | `static constexpr auto _inherit = "mail.thread, portal.mixin";` |
| `_inherits = {'res.partner': 'partner_id'}` | `static constexpr std::pair _inherits{"res.partner", "partner_id"};` |
| `class Wizard(models.TransientModel)` | `static constexpr bool _transient = true;` |
| `def action_confirm(self):` | `STRATA_METHOD("action_confirm", Confirm)` above `bool Confirm_Implementation()` |
| `super().greeting()` | take `FSuper Super` as the first parameter, then `Super()` |
| `for order in self:`, `order.amount = 5` | `for (FSaleOrder& Order : *this)`, `Order.Amount = 5.0` |
| `order.partner_id.credit_limit` | `Order.PartnerId->CreditLimit` |
| `sum(order.line_ids.mapped('price'))` | `Order.LineIds.Sum(&FSaleOrderLine::Price)` or `.Sum("price")` |
| `self.write({...})`, `self.search([...])`, `self.create({...})` | `Write({...})`, `Search(FDomain{...})`, `Create({...})` |
| `self.env['sale.order']` | `Cast<FSaleOrder>(Env()["sale.order"])` |

- `Order.Confirm()` runs the newest override first; the body you write is `Confirm_Implementation`, as in Unreal.

  ![How Super() walks the chain of overrides and comes back](docs/pictures/method-chain.gif)

  Each app that overrides a method adds a link to its chain, the app installed last first. `Super()` is a plain call to the
  next link: the caller's frame waits on the stack, and its method goes on at the next line when that link returns.

- Text is plain `std::string`; text fields join with `+` and compare with `==`.
- `Super()` becomes whatever the method returns. Give a number a name before doing sums with it: `int64_t Before = Super(Count);`.
- `TMany2one<FOther>` and `TOne2many<FOther>` know the class on the other side; plain `FMany2one` and `FOne2many` give records without one.
- A model class holds field members and methods, nothing else, and has no constructor. `A = B` does not compile; `A.Rebind(B)` points it at other records.
- An app that publishes its classes in a header (as `apps/contacts/Contacts.h`) lets others build on them.

Underneath is a plainer interface, which can be mixed with classes, also on one model:

```cpp
App.Extend("res.partner")
	.Field("credit_limit", Float().Default(100.0))
	.Method(Contacts::Greeting, [](TCall<std::string_view()>& Self) { return Self.Env().Hold(std::string(Self.Super()) + "!"); });
```

Folders under `apps/` are built with the tree. An app also builds on its own, with any compiler, and needs only the headers:
`cmake -S apps/todo -B build-todo -DSTRATA_ROOT=<this folder>`. Drop the library in the folder the host mounts. The host looks for one symbol,
`strata_app_entry`, checks the interface version (now 17) and data layout, and lets the app register its models. A library goes on working with
every later Strata ("What stays as it is", below); one built for a newer interface than the host's is refused, saying so.

#### How Odoo's inheritance works in compiled code

A model is not the layout of a C++ class. The classes are what an app declares; when its library is loaded, the host reads them
and builds the model as it runs: a table of fields and, for each method's name, a chain of compiled functions, one for each app
that gives one. Which app adds what, and in which order, is settled once then; after that every call is compiled code.

```mermaid
flowchart LR
    subgraph apps["App libraries, loaded as the server runs"]
        base["base<br/>FResPartner<br/>_name = res.partner<br/>name, email<br/>greeting()"]
        sale["sale<br/>FSalePartner : TExtend#lt;FResPartner#gt;<br/>_inherit = res.partner<br/>credit_limit<br/>greeting(FSuper Super)"]
    end
    subgraph model["The model res.partner, built at load time"]
        fields["Fields, by number<br/>name · email · credit_limit<br/>(a field added later is a new column, nothing is recompiled)"]
        chain["Method chain greeting<br/>sale ▸ base<br/>a call starts at the newest; Super() runs the next one"]
    end
    base -->|registers| fields
    sale -->|adds a field| fields
    base -->|registers| chain
    sale -->|puts its override on top| chain
    chain --> call["Partner.Greeting()<br/>one jump to compiled code, no lookup by name"]
    fields --> records["Records: values held per field,<br/>a field member is a small handle into them"]
```

- Installing or removing an app rebuilds the tables and chains; the records stay in PostgreSQL.
- The interface version keeps a library built for an older Strata working with a newer one.

### App dependencies

```json
{ "name": "loyalty", "version": "1.3", "depends": ["contacts 1.2"], "after": ["sale"] }
```

`"contacts 1.2"` takes contacts 1.2 or newer, below 2.0; `"contacts"` takes any version. `"after"` needs nothing: when sale is installed too, loyalty is set up after it (its
overrides run first). Where that leaves a choice, the first by name goes next. A circle is refused.

The build writes into each library the fingerprint of its headers and what it was built against. An app built against another major version of one it needs is
refused; one built against a newer version or other headers of the same major runs with a loud warning. A database does not open while an
installed app's library is missing, stale, older than the version the database has, or lacks what it needs; every problem is listed:

```
strata apps check build/apps --db postgres:dbname=mydb                    # what is wrong, per app
strata apps check build/apps --db postgres:dbname=mydb --off sale         # kept out at start, records stay
strata apps check build/apps --db postgres:dbname=mydb --on sale          # back in, with what it needs
strata apps check build/apps --db postgres:dbname=mydb --run-anyway sale  # accept this mismatch, not the next
strata apps check build/apps --rebuild sale                               # cmake --build, then check again
strata apps check build/apps                                              # every mounted app, no database
```

The choices are kept in `ir.config_parameter`, `strata.apps.<app>`. A switched-off app keeps its tables and records, nothing of it runs or shows, and the apps that need it are
switched off with it. `--off` does not replace a stale or older library; one that is lost for good can be switched off. A real break cannot be run anyway.
The check also lists every spot where only the apps' names decided the order; `"after"` decides it instead.

#### Apps while the server runs

The Apps screen (home, for whoever holds Settings) lists every app in the folder with Install, Upgrade and Uninstall. Running requests finish (30 s at most), new ones
wait a moment, nobody is logged out; if it fails, everything is as before. A library comes from the server's own disk, never from a browser: put it into the
apps folder and press "Look for new apps". One built without the server's protections is refused unless "run anyway" is chosen for it.

A newer version is a file beside the old one (`sale-1.3.dll` beside `sale.dll`) and runs once Upgrade is pressed; the older file can go after the next start.
Uninstalling **deletes the app's tables with all their records**: the screen says how many of what and asks for the app's name to be typed. There is no way back but a
backup. Open pages show the old menus until they are loaded again.

### What stays as it is

An app's library is built once. These promises are for whoever builds it, and the checks keep them:

| What | Promise | Kept by |
| --- | --- | --- |
| The interface (`Abi.h`) | It is only added to. A library built for interface 15 or later runs with every later Strata, not built again | `node tools/interface.mjs` compares it with every interface that was released |
| The base app's models | A method or field stays, with its name and type; new ones come beside it | the tests "released: what apps ... build on is still there" |
| What an app was doing | It does the same with a newer Strata | the tests "released: an app ... runs", with a library built from the headers of its day |
| Compilers | Plain C lies between the two: each may be built with its own compiler and version | `node tools/check.mjs --cross` |
| Another app it builds on | A later version of the same major one is taken as it is; a new major version is refused until the app is built for it | "App dependencies", above |

What may still ask for a new build:

- **The end of an interface.** The oldest one taken goes up only with a new major release of Strata, said a year ahead.
- **A protection the server has and the library has not.** The administrator can let such an app run as it is
  (`strata apps check --run-anyway`).
- **Anything new.** A library uses only what was there when it was built.

A library built for interface 15 or 16 may hold a stored total of records others change at the same time, as Strata's own Sale app did. It runs as it
did, and `strata apps check` warns of it: built again, it is refused until it has the total that is added up when read (`SumOf`, `CountOf`).

What is not promised: the source of the headers (an app that is built again may have to change a line), the host's own code
(`Host.h`, `Server.h`, `src/`), and the wording of messages. [CHANGES.md](CHANGES.md) says what each interface added.
The headers of [include/Strata](include/Strata) are everything an app may use.

```mermaid
flowchart LR
    A15[app built for 15] --> S17[Strata with interface 17]
    A16[app built for 16] --> S17
    A17[app built for 17] --> S17
    A17 -. needs a newer Strata .-> S16[Strata with interface 16]
    A15 --> S16
```

A new interface: add to the end of `st_host_api`, raise `STRATA_ABI_VERSION`, write the line in CHANGES.md, and at the
release run `node tools/interface.mjs --release`, which keeps the headers and an app of that day in `tests/released/`.

### Use it from a host program

```cpp
std::vector<std::string> Errors;
Host::MountDir("build/apps", Errors);
std::string Err;
Host::Open("postgres:host=localhost dbname=mydb user=me", Err);   // the database comes first
Host::Install({"sale"}, Err);                                      // pulls in what sale depends on

FEnvPtr Handle = Host::NewEnv();
FEnv Env(Handle.get());
FRecordset Ada = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}, {"email", "ada@example.com"}}));
std::string_view Text = Contacts::Greeting(Ada);
Env.Commit();
```

`"postgres[myschema]:host=localhost dbname=shared"` keeps everything in one schema. Each model gets a table
(`res.partner` becomes `res_partner`) with a `bigserial` id; the installed apps are in `strata_app`. `strata list <folder>` and `strata describe <folder> <app>...` show
mounted apps and the composed models, fields and method chains.

### Transactions and threads

Everything done through an environment is one transaction: nobody else sees it until `Env.Commit()`; `Env.Rollback()`, or closing the environment, throws it
away. `Env.Atomic([&] { ... })` makes one step all-or-nothing inside it.

An environment takes a connection from a pool while its transaction lasts and is used by one thread at a time; any number of threads may open
environments at once. Services with database or process scope are shared and guard their own data. Apps may be installed or removed while environments are
open; these keep the classes they were opened with.

</details>

<details>
<summary><b>Fields and records: relations, searching, computed values, rules and big tables</b></summary>

### Fields

| Odoo | Strata | Holds | PostgreSQL column |
| --- | --- | --- | --- |
| `fields.Char(size=8)` | `FChar Name = Char("name").Size(8);` | text | `text` |
| `fields.Text()`, `fields.Html()` | `FText Notes = Text("notes");`, `FHtml Body = Html("body");` | text | `text` |
| `fields.Integer()` | `FInteger Count = Integer("count");` | `int64_t` | `bigint` |
| `fields.Float(digits=(16, 2))` | `FFloat Price = Float("price").Digits(2);` | `double` | `numeric` (`double precision` without digits) |
| `fields.Monetary()` | `FMonetary Total = Monetary("total");` | `double`, rounded as its `currency_id` | `numeric` |
| `fields.Boolean()` | `FBoolean Done = Boolean("done");` | `bool` | `boolean` |
| `fields.Date()`, `fields.Datetime()` | `FDate Day = Date("day");`, `FDatetime At = Datetime("at");` | `FDateValue`, `FDatetimeValue` (UTC) | `date`, `timestamp` |
| `fields.Selection([...])` | `FSelection State = Selection("state", {{"draft", "Draft"}});` | text | `text` |
| `fields.Binary()`, `fields.Json()` | `FBinary Raw = Binary("raw");`, `FJson Extra = Json("extra");` | bytes, JSON text | `bytea`, `jsonb` |
| `fields.Reference([...])` | `FReference AboutId = Reference("about_id", {{"res.partner", "Contact"}, {"sale.order", "Order"}});` | a record of any of these models; `AboutId.Get().Model()` says which | `text`, as `res.partner,5` |
| `fields.Many2one('res.partner')` | `TMany2one<FResPartner> PartnerId = Many2one("partner_id", "res.partner");` | a record | `bigint`, a foreign key and an index |
| `fields.One2many('sale.order.line', 'order_id')` | `TOne2many<FSaleOrderLine> LineIds = One2many("line_ids", "sale.order.line", "order_id");` | records | none |
| `fields.Many2many('res.partner.tag')` | `TMany2many<FResPartnerTag> TagIds = Many2many("tag_ids", "res.partner.tag");` | records | a relation table |

What a field can be told: `.Required()`, `.Readonly()`, `.String("Label")`, `.Help(...)`, `.Default(value)`, `.DefaultFrom("_default_method")`,
`.Index()`, `.TextIndex()`, `.Copy(false)`, `.Digits(2)`, `.Size(8)`, `.OnDelete(Cascade)`, `.Domain("[('active', '=', True)]")`,
`.CurrencyField("currency_id")`, `.Compute("_compute_x")`, `.Depends({"a", "line_ids.b"})`, `.DependsContext({"company_id"})`, `.Store()`,
`.Inverse("_inverse_x")`, `.Search("_search_x")`, `.Related("partner_id.email")`, `.SelectionAdd({...})`, `.RenamedFrom("old_name")` (the column is renamed at the upgrade; the
old name still reads and writes the field), `.Groups("...")`, `.Secret()`, `.CheckCompany()`, `.Tracking()`, `.Assigns()`.

`TextIndex()` (Odoo: `index='trigram'`) is for a field people type into the search box of a long table. It uses PostgreSQL's `pg_trgm` (on Linux in the
package `postgresql-contrib`); without it searches work, only slower. Of several fields searched together, all need it.

```cpp
Order.DateOrder = Today();                              // FDateValue, in UTC
Order.ValidUntil = Order.DateOrder.Get() + 30;          // thirty days on
if (Order.ConfirmedAt.Get() < Now().AddDays(-7)) { ... }
Orders.Search(FDomain{{"date_order", ST_GE, "2026-01-01"}});   // text is read as a date
```

Every model that holds records also has `create_date`, `write_date`, `create_uid` and `write_uid` (`static constexpr bool _log_access = false;` turns
that off); values given for them are ignored. A model with an `active` field hides the records where it is off from every search and
list of links, unless the conditions name `active`, the search is made `.WithArchived()`, or the context has `active_test` off.

#### Currencies, companies and context

`res.currency`, `res.currency.rate` and `res.company` are part of every database, with Odoo's fields (`<Strata/BaseModels.h>`,
which brings in `<base/models/res_currency.h>` and `res_company.h`).

```cpp
double Rounded = Order.CurrencyId->Round(12.345);               // 12.35 for a currency with cents
double InYen = Usd.Convert(10.0, Jpy, Company, Today(), true);  // at the rate of that company and day
FRecordset Company = Env().Company();                           // the company the work is done for
{
	auto Scope = Env().WithCompany(Branch);                     // until Scope goes away
	auto Dated = Env().WithContext({{"date", "2026-02-15"}, {"active_test", false}});
}
Env().Context("lang");                                          // null when nothing set it
```

### Relations between models

```cpp
App.Model("sale.order")
	.Field("partner_id", Many2one("res.partner").Required().OnDelete(Restrict))
	.Field("line_ids", One2many("sale.order.line", "order_id"));   // lines whose order_id points here
App.Model("res.users").Field("group_ids", Many2many("res.groups").Relation("res_groups_users_rel", "uid", "gid")); // Odoo's relation, column1, column2
```

Read them with a `TField<FRecordset>` key or `Record.Related("line_ids")`. Write them like any field: `FValue::Ids(...)` replaces the list, `FValue::Link(...)` adds,
`FValue::Unlink(...)` removes. Without `Relation()` the table is Odoo's `<table>_<table>_rel`, sorted, with a `<table>_id` column for each side; the other model's field names the same two
columns the other way round, and anything else is refused at install.

| `OnDelete` | When the record pointed at is deleted | Default for |
| --- | --- | --- |
| `SetNull` | the link is cleared | an optional link |
| `Restrict` | the delete is refused, naming what still refers to it | a required link |
| `Cascade` | the pointing records are deleted too, through their own `unlink` | a delegation link |

On PostgreSQL each is also a foreign key.

### Searching

```cpp
Base::Search(Orders, FDomain{{"line_ids.price", ST_GT, 100.0}});            // a path through links: has a line over 100
Base::Search(Partners, FDomain{{"tag_ids", ST_IN, FValue::Ids(Tags)}});     // has one of these tags
Base::Search(Orders, FDomain{{"line_ids", ST_EQ, FValue()}});               // has no lines

const FDomain Cheap{{"amount", ST_LT, 15.0}}, Dear{{"amount", ST_GT, 25.0}};
Base::Search(Orders, Cheap || Dear);                    // conditions side by side must all hold; also &&, ! and FDomain::Any({...})
FDomain().Operator(ST_OR).Where("amount", ST_LT, 15.0).Where("amount", ST_GT, 25.0);   // as Odoo writes it

Base::Search(Orders, FDomain(Mine).OrderBy("amount desc, name").Offset(40).Limit(20));
Base::SearchCount(Orders, Mine);
```

Without `OrderBy` a model's own `_order` applies, then the id; ties always come by id, so pages never overlap. Records can be ordered by any stored field, and by a
link: in the order of what they link to, as its model sorts itself; those without one come last going up and first going down.

### Computed and related fields

The compute method is an ordinary method, which another app can override. The value is worked out again when anything named in `Depends` changes, lines added,
removed or moved included. Without `.Store()` it is worked out when read, and can be searched only when the app gives a search method; with it, it is a column. A
stored computed field of a newly installed app is filled in for the records that exist.

- A compute method can also give a list of records (a `One2many` or `Many2many` with `.Compute(...)`, not stored).
- `.Inverse("_inverse_x")` lets it be set: the method carries the value over to the fields it is worked out from. A related field with `.Readonly(false)` writes
  to the record it reads from. Only a computed field that can be set may be `.Required()`.
- **A worked-out value a person may overwrite**, in place of most `onchange` methods:
  `FFloat Price = Float("price").Compute("_compute_price").Depends({"product_id"}).Store().Readonly(false);`. What was given stays until something it depends on changes.
- **`Depends` is checked**: a compute method that reads a field its `Depends` does not name stops with an error that says which.

#### When something changes

A method can be told when stored fields of its model changed, with what they held before. It runs once for all the records that changed, at the latest
before the next search or the commit, however the change was made. A field set and set back is not told of, and neither is a deleted record; for a
new record every value is a change from empty. Methods that keep setting each other off are stopped after 50 rounds.

```cpp
STRATA_AFTER_CHANGE("_after_state", AfterState, "state")
void AfterState_Implementation()
{
	for (FSaleOrder& Order : *this)
	{
		if (Order.State == "sale" && Order.Before("state").AsStr() != "sale")
		{
			Order.ReserveStock();
		}
	}
}
```

### Rules, copies, forms and lists

| Odoo | Strata |
| --- | --- |
| `_sql_constraints = [('name_uniq', 'unique(name)', 'Taken')]` | `FConstraint NameUnique = Unique("name_uniq", {"name"}, "Taken");` |
| `('qty_positive', 'CHECK(qty >= 0)', '...')` | `FConstraint QtyPositive = Check("qty_positive", FDomain{{"qty", ST_GE, 0}}, "...");` |
| `@api.constrains('date_start', 'date_end')` | `STRATA_CONSTRAINS("_check_dates", CheckDates, "date_start", "date_end")` |
| `@api.onchange('partner_id')` | `STRATA_ONCHANGE("_onchange_partner", OnchangePartner, "partner_id")` |
| `order.copy({'name': 'Again'})`, `Model.default_get(fields)` | `Order.Copy({{"name", "Again"}})`, `Base::DefaultGet(Orders)` |
| `_parent_store = True` and `parent_path` | `static constexpr bool _parent_store = true;` (`parent_path` is added, and kept by the host) |
| `[('order_line', 'any', [('price_subtotal', '>', 100)])]` | `FDomain::SomeLinked("order_line", {{"price_subtotal", ST_GT, 100.0}})`, and `NoLinked` for `not any` |
| `Model.name_search('acme', limit=8)` | `Partners.NameSearch("acme", FDomain(), 8)` |
| `orders.filtered(lambda o: o.state == 'draft')` | `Orders.Filtered([](FSaleOrder& Order) { return Order.State == "draft"; })` |
| `orders.sorted(key=lambda o: o.amount_total, reverse=True)` | `Orders.Sorted([](FSaleOrder& Order) { return Order.AmountTotal.Get(); }, true)` |
| `orders.mapped('partner_id')` | `Orders.Mapped("partner_id")` |
| `a \| b`, `a & b`, `a - b` | `A \| B`, `A & B`, `A - B` |
| `records.exists()`, `record.ensure_one()` | `Records.Exists()`, `Record.EnsureOne()` |
| `Command.create({...})`, `Command.update(id, {...})`, `Command.delete(id)` | `FCommand::Create(Vals)`, `FCommand::Update(Id, Vals)`, `FCommand::Delete(Id)` |

`Unique` and `Check` become constraints in PostgreSQL. A `STRATA_CONSTRAINS` method runs at create and when one of its fields is written, and throws to
refuse. An onchange works on a record that is not saved; computed fields are worked out as they will be on save.

An onchange may also warn the person filling in the form: return `FVals` with `title` and `message`, and `type` `"dialog"` (the default) or
`"notification"`. What it set still applies; an empty `FVals` is no warning, and a method that returns nothing never warns. The texts are the
app's own, translated as any other. When several methods warn in one change, the first title is shown and their messages follow one another;
a dialog is shown if any of them asks for one:

```cpp
STRATA_ONCHANGE("_onchange_partner", OnchangePartner, "partner_id")
FVals OnchangePartner_Implementation()
{
	for (FSaleOrder& Order : *this)
	{
		Order.Note = Order.PartnerId->Comment;
		if (Order.AmountTotal > Order.PartnerId->CreditLimit)
		{
			return Env().Vals({{"title", LOCTEXT("OverLimit", "Over the credit limit").ToString()},
			                   {"message", LOCTEXT("OverLimitText", "This customer is over their credit limit.").ToString()}});
		}
	}
	return Env().Vals();
}
```

Lines are created, changed and deleted in the same write as their record (from outside: `"line_ids": [[0, 0, {...}], [1, 7, {...}], [2, 9]]`):

```cpp
Order.Write({{"line_ids", FCommand::List({
	FCommand::Create(Env.Vals({{"name", "Screws"}, {"qty", 10}})),
	FCommand::Update(Line.Id(), Env.Vals({{"qty", 2}})),
	FCommand::Delete(Old.Id())})}});
```

### Big tables

```cpp
Entries.CreateMany(Many);                                    // std::vector<FVals>: the rows travel together
auto PerJournal = Entries.ReadGroup(FDomain(), {"journal", "day:month"}, {"debit:sum", "__count"});   // by PostgreSQL
Entries.ForEachBatch(FDomain{{"journal", ST_EQ, "CASH"}}, 20000, [](FBigEntry& Batch)   // each batch is let go afterwards
{
	for (FBigEntry& Entry : Batch)
	{
		Entry.Credit = Entry.Credit + 1.0;                   // the changes go out a batch to a statement
	}
});
```

From outside, `create` takes a list in `"values"`, and `read_group` takes `"groupby"` and `"aggregates"`: by any stored field, a date by `:day`, `:week`,
`:month`, `:quarter` or `:year` (a moment by `:hour` too), or a many2many. `"order": "amount:sum desc"` with `"limit"` gives the largest groups;
`"context": {"tz": "America/Chicago"}` says on whose clock a day begins. `Host::SetMemoryLimit(Megabytes)` (or `STRATA_MEMORY_MB`) stops work that would hold
more than that in one environment.

One million rows, seven fields, four indexes, the same PostgreSQL 19 with default settings, beside Odoo 19.0 through its own ORM
([bench/odoo](bench/odoo/bench_odoo.py); Strata 2026-12-12, mean of two runs):

| What | Odoo 19 | Strata |
| --- | --- | --- |
| create, one at a time | 2,500 a second | 55,000 a second |
| create, 10,000 to a call | 13,800 a second | 54,300 a second |
| read two fields of every row in a loop | 380,000 a second | 712,000 a second |
| change one field row by row on an eighth of the rows | 7.7 s | 3.7 s |
| delete an eighth of the rows, 50,000 at a time | 2.3 s | 1.0 s |
| counts, totals, a page, a search | | the same: PostgreSQL does the work |
| the whole run | 97 s | 27 s |
| most memory held | 143 MB | 77 MB |

On records already in memory ([bench/Ops.cpp](bench/Ops.cpp)) Strata's own code is 6 to 270 times faster. More: [bench/lists](bench/lists/lists.mjs) for long lists,
`strata_bench` for single calls.

A list on the screen draws the rows in sight only. It asks for the first 80 records, then once for the ids of the first 100,000 in order, then for 80
records at a time by their ids where one looks; the arrows go on to the next 100,000.

</details>

<details>
<summary><b>Data files, upgrades, scheduled jobs and translations</b></summary>

### Data files, upgrades and translations

The build packs everything in an app's folder into its library, so an app is one file:

```
apps/sale/
  app.json             name, version, depends, and "data": ["data/sale_data.xml"]
  Sale.h  Sale.cpp     models
  data/sale_data.xml   records to load, in Odoo's format
  i18n/<app>.pot       the app's texts, gathered by `strata gather`; a language is a <language>.po beside it (English only for now)
```

The base app, `apps/base`, is laid out as Odoo's `odoo/addons/base`: `models/` has a file for each model under Odoo's name
(`<base/models/res_partner.h>`, which `<Strata/BaseModels.h>` brings in), beside `data/`, `security/`, `views/` and `i18n/`. It is
always there, so the host is built with it instead of mounting it.

#### Data files

The XML is Odoo's. Loading a file again finds each record through its id and updates it:

```xml
<odoo>
    <record id="team_web" model="crm.team">
        <field name="name">Website</field>
        <field name="currency_id" ref="base.EUR"/>
        <field name="member_ids" eval="[(6, 0, [ref('user_ada'), ref('user_bob')])]"/>
    </record>
</odoo>
```

| In a file | What it does |
| --- | --- |
| `<field name="x">text</field>` | the value, read as the field's type |
| `ref="app.id"` | another record, by its id (`id` alone: this app's) |
| `eval="..."` | `True`, `False`, `None`, numbers, texts, `ref('id')`, lists, and the commands `(0, 0, {...})`, `(4, id)`, `(6, 0, [ids])`, `Command.link(...)` |
| `<function model="m" name="method"/>` | calls a method of the model |
| `<delete id="app.id"/>` | removes a record an older version made |
| `data/res.partner.tag.csv` | a CSV file named after its model: a column per field, `id` for the record's id, `field/id` for links |

In code, `Env().Ref("base.USD")` is the record with that id. A mistake in a file stops the install with the app, the file and the reason, and nothing of the
app is left behind. There is no `noupdate`: a record from a file follows the file on every upgrade, and goes when the file no longer has it. What
people are meant to change is made in code (an `App.OnInstall` hook), where `FIrModelData::Assign(Env, "app.id", Record)` gives it an id upgrades leave
alone. The base app ships the common currencies (`base.USD`, `base.EUR`, ...) and a first company (`base.main_company`).

#### Upgrades

Raise `"version"` in `app.json`. The next time a database that has the app is opened, new fields get their columns, the steps between the two
versions run, oldest first, and the data files load again:

```cpp
App.Migrate("1.2", [](FEnv Env)      // in STRATA_APP(); runs once, on databases that had the app at a version before 1.2
{
	FRecordset Old = Base::Search(Env["sale.order"], FDomain{{"state", ST_EQ, "sent"}});
	Base::Write(Old, Env.Vals({{"state", "draft"}}));
});
```

`strata serve ... --upgrade sale` (or `Host::Upgrade`) loads an app's data files again without a version change.

#### Sequences, scheduled jobs, system parameters

```cpp
Order.Name = FIrSequence::Next(Env(), "sale.order");     // "S00042"; each number is given once, with no gaps
Cast<FIrConfigParameter>(Env()["ir.config_parameter"]).SetParam("web.base.url", "https://example.com");
```

A scheduled job is a record of `ir.cron` that names a model and a method (`<field name="model">sale.order</field><field name="method">_cron_remind</field>`), how often,
and when next. `strata serve` looks every minute and runs the due ones as background jobs.

#### Background jobs

```cpp
STRATA_METHOD("_print_all", PrintAll)
void PrintAll_Implementation()                       // runs later, on any server of the database
{
    for (size_t At = 0; At < Num(); ++At)
    {
        Base::NoteProgress(Env(), At, Num());        // the window and the top bar show it
        ...
    }
}
Base::Later(Orders, "_print_all", "Print 400 orders");  // as whoever asks, once what is being saved is saved
```

A job's work and its end are saved in one go; an error undoes all of it. It is tried five times (after 1, 5, 30 and 120 minutes), then it has failed:
a red mark, a to-do, and Try again. One that clashed with somebody else's change is run again at once, three times in all like a request, before that
counts as a failure. One whose server is gone for two minutes waits for another. Everybody sees and stops their own jobs; Settings > Background Jobs
has all. Good ones are kept 7 days, failed ones 90. A server takes two at once (`--jobs 8` for more, `--jobs 0` for none), and `--only-jobs` starts
one that does nothing else. A method that reaches outside the database must bear being run twice: it commits that it is about to, and looks for that
when it starts. An import over 500 rows runs as a job; with `"later": "<a name>"` any import answers with the job, whose `result` is what the import
answers.

#### Settings

A setting is a field of one of two models; the values are rows of one table, `ir.setting`.

```cpp
// _inherit = 'res.config.settings': kept per company, or for the whole database
struct FSaleSettings : Strata::TExtend<FSaleSettings, Strata::FResConfigSettings>
{
    Strata::FFloat DefaultCredit = Float("default_credit").String("Default credit limit").Default(100.0);
    Strata::FChar ApiToken = Char("sale_api_token").Secret();                                 // kept, used, never sent back
    Strata::FChar ShopUrl = Char("sale_shop_url").ForDatabase().Replaces("sale.shop_url");    // takes over that system parameter's value
};
// _inherit = 'res.users.settings': each user's own
Env().Setting("default_credit").AsFloat();   // for the company the work is done for
Env().SetSetting("default_credit", 250.0);   // needs the right to change settings, unless under Sudo()
```

- A company with no value of its own uses its parent company's, then the one every company starts with (made at install from `Default()`). A
  value emptied is that company's own "nothing". A changed `Default()` leaves stored values alone.
- `res.config.settings` is read and changed by the Settings role, `res.users.settings` by each internal user for themselves; `.Groups(...)` keeps a setting for some
  roles. Code reads any setting.
- A screen is told only that a secret has a value (`********`); sending that back changes nothing.
- A setting never installs an app or gives a role. With `.ImpliedGroup("base.group_multi_company")` a yes-or-no setting answers for that name in `groups="..."`.
- An app gets its place on the Settings screen by adding an `<app>` with `<block>` and `<setting>` elements to `base.res_config_settings_view_form`.
- Base's own: multi-company, branches, the shortest password (8 or more), the days a login lasts, two-factor login, live screens, and how dates, times and
  numbers read (each person may choose their own under Preferences). `ir.config_parameter` stays for keys no app declares.

#### Branches

A branch is a company with a parent (`res.company.parent_id`), switched on in Settings. It has from the companies above it their contacts and
currency rates, its parent's currency, and each setting it keeps no value of its own for; never anything of a sibling or of a company below.

- In a rule, `{"company_ids", ST_PARENT_OF, UserCompanies}` is "of the companies worked in, or of one above them"; `ST_IN` is "of exactly those". A `CheckCompany()` link
  may go to a record of a company above.
- A company's parent is set when it is made and does not change. Archiving a company archives its branches; one with branches cannot be deleted.
- Who has only the branch sees its parents' names and never learns of the other branches. Ticking a company ticks the branches of it the person has.

#### Translations

The English in the code is the source, as in Unreal, and each language is one table.

```cpp
#define LOCTEXT_NAMESPACE "Sale"
throw FError(LOCTEXT("OverLimit", "The order is over the customer's credit limit"));
std::string Text = FLocText::Format(LOCTEXT("LineCount", "Order {0} has {1} lines"), Name, Count);
```

`strata gather apps/sale build/apps` collects every `LOCTEXT`, the labels, help texts and choices of the models, and the texts of views, menus and actions into
`i18n/sale.pot`, and brings each `i18n/<language>.po` in line with it. A text whose English changed shows in English until it is translated again. The language
is the context value `lang` (`"context": {"lang": "fr_BE"}`; `fr_BE` falls back to `fr`).

</details>

<details>
<summary><b>Build and test Strata, and the code it is built on</b></summary>

### Build and test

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
once (`npm run build` in `client/`), say in `local/strata.conf` which database ([its settings](#the-settings-file-strataconf)), then *File > Open > Folder* on this folder. Choose "Strata server" beside the green arrow
([launch.vs.json](launch.vs.json)) and press F5: http://127.0.0.1:8700. `main` is at the end of `src/Cli.cpp`; a request
arrives in `Server::Handle` (`src/server/Server.cpp`).

- **PostgreSQL** (libpq) is found by CMake or named with `-DPostgreSQL_ROOT=<folder>`; Strata cannot serve without it. At run time
  `libpq` must be findable, for example with PostgreSQL's `bin` on `PATH`. Tested against PostgreSQL 19.0.
- **OpenSSL** is the first of: `OPENSSL_ROOT_DIR` (`-D` or environment), `-DPostgreSQL_ROOT` (the Windows package carries one), the environment variable
  `STRATA_PG_ROOT` (Windows only), the system's on Linux. With none of them CMake stops and says so. It is searched again at every configure.
- **Tests on PostgreSQL**: set `STRATA_TEST_POSTGRES` to libpq settings (`host=127.0.0.1 dbname=strata_test user=postgres`, a
  superuser: some tests make users and databases). Each test drops what it made (schemas `strata_test_<run>_...`, and databases
  and users named so), and a run first drops what runs that were cut off left: a run says that it lives in the server's own
  database `postgres`, which the user must be able to connect to. Only names of the whole form the tests give are touched,
  never the database the tests work in. What earlier builds left (names without `_t`) is only said, by `strata_tests --tidy --old`,
  and dropped by `strata_tests --tidy --old drop`, which says each thing it dropped or kept. Still, use a throwaway database, on a
  server of its own with `fsync`, `synchronous_commit` and `full_page_writes` off (minutes instead of an hour); never set these
  where records matter. A run says at its start when the server has too few connections or locks for it.
- Every warning is on and stops the build (`/Wall`, `-Weverything`); the few left out are named with their reason in
  `cmake/StrataApp.cmake` and [.clang-tidy](.clang-tidy).

### Sanitizers and protections

`strata_target_flags()` in [cmake/StrataApp.cmake](cmake/StrataApp.cmake) gives the host, every app and the tests the same switches. Set with `-D`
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

### The code Strata is built on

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

### Code style

The C++ follows the Unreal Engine coding standard: `F` for classes and structs, `T` for templates, `E` and `I` for enums and interfaces, PascalCase for functions, variables, members and
namespaces, `b` before booleans, braces on their own line around every block, tabs. Model attributes (`_name`, `_inherit`) are written as Odoo writes them, a method's body is
`Name_Implementation`, and standard C++ types, data (`"res.partner"`), JSON keys and the plain C in `Abi.h` stay as they are. `clang-format -i <files>` applies the layout.

</details>
