# Strata

**An ERP you host yourself, with Odoo's way of building apps and the speed of C++.**

> **Still in development.** There is no released version yet, and nobody from outside has reviewed its security.
> Try it, build on it, but don't run a business on it yet.

![The home screen, with an icon for each app](docs/pictures/home.jpg)

## What it does

- **Apps:** Contacts, Sales, Purchase, Inventory, Projects, Help Desk, Studio and Website, installed and removed while the server runs.
- **Screens:** lists, forms, boards, calendars, timelines, charts and pivots, on a computer or a phone.
- **Live:** when someone saves a change, everyone else's open screens show it.
- **Teamwork:** comments, a change log, planned activities, files and email on the records themselves.
- **Companies and roles:** several companies in one database, with the server deciding what each person can see and change.
- **Logins:** two-factor codes and passkeys.

![A month of four projects on a timeline: arrows between tasks that wait for each other, and what is late pushing the rest back](docs/pictures/gantt.png)

## Studio and Website

Two apps you may install or leave out. With **Studio** you arrange a form by dragging, choose who sees a field, and publish or
bring back a version. With **Website** you build web pages the same way: sections, pieces, looks, forms, phone pages and
languages. This is their first version: new fields and buttons, lists and boards, documents and automations are still to come.

| Change a screen | Build a website |
| --- | --- |
| ![Studio: the field Salesperson is dragged onto a sales order, beside two fields that were renamed](docs/pictures/studio-screens.png) | ![The website editor: a page of a made-up bike shop, and the pieces and ready sections to add](docs/pictures/studio-website.png) |

## Try it

You need CMake 3.20+, Ninja, a C++20 compiler, Node.js, OpenSSL 3.2+ and a running PostgreSQL. Strata is developed and tested on
Windows; Linux support is new.

```
cd client && npm ci && npm run build && cd ..
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build

createdb --template=template0 --encoding=UTF8 --locale-provider=builtin --builtin-locale=C.UTF-8 strata_try
build/strata serve build/apps --apps-trust-folder --allow-unsafe-start -d strata_try --install project_demo --client client/dist
```

The options of `createdb` are for PostgreSQL 17 and later; for an older one see [below](#a-database-that-knows-accented-letters).
`--apps-trust-folder` and `--allow-unsafe-start` let it load whatever lies in your build folder. They are for the computer you build on; a real server
has [a list of what it may load](#what-a-server-may-load).

Open http://127.0.0.1:8700 and log in as `admin` with the code the server wrote on its console. You choose a password right away, and a few sample
projects are waiting for you.

If the build can't find PostgreSQL or OpenSSL, open "Build and test Strata" below. For a real server,
open "Run a server" below and see the [installers](installer/README.md).

## Write an app

An app is a folder. A model is a class, and its fields are members:

```cpp
struct FTask : TModel<FTask>
{
    STRATA_MODEL_CLASS(FTask)
	static constexpr auto _name = "todo.task";

	FChar    Name = Char("name").Required();
	FBoolean Done = Boolean("done");
};
```

Apps extend each other the way they do in Odoo, and one you built keeps working with later versions of Strata.
Open "Write an app" below to start.

## More

- [Installers](installer/README.md) and [the monitor](monitor/README.md) (alpha testing), which watches several servers at once
- [Trying it out](docs/TRYING.md): the newer features, click by click
- [What stays as it is](docs/STABILITY.md) from version to version, for whoever builds on Strata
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
data files), miniz 3.0.2 (the zip in a workbook, the packing in a PDF or PNG), libHaru 2.4.6 (PDF files), three writers
of ZXing-C++ 3.2.2 (barcodes) and the fonts Noto Sans and Noto Serif, which are built into the server.

Click a subject to open it.

<details>
<summary><b>Install a server</b></summary>

### Install a server

Installers for Windows and Debian/Ubuntu live in [installer/README.md](installer/README.md). `node tools/release.mjs` puts a release
together from a build. The installers ask before each step: optional PostgreSQL and Redis, copying the release into a program folder,
writing `strata.conf` with a sealed master password, and registering a service at boot; running them again offers an update. Both have a dry
run that changes nothing (`installer\install.ps1 -Check` and `installer/install.sh --check`). Neither has been run against a real
installation yet: [installer/TRY-IT.md](installer/TRY-IT.md) is how to try them on a virtual machine first.

</details>

<details>
<summary><b>Run a server: settings, updates, databases, logging in, the HTTP interface</b></summary>

### Remote calls

```
strata apps allow -c strata.conf                # once, and after every new version: what it may load
strata serve -c strata.conf --install sale      # one server for each database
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
  public; the key may read, write, list and delete in it and nothing else. Files already in the folder are read from there and brought over by each server that has such
  a folder, beginning within the hour. From then on the database says its files are in that bucket, and a server without it does not start. Each database has a name of
  its own in the bucket, so several can share one. What was brought over is deleted in `data_dir` once it is certain that the folder is this database's alone. Of a
  database that was in a bucket under a version of 2026-12-22 or before nothing says so: its files stay in `data_dir` for good, those deleted in Strata as well. The
  operator is told so once, when all files are in the bucket, and may then delete the folder by hand when no other server of Strata uses it.
- **Before you start a copy of the whole PostgreSQL server** (of its disk, or a standby that was made to lead) while the first one goes on, give the copy's Strata a
  `data_dir` of its own with a copy of the files, always. When the first one keeps its files in a bucket, give the copy a store of its own as well (`s3_endpoint`), with
  the files in a bucket of the same name: a database does not start with a bucket of another name. A copy that is given a bucket while the first one's files are in a
  folder it finds copies them from there, and deletes none there. The two look alike from inside. Strata tells them apart by a word it changes in the bucket or folder every
  hour, and lets the later one take a place of its own; to be certain which is which it deletes no file's bytes for three hours after PostgreSQL was started. Only a copy
  that runs for hours while every Strata server of the first is stopped can still pass for the first. A clone of a virtual machine made while it runs, with its memory, is
  the other case: for up to an hour neither knows of the other, and a file deleted in one is gone for both; from then on neither deletes any for three hours, and one of
  them takes a place of its own. Removing a database in the database manager leaves what a copy with the same `data_dir` has in the folder of that name, and says so. A
  copy the database manager makes needs none of this. While a copy still
  reads files in the first one's place, the first deletes none there. That ends once the copy has brought them all to its own, from two hours after its first start on, or
  when it was not started for 30 days: start a copy you mean to keep at least once a month until then.
- Several servers of one database need the same `secrets.key`: start one, then copy the file from its folder of secrets (`--secrets`,
  `secrets_dir`) to every other. A server that has another one says so in its log at each start, and in Settings, Notices.
- Several servers of one database tell each other at once, through a Redis they share, which records changed (so screens open on the
  others show it) and that a job was saved: `redis_url = rediss://cache.example.com:6380/0` (`redis://` only to this computer itself),
  with `redis_user` and `redis_password` when Redis asks for them and `redis_ca_file` for a certificate of your own. Redis is optional
  and never keeps the only copy of anything, and who may do what is never asked of it. Without it, or while it is away, a screen that
  stays open does not show what was changed at the other servers until it is loaded again; their jobs are found within seconds all the
  same, and a change of apps within half a minute. Once Redis is back, every open screen asks the database anew by itself. What
  the servers of one database say there is sealed, so that nobody else on that Redis is listened to.
- Several servers of one database keep a list of themselves in it, in the order they came. The first one is the **Dom** (Directs Other
  Machines): it alone plans the scheduled actions. Every other is a **Sub** (Serves Until Bumped). All of them answer people and carry out
  jobs. Each says every five seconds that it is there. One that is silent for fifteen is taken off the list, the next one moves up, and one
  that comes back joins at the end. Nothing is to be set up: a server that is alone is the Dom.
- Update all servers of one database together: stop them all, update, and start them again. One of an older build that starts beside newer
  ones sets the apps back to its own build, and one that knows nothing of the list plans the scheduled actions as well.
- When a server goes away while somebody presses Save, the form sends the save of a record again by itself for about half a minute, and
  another server of the database takes it. Every save and button of a form says which version of the record it is for: if the first try was
  done, the second is for an older version, does nothing (`409`, `"OutOfDate"`), and the form shows the record as it is now. Where it cannot
  tell whether the save was kept, it says so and keeps what was typed. A new record brings an id along, which makes one of it however often
  it is sent. Buttons and imports are never sent again by themselves. A program does the same with `"stamps"` of `read`, sent along beside `"ids"`; after `503`,
  `"busy"`, nothing was done, and after `500`, `"connection_lost"`, nobody knows.
- `db_read_hosts` (empty): other computers where PostgreSQL itself keeps the same database, a comma between them:
  `db_read_hosts = replica1.example.com, replica2.example.com`. What only reads, such as lists, searches and totals, is asked of one of them;
  everything else goes to `db_host`, and so does what only reads when none of them answers, or for ten seconds after the person asking saved
  something. Programs with an API key and AI agents are always answered by `db_host`, so that they read what they saved. Port, user, password, database and encryption are those of `db_host`. It may stay empty: then everything is asked of `db_host`.
- `mail_inside_addresses` (empty): the mail servers inside this computer or its network that the mail settings may name, a comma between
  them: `mail_inside_addresses = mail.inside.example, 10.0.0.5:2525, [fd00::25]`. A name or an address alone is open on mail's usual
  ports (25, 465, 587, 143, 993), with `:port` on that port only. It is read from the file alone: no option, no variable and nothing in the
  database allows an address inside. See [Email](#email).
- `mail_refused_addresses` (empty): addresses and networks that count as inside although this computer cannot see it, a comma between them:
  `mail_refused_addresses = 203.0.113.5, 198.51.100.0/24, 2001:db8:1::/48`. **A server behind a router that translates addresses, or in a Docker
  container, cannot know the public address it is reached at: name it here**, and with it other networks of yours. **Where your network has a translator
  from IPv6 to IPv4 (NAT64) with a prefix of its own, name that prefix too**: behind it stands every address inside, and only the well-known prefixes
  `64:ff9b::/96` and `64:ff9b:1::/48` are recognised by themselves. At most 64. From the file alone.
- `mail_connections` (True): False has the server connect to nothing people name: no mail goes out or is fetched, and nobody signs in at a provider,
  whatever the settings in the database say. For a public demo, where everybody is an administrator. From the file alone.
- `db_password`, `s3_secret_key` and `redis_password` cannot be typed as an option, where others on the computer could see it. Whoever can read the file can read the password.
- **PostgreSQL on another computer** is connected to encrypted, and only when its certificate is signed by whom `db_sslrootcert` names (a PEM file's whole path, or
  `system` for the authorities the computer trusts) and is for the name in `db_host`: `db_sslmode = verify-full`, unless said otherwise. A weaker mode is taken from
  `strata.conf` alone, never from the command line or a variable, and every start warns of it. On this computer (`localhost`, an address
  127.x.x.x written in full, `::1`, or a socket) nothing is asked; another way of writing it counts as another computer. `pg_dump`, `pg_restore` and programs of one's
  own that open a database through `Host::Open` connect the same way.
- `limit_time_real` (120 seconds, as in Odoo; 0 for none): a statement a request sends to PostgreSQL that takes longer is stopped and the
  request refused ("This took too long and was stopped"), so nobody holds the database with one request. What is long
  goes to the background jobs (imports, exports), which have a limit of their own:
- `limit_time_cpu_cron` (3600 seconds; 0 for none): how much of the processor's time one background job may use each time it runs. One that needs more is stopped and
  fails for good, and its problem names this setting: raise it for a very large import. The same number is the longest PostgreSQL may work on one statement of a job.
  A job is asked when it goes to the database or says how far it is: an app's code that does neither is not stopped.
- `limit_memory_mb`: how many MB of records one request, or one background job, may hold; what goes over it is stopped with an error. Unless said, half of the
  computer's memory (or the container's) is shared among as many as run at once, 512 MB at the least, and on a small computer never more than a quarter of what it
  has. The answer counts with the records while it is made; what of a long one is put by in a file (below) counts no more. Beside that the server counts
  what a request or a job really takes of the computer's memory, whatever for (lists an app makes, a spreadsheet, a PDF): that may be twice this number and
  16 MB, as records and answer may be this large each. An app on Windows counts there when it is built with this version's `strata_add_app`; an older one
  goes on as it did. `0` is no limit, and every start warns of it: one request for very many records could then end the server for everybody.
- `limit_memory_all_mb`: how many MB all requests and jobs of this server may hold together, with what is still on its way to its readers and all but the
  first 4 MB of what each takes for anything else. Half of the computer's
  memory (or the container's) unless said; servers of several databases (`dbfilter`) share it, each and the front door the same part, and are told a new one
  when a database comes or goes: together never more than this. With many databases that is little for each (below 64 MB the log warns): raise it then. While
  it is full a request is answered `503`, `"busy"`: try again in a moment. An answer that is ready when there is no room to send it is `507` instead: what it changed is kept, so it is not to be sent again. `0` is no limit.
- `files_most_mb` (0: no limit): how many MB the files of one database may have together, on records or not yet; a picture's small copy counts as 400 KB. Past
  it no file is added until others are deleted, and whoever tries is told so (507). Everything else goes on. A file counts with its whole size from when it is
  begun, and one person's files that no record has yet take a quarter of it at the most (429): no larger one can be added.
- `files_free_mb` (512; 0 for none): how many MB of the disk with `data_dir` files always leave free, for the other databases, the backups and PostgreSQL. Where
  there is less, no file is added. Files kept in a bucket take no room there: only `files_most_mb` limits them.
- `limit_time_request` (3600 seconds, an hour; 120 in a public demo; 0 for no limit): how long one whole request may last, all the calls of a batch together. It is asked at each
  statement and while the answer is written, so a statement under way still ends first, or at `limit_time_real`. Waiting for a turn (below) counts too.
  Background jobs, and installing or upgrading apps, are not held to it.
- `limit_time_batch` (600 seconds; 0 for none of its own): how long an all-or-nothing batch (`/api/rpc/atomic`) may last, all its calls together. Whoever wants to change
  a record it changed waits until it ends, so it is stopped in time, and nothing of it is kept. Imports, saves and other batches are not asked; `limit_time_request` holds for them all.
- `db_maxconn` (64, Odoo's name; 0 for no bound): how many requests of this server work with PostgreSQL at the same time. The others wait
  for their turn, in the order they came, a minute at the most, and are then answered 503 with nothing done, instead of PostgreSQL refusing
  connections to everybody. `max_connections` of PostgreSQL has to have room for this many of every server that shares it, and some more.
- Everybody has a share of the server, which nothing sets: of one person at most a quarter of `db_maxconn` requests are worked on at once
  (16 of 64), whatever logins, keys and agents they come from. Their other requests wait for these, a minute at the most, while everybody
  else is answered; then, or when 64 of theirs wait already, they are answered 503 with nothing done, and may come again. A search finds as
  many records as it asks for: a long answer is written a thousand records at a time, and what is longer than 4 MB is kept in a file in
  the folder for temporary files (`TMP`, or `TMPDIR` on Linux) until it is sent, which only the server can read and which is gone afterwards,
  also when the server is stopped. A gigabyte of that disk is always left free, and one person's long answers take a quarter of the rest at the
  most: where there is less, long answers are refused with 507, and what such a request changed is kept. Records with long texts end a part of an answer earlier, at 8 MB of text;
  an agent's tool, whose answer is held whole, answers no more than that and says to ask for fewer.
  A long answer (more than 64 KB, files too) counts as its person's until it is sent: 32 requests of one person may be under way or being sent at a
  time, and one more is answered 503 before anything is done, so it may always be sent again. A slow reader has all the time they need, as
  long as 120 KB go out in each minute. The web client's own files that are longer go the same way, by the network of whoever loads the
  page, who need not be logged in yet; one customer's IPv6 networks (a /48) have twice what one of them may have, together. What a login itself needs (`/api/session`) is counted apart, six at a time of one person.
- With `dbfilter`, one database has at most a quarter of what the front door does at once, so that however much is asked
  of it, the others are answered; each login, key or address has the same share there as a person has of a server, and at most half of what
  one database has. The last quarter of that is for whoever has nothing under way there yet.
- Large requests (more than 64 KB, as uploads are) are read eight at a time of one person; eight more wait, a minute at the most, before they
  get the same 503. A slow connection has all the time it needs, as long as 120 KB arrive in each minute; slower ones are ended with 408.
- Of small requests from people who are not logged in, the server waits for the bodies of 16 of one address at a time (32 of an IPv6 site) and 64 in all, the last 16 of them for addresses that have none; one more gets 503.
  On an encrypted port it waits for 256 handshakes and request heads of one address (an IPv6 site is one, a proxy in `proxy_from` is not counted) and closes a
  connection past that. Many addresses that do this together still take all its threads: keep them off with a firewall, or with a proxy in front.
- How much a statement may write to the disk while it sorts or groups is a setting only a superuser of PostgreSQL may give, so Strata cannot:
  `ALTER ROLE <the user of Strata> SET temp_file_limit = '20GB'`. Without it, only the time above bounds it; the files go when the statement ends.
- How many names and tables all work together may keep locked is `max_locks_per_transaction` of PostgreSQL (128, before version 19 it was 64) times its
  connections. An import or a transfer that makes stock of many thousands of new lots at once may need more: it is refused with "The database has no room for so
  much work at once", nothing of it is saved, and PostgreSQL's own words are in the server's log. Raise the setting, and start PostgreSQL again.
- `proxy_from` (nothing by itself): the addresses of the proxies or tunnels in front of this server, a comma between them
  (`proxy_from = 127.0.0.1` for one on this computer). Only a request that comes from one of them is believed about who sent it:
  `X-Forwarded-For` is read from its end, and the first address there that is not one of these proxies is the visitor's; what a
  visitor writes into that header themselves is never taken, and anything that is not an address leaves the proxy's own. Logins
  are then recorded, and slowed, by the visitor's address. Without it everybody behind the proxy is one address: the login
  history shows the proxy, and one stranger's wrong guesses keep everybody waiting; and what an app's public page allows one
  sender ([Pages of an app's own](#pages-of-an-apps-own)) is all that its visitors get together. With it no request counts as
  coming from this computer, and without it none that carries a forwarder's header (`X-Forwarded-For`, `Forwarded`, `Via` and the like).
  A tunnel that adds no such header is not told apart from this computer, so seeming to be here opens nothing by itself: the first
  login needs a code, and the database manager a key, that only this computer's console says.

#### What a server may load

An app's library is code: once loaded it can do all the server can. So lying in the apps folder is not enough. The server loads a library only when a list names
its file with the SHA-256 of its bytes:

```
strata apps allow -c strata.conf                          # shows what is new or changed in the apps folders, and writes the list once you type yes
strata apps allow -c strata.conf --library sale-1.4.so    # this file alone, without the question; the rest of the list stays
strata apps allow -c strata.conf --from strata.sha256     # the libraries a release's list of hashes has, and only with those bytes
```

- The list is `apps.allowed` beside strata.conf, or the file `apps_allowed` (or `STRATA_APPS_ALLOWED`) names. It is written as `sha256sum` writes one, so a release's own
  list of hashes serves too. It is read anew whenever a library is, so an app can be allowed while the server runs. The file read, compared and loaded is one and the
  same, and nothing of a library runs before. It has to be on a disk of the server's own computer.
- What a library needs besides is taken from beside the program and from the system, never from beside the library: link into an app what it brings along.
- **A server does not start where an ordinary account, its own or another, could change** the program and the libraries beside it, the apps folders, the list, strata.conf,
  the web client or the PostgreSQL programs that backups start, nor when it runs as root or an administrator. It says each thing that is wrong. Let those files
  belong to root (on Windows: to the administrators) and **run the server as a user of its own that may only read them**.
- `strata passwd`, `strata apps allow` and the other commands that work with the apps may be typed as root; they do nothing where an account other than the one that types them
  could change what they load.
- `allow_unsafe_start = True` (`--allow-unsafe-start`) starts it all the same, with a loud warning: for a computer that only you use. In a strata.conf that
  another account can change it does not count; typed it does.
- `apps_trust_folder = True` (`--apps-trust-folder`) loads whatever is in the apps folders, for the computer apps are built on. It needs `allow_unsafe_start` too, and does not go
  with a list.
- `apps_read_once = True` (`--apps-read-once`), for a server strangers use: list and folders are read when the server starts and only then. Without it a listed new version put
  beside a running server is found within half a minute.

#### Updating to a new version

Read [CHANGES.md](CHANGES.md) first: it says at its top what is different after the update.

1. Stop **every** server of the database, those on other computers too. An old and a new version on one database at the same time
   can give two records the same number.
2. Back up the database, the files in `data_dir` and the key that seals passwords (`--secrets`). A database a newer version has opened does not open
   with the old one any more: the backup is the way back.
3. Put the new libraries on [the list](#what-a-server-may-load): `strata apps allow -c strata.conf`. Then `strata apps check -c strata.conf`, with the new version, says what
   stands in the way of your own apps, and changes nothing about them.
4. Start **one** server and let it upgrade; start the others once it serves. One started meanwhile waits for its turn and finds the work done, also
   what `-i` or `--upgrade` asks for.

#### A public demo

`public_demo = True` is for a server whose administrator's login is given to strangers. Whatever leads out of its one database is then switched off on the server for
everybody, the administrator included, always with the same answer (403, `"PublicDemo"`):

- installing, upgrading, removing and listing apps, certificates, debug mode, API keys, agents and MCP, passwords, passkeys and two-factor login, uploads and imports, and
  every request under `/api` that is not named as open;
- changes to users, roles, access rights, settings, scheduled actions, screens, printers and mail servers, which can still be looked at;
- mail in and out and scheduled actions, as in a silent copy, and `mail_connections` whatever it says; the database manager; and nobody counts as being at the server's computer.

A request brings 1 MB at the most, writes 4 MB at the most (a text counts once for every record it is written to), and lasts `limit_time_request` seconds, all its
calls together. What visitors store takes `demo_disk_mb` (2048) at the most, the database and its files together; of it files made for them and,
beside it, long answers on their way to them a quarter each. Of the room for long answers one network has a quarter at the most, and all networks of
one customer (an IPv6 `/48`) a half. Past it records can still be read and deleted, and nothing new is written until the demo is put back to its beginning. The errors the server kept for whoever runs it (its
notices, why a job or a scheduled action failed) are shown to nobody, because they name folders and addresses of the computer.

The server does not start, and says which point it is, while one of these is left open: `apps_trust_folder` or `allow_unsafe_start`, typed or in the settings file, and
no list of the libraries it may load ([what a server may load](#what-a-server-may-load)); its own account, or another that is no administrator's, can change the program,
the apps, the list or the settings; the database manager (`list_db = False` with `dbfilter`), a PostgreSQL elsewhere without a checked certificate, a PostgreSQL user who is a superuser, may make roles or databases, reaches files or owns other
databases, no `proxy_from` on a server only this computer reaches, a database that reaches other servers or runs unsafe code
(subscriptions, an untrusted language and any function written in one, and every extension but those PostgreSQL itself brings that reach nothing outside:
`dblink`, `postgres_fdw`, `file_fdw`, `xml2` and whatever others made are refused by name), no limit on memory or time (`limit_memory_mb`, `limit_memory_all_mb`, `limit_time_real`,
`limit_time_request`, `limit_time_cpu_cron`), or an administrator without a password of their own.

What it does not ask, and you have to see to: run Strata under an account of its own, and give PostgreSQL a disk of its own with room beyond `demo_disk_mb`: PostgreSQL's own journal (WAL) is not counted. One visitor can fill the demo's
part of the disk and leave everybody a demo that can only be read, so put it back to its beginning every night. Every visitor has the same login, so each reads and changes what the others write; the share of the
server that one person has elsewhere is each visitor's here, by the address they come from. Never let a database that was
a public demo become a real one: letters strangers wrote may still wait in it to be sent.

#### A database that knows accented letters

A search that ignores capitals finds "CAFÉ" for "café" only where PostgreSQL knows that É is the capital of é. A database made on a server that was set up
without a language ("C") knows A to Z only, and finds less without a word. So make it with the letters of Unicode, whatever the server was set up with:

| PostgreSQL | |
| --- | --- |
| 17 and later | `createdb --template=template0 --encoding=UTF8 --locale-provider=builtin --builtin-locale=C.UTF-8 mydb` |
| 15 and 16 | `createdb --template=template0 --encoding=UTF8 --locale-provider=icu --icu-locale=und mydb` |
| 14 and before | `createdb --template=template0 --encoding=UTF8 --locale=en_US.UTF-8 mydb`, or another language the computer has |

The database manager does this by itself. Strata asks each database at the start, and of one that does not know them the log warns, and a notice
under Settings, Notices. It works as before, and nothing in it is wrong. To mend it, make a new database as above and bring a backup into it: with the
database manager, or with `pg_dump -Fc -f old.dump olddb` and `pg_restore --no-owner -d mydb old.dump` while no server of it runs, and name the new one in
strata.conf. It counts as a copy: what waited in the old one, letters and background jobs, is put aside there.

#### The database manager

With `dbfilter`, an address that opens no database shows the database manager (`/web#/databases`), which Odoo has too. It is there for whoever runs the server:

- `strata master-password` asks for its password and keeps it sealed in strata.conf (`admin_passwd`), whose owner, group and rights stay as they are; where the account that
  types it may not leave them so, nothing is changed. Without one it does nothing. The password is asked for again with every change; a wrong one makes the next guess wait longer.
- It answers this computer alone, at the address `strata serve` writes on its console and into `database-manager.txt` in `data_dir`: the key in it is another for
  each start and is gone from the address once the page shows, because a tunnel on this computer makes every stranger seem to be here. With `proxy_from` set nobody is taken for being here.
  `db_manager_everywhere = True` lets everybody reach it, with the master password. `list_db = False` switches it off: then nothing says it was ever there.
- **A copy can be silent**: it sends no mail, fetches none and starts no scheduled actions, and every screen says "Silent copy", until an administrator ends that
  in the Settings. Nobody can work in a database while its records are copied. The letters and background jobs that waited in the other database are
  not done here too: they are put aside, and "Try again" does one.
- **A backup** is one zip: the records as PostgreSQL's own `pg_dump` writes them, and the files. `pg_dump` and `pg_restore` have to be on the server's computer
  (`pg_path` names their folder, as a whole path; they are looked for nowhere else, and start without the server's passwords and keys around them). Files kept in an S3 store stay there: a backup with files is refused then.
- **Bringing a backup back needs a PostgreSQL user of its own**, since a backup is SQL that PostgreSQL carries out. It owns nothing and may do nothing but fill the
  new database; what it leaves there is looked through, and refused when it is anything Strata never makes, before Strata's own user touches it. Whoever runs
  PostgreSQL makes it once, in psql: `create role strata_restore login password '...'; grant strata_restore to strata; alter role strata_restore set
  temp_file_limit = '50GB'; alter role strata_restore set log_min_messages = 'fatal';` (what it may take of PostgreSQL's disk while it works, and that it writes
  nothing in PostgreSQL's own log; only a superuser can set either). Then `db_restore_user` and
  `db_restore_password` go into strata.conf (PostgreSQL 15 or later: 14 cannot keep that user in its place): with every restore, copy and new database the
  user is logged out and gets that password again, so nothing else should log in as it, nor another installation. Without one no backup is brought back.
  A user made without the last setting brings backups back too, but **what is in a backup can then fill PostgreSQL's own log, and its disk, without end**,
  which Strata cannot see: its log warns of it before each restore.
- A backup being brought back may take a hundred times its own size and a gigabyte, leaves a twentieth of the disk free, and is given up when nothing more
  of it arrives for two hours, or when it is not done within `limit_time_restore` (259200 seconds, three days; 0 for no limit): the page says so beside it. A backup of
  many hundred gigabytes may need more. Until it is over nobody changes another database here, nor on an installation that shares the PostgreSQL user, whose
  own page can only wait. **Stop** on the page ends that, a copy, a backup or a new database at once, whichever server does it; nothing of it is left.
  Nobody but Strata's own user may connect to a database that was brought back (`grant connect on database ...` lets others).
- The log says who did what, with the time and the address: entered, gave a wrong master password, asked for a copy, a backup, a restore or a removal and how it
  ended, was sent a backup, changed the master password.
- Installations that share a PostgreSQL user take turns, and see of each other's work only that it goes on; each fetches its own backups alone.
- Nor is one while Strata's own user (`db_user`) has more rights than it needs: `create role strata login createdb` is all. A superuser, one that may make roles or
  replicate, and one given any of PostgreSQL's own roles (`pg_...`) are refused.
- **Bring back only a backup you trust** all the same: its records, people and passwords among them, are those of whoever made it.
- What the manager keeps between requests is in a PostgreSQL database of its own, `strata manager <db_user>`, which it makes by itself. When `db_user` may not make
  databases (no `createdb`), the server's log says the statement that makes it.
- Several servers of the same databases need the same `admin_passwd` line. `strata master-password` changes it in one file and ends the passes everywhere; copy the line to
  the others and start them again. Until then they take the old password.
- A new database is made under a name no address opens and gets its own once it is whole. What was left half made is cleared away the next time.

| Request | Body | Answer |
| --- | --- | --- |
| `GET /api`, `/api/apps`, `/api/models` | | the server, its apps (administrators only), the models that are the user's |
| `POST /api/apps/<app>/what_goes` | `{}` | `{"records": [{"model", "description", "count"}]}`: what uninstalling it would delete (administrators only) |
| `POST /api/apps/<app>/kept` | `{}` | `{"kept": [{"model", "field", "description", "count"}]}`: what earlier versions of it left; `field` is `""` for a whole model (administrators only) |
| `POST /api/apps/<app>/delete_kept` | `{"model": "...", "field": "...", "confirm": "<field, or model>"}` | `{"apps": [...]}`: deletes it for good (administrators only) |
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
| `POST /api/sheets/read` | `{"data": "<base64>"}`, an Excel workbook or a CSV file. For holders of `base.group_allow_import`; one file is read at a time | `{"sheets", "sheet", "separator", "rows"}` |
| `POST /api/sheets/write` | `{"name", "rows": [[...]], "format"}`, ten million values at the most | `{"name", "data"}`, rows a client has, as a file |

An error is `{"error": {"message": "...", "name": "UserError"}}` with status 400 (the request is wrong), 404 (no such model or method), 422 (a model refused) or 409 (the changes
could not be saved). `name` is there when a model refused: `FUserError`, `FValidationError`, `FMissingError` (404), `FAccessError` (403), as Odoo names them.

- A record named twice in `"ids"` is answered once, where it first stood.
- Searches return at most 100 records unless `limit` says otherwise (`0`: all of them); `"more"` says whether there are more, and `offset` fetches them.
  Paging in id order by adding `["id", ">", <last id>]` stays fast however deep the page is.
- A domain is written as in Odoo, with `"|"`, `"&"` and `"!"` before what they apply to: `["|", ["amount", "<", 15], ["amount", ">", 25]]`.
- A many2one is read as `{"id": 3, "name": "Ada"}` and written as an id. A list of records is read as ids and written as a list (replace), `{"add": [...]}` or `{"remove": [...]}`. Taking out (by name, by a command, or by emptying the list) reaches only records the user may see: a link to any other stays, and the answer is the one for an id that was never there.
- Methods whose name starts with `_` cannot be called from outside.
- A request body is 32 MB at most and nested 64 deep at most; over 64 KB is read only from somebody logged in.
- One request names at most 1,000,000 record ids in a list, or values of another kind in an `in` list, 5,000 search conditions (an `in` list is one,
  the `|` between two counts), 50,000 commands (`[4, id]` and the like, those on the lines of a list too, each counted for every record written or
  copied, for which a list of ids is one as well) and 1,000,000 links given to several records at once, 32 fields to order by, and in a `read_group` 32 to
  group by, of them two lists of links and none twice, and 64 totals. In a JSON-RPC batch each call is counted by itself; on `/api/rpc/atomic` the
  commands of the whole batch count together. What an import makes of its rows is not counted. More is refused before any of it is read. There is no most to the records a search or the groups a `read_group` finds.

#### JSON-RPC 2.0, with batches

```
POST /api/rpc
[{"jsonrpc": "2.0", "id": 1, "method": "res.partner.create", "params": {"values": {"name": "Ada"}}},
 {"jsonrpc": "2.0", "id": 2, "method": "sale.order.confirm", "params": {"ids": [7]}}]
```

`method` is `<model>.<action>` (search, count, read, create, write, unlink, or a method of the model) and `params` the body the plain route takes; `info`, `apps`, `models` and `model` describe the
server. The calls run in the order given, each its own transaction; on `/api/rpc/atomic` the whole batch is one,
and lasts `limit_time_batch` seconds at the most (600).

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
| `GET /password/forgot`; `POST /password/forgot` `{"login"}` | without being logged in: whether links to choose a password go out by mail (`offered`); has one sent to the user's own address. The answer is the same whoever it is, or nobody; at most one letter in ten minutes, and none to a user without a password who was not invited to choose one |
| `POST /password/choose` `{"key", "new"}` | without being logged in: the new password of whom the link was sent to. A link works once, for a day |
| `POST /password/link` `{"id", "password"}` | for managers: sends user `id` a link, or gives its key to pass on when no mail can go out |
| `POST /passkeys` `{"name", "client_data", "authenticator_data", "public_key"}` | keeps the one it made |
| `POST /passkeys/remove` `{"id", "password"}`; `/passkeys/of` `{"id"}` | takes one away (anyone's for managers); for managers: those of user `id` |
| `POST /passkeys/question`; `/passkeys/login` `{"id", "client_data", "authenticator_data", "signature"}` | without being logged in: `challenge` and `host`; logs in with the answer (bytes as URL-safe base64) |
| `GET /logins`; `POST /logins/end` `{"id"}` or `{"others": true}`; `/logins/of` `{"id"}` | where the user is logged in, and browsers still trusted; ends a login or a trust (anyone's for managers; not with an API key); for managers: those of user `id` |
| `GET /agents`; `POST /agents` `{"name", "password", "apps": [{"app", "look", "change", "delete"}], "expiration"?}` | the user's AI agents and the apps there are to tick; makes one and shows its key once (at most 20 run) |
| `POST /agents/change` `{"id", "password", "apps"}`; `/agents/stop` `{"id"}` | other ticks, from its next step on; stops one for good (anyone's for managers) |
| `POST /agents/did` `{"id", "before"?}`; `/agents/of` `{"id"}` | what one's own agent did, 200 at a time; for managers: the agents of user `id` |

**Sessions.** The cookie (`session_id`) is hidden from scripts (`HttpOnly`) and never sent for another site's page (`SameSite=Strict`). Over HTTPS it is called `__Host-session_id`, which no other host of the same domain can set. The database keeps only its SHA-256. A
session ends after the days without use that Settings, or the person's roles, say (7 at first), at logout, when its user is archived, and when their password changes.

**The first login** is `admin` with the code `strata serve` writes on its console when it starts. The password a new database is made with (`admin`) opens nothing, from
nowhere (`"first_password"`): a request that seems to come from this computer may be a stranger's, passed on by a tunnel or proxy. Until a password is chosen the session
reaches nothing else (403, `"password_change_required"`) and each start makes another code. Each server of a database has a code of its own, so with several behind a balancer the code
works at one of them only. There, without a console, and behind the front door of many databases (whose servers print no code, only that a password is missing), set the
password before anybody is let in, before or after the first start: `strata passwd admin -c strata.conf` (`-d <name>` says which database). A database the database manager
makes begins with the login and password typed there. The code is in no answer, notice or report of the server; whoever may read its console, or the log a service writes that
to, can use it until a password is chosen. A password has 8
characters or more and is not the login, `admin`, or the one before. An administrator who is locked out gets a new one from the console:
`strata passwd <login> -c strata.conf`.

**Two-factor login** is switched on in "My account" with any authenticator app (`otpauth://`, RFC 6238). The password alone is then answered 401 `"code_required"`, and the login is sent
again with `"code"`. Each of ten written codes works once. `"trust": true` asks this browser no code for 90 days; logging out does not end that, ending the login does.
After five wrong codes the next waits a minute, then longer, up to an hour (429, `"code_locked"`); a browser the user logged in from before has five of its own first. A lost phone: a written code, a manager, or `strata passwd ... --two-factor-off`.
The settings can require it of nobody, administrators or everyone (403, `"two_factor_required"`). API keys need no code. The phone's secret can be read by who can read the database.

**Passkeys** (WebAuthn) stand beside the password, ask for no code and pass where two-factor login is required. One works only on the server name it was made for. Browsers offer
them on `http://localhost`, or over an encrypted connection whose certificate they trust, reached by a name, on the server's own port. **A new password does not take passkeys,
API keys or AI agents away**: whoever resets one because somebody else had it looks through all three on the user's page.

**Wrong passwords** slow the next attempt on that login: 1 second, then 2, 4, 8, 16, and 30 from there on. The right one is never refused, only answered after the wait. A browser that logged in as
the user before has a count of its own. At most 4 attempts wait at once for known browsers and 4 for all others; one more is answered 503 with `Retry-After: 1`. A count is
forgotten after 15 minutes. Wrong passwords count for the address they come from as well, whatever logins they were for: after 10 the next attempt from there waits, up to 30 seconds,
and one is worked off every 30 seconds. An IPv6 site (/48) has 8 times as many beside those of each of its networks (/64). Browsers a user logged in from before are not delayed by this; people at
new ones wait for the wrong passwords of everybody behind the same address. They are counted in the database, for all its servers together.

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
never shown or sent out again, and is shown at once by the server it was given to, and by the other servers of the database within
the hour. It is shown to who asks for a name it is made for, there before `--certificate` and Strata's own; under every other name
the server goes on showing the one it was started with, so that an administrator cannot shut out whoever runs the server.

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
folder of its files (`data_dir`). The next start shows it to whoever runs the server as a notice, and keeps the ten newest reports.
A server that was ended at once (from outside, by a power cut, or by the system because its memory was broken) can write nothing: the
next start says that this happened and when that server had begun. With `dbfilter` the front door says in its log what it finds.
This is the only trace beside the program's exit code: neither Linux nor Windows is let to keep a copy of the memory, as it holds
secrets, so the Application log of Windows has no entry of it. To have the reports sent to Sentry, Sentry's own servers or one of
your own that speaks its protocol:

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

A monitor hub beside Strata (in alpha testing), which shows how every server is doing at once, is in `monitor/README.md`; a server reports to it with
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
| A link that must stay inside the company | `.CheckCompany()`: the linked record must be shared with every company of this record, or with all; otherwise the save is refused. A company is its own; on a model with no `company_id` or `company_ids` the mark does nothing |
| Which companies a session works in | `POST /api/session/companies {"ids": [3, 1]}`; until then the user's own company |
| For one request, and for an API key | `"context": {"allowed_company_ids": [3, 1]}`; a key without it works in all of its user's companies |
| In C++ | `Core::WorkIn(Env, Ids)`, `Core::WorkingIn(Env)`; `Env().Company()` is the current one |

Whoever manages users gives and takes companies, from the user (**Works in**, `company_ids`) or the company (**Users**, `user_ids`). It holds at
once, for open sessions too. A user's own company (**Starts in**, `company_id`) must be one of theirs.

#### Users and roles

`res.users` (a user is a contact), `res.groups` (a role), `ir.model.access`, `ir.rule`, `res.users.apikeys` and `res.users.session` have Odoo 19's
tables. User 1 (`__system__`) is the system itself and never logs in. `base.user_admin` starts with the password `admin`, which opens nothing ([the first login](#logging-in)). Base ships the roles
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
| `<page groups="...">`, `<field groups="...">`, `<menuitem groups="...">` | the same attribute; on a part of a view also `and_groups`, more lists that each have to be passed |

- `Sudo()` gives the same records with rights and rules not checked; what is reached from them carries it, and nothing carries into the
  next request. `create_uid` and `write_uid` always name the real user.
- A rule is `.Global()` for everyone, `.Perms(...)` for some operations, `.OnFor({...})` or `.ForbidFor({...})` for roles. It becomes a row
  `<app>.<key>`, goes with the app, and comes from C++ only: a data file that makes an `ir.rule` fails the install.
  One that was another app's, or had another key, says so with `.Formerly("other.key")` (since 19): it stays the same rule for every role that has it.
  A rule that no code declares any more matches nothing, so that nobody who has it sees a record; the server's log names it.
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
| a screen of an app's own (`ir.client.screen`), and an action that opens it | whoever holds none of its roles |
| a menu entry, a window action | whoever holds none of its `groups=`, or may not read what it opens; a menu with nothing under it |
| a field with `.Groups(...)`, a part of a screen with `groups=` or `and_groups=` | whoever's roles do not pass the list |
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

`web_icon="sale,static/icon.svg"` is the picture of a menu at the top; `web_icon="sale,static/icon.svg,#1d7a5f"` puts that colour (`#` and six hex digits) wherever the
drawing says `currentColor`.

**An app that lets people arrange menus and windows** does not write to rows another app ships, which are written anew at each update. It overrides two methods that answer
with JSON text, 1 MB at the most, `{}` as shipped:

- `_menu_looks` of `ir.ui.menu`, asked once for all menus, by the menu's id: `{"12": {"name": "Shop", "parent": 7, "sequence": 3, "hidden": true, "groups": [4], "color": "#1d7a5f",
  "picture": 31}}`. `parent` 0 is the top; a place in a circle or below ten levels is left out. `picture` is an `ir.attachment` that belongs to the menu: PNG, JPEG or WebP, 64 KB,
  and 1 MB together; after that the shipped pictures are sent.
- `_window_looks` of `ir.actions.act_window`, asked for one window: `{"added": [{"kind": "pivot", "view": 12}], "removed": ["kanban"], "first": "pivot", "filters_on": ["mine"], "filters_off": []}`.
  The form and the search always stay, and the form comes first only where it did or `first` names it. A kind the model has no view of is left out. Its model, domain, roles and target cannot be said.

It can only take away: the roles an entry and those above it were shipped with are asked first, wherever it is moved to, and `groups` and those it stands under now beside them. A folder
that somebody was not shown because nothing in it is for them is shown, by its name and picture, once something of theirs is moved into it: give it `groups` where its name is to stay unseen. What is
not written as it has to be is left out by itself, so that nobody is locked out; but an entry whose `hidden` or `groups` cannot be read is sent to nobody.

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

A change of something that may not be there, because the app that brings it need not be installed, is written `optional="1"`: `<field name="weight" position="after"
optional="1">`. It is left out, whole, while its place or a field or method it writes of is missing; any other fault in it is refused as ever. The operator is told of what
is left out (the start screen's notices), once, and no more when it fits again.

**A layer** (`<field name="layer" eval="True"/>` on a view with `inherit_id`) is for changes people made themselves, which an upgrade of an app may outlive. Layers come
after what every app changes, by their `priority`, and what no longer fits is left out change by change, whatever is wrong with it: no layer ever keeps a screen from
opening. It may only take away from people: it cannot change `groups`; its `and_groups` is asked beside every other list; and what it moves or puts in the place of a part stays
for the same roles. It moves elements and no text, and none out of a `<field>` or `<label>`, nor does it change which field one is for: for whom that is, the field says and
not the view. All changes to a view have one bound on their work; once layers have spent it, the rest of them is left out.

**A screen's XML is changed on the screen itself** by whoever holds the Settings role: debug mode, the bug menu, "Change this view" or "Change the search", on every kind
of view. What is written are changes as an app's own view with `inherit_id` holds them (`<xpath>`, or the element with a `position`), kept as one view more for the screen: the
apps' own XML is never written to, their updates go on arriving, and "Take all back" deletes that view. The editor stands beside the screen, which is drawn with the changes for who
writes them alone until they are saved; then everybody's open screens follow ("Live screens"). Its pages show the whole screen with which app wrote each part,
what differs from what the apps ship, and who changed what before (`ir.ui.view.change`), each text to put back. A change is a layer as above, applied after all others.

- The server decides: `POST /api/debug/view`, `/view/try` and `/view/save` are for `base.group_system` alone. That debug mode is on is the client's own word and counts for nothing.
- What is wrong is told at its line, and nothing of it is kept. No script, handler, style or address is taken. A field whoever writes may not see is told of as one that does not exist.
- The way back from a screen that such a change spoiled: `?changes=0` in the address (as `?debug=1`) shows this tab the screens as the apps ship them, for that role; `strata views -c strata.conf`
  lists the changed screens and `--take-back <number>` or `--take-back all` takes their changes back.

Inside the `<field>` of a link only a view of the linked model (`list`, `form`, `kanban`, ...) is drawn; anything else there is not sent to a client.

`and_groups="sale.group_sale_manager;base.group_system"` on a part of a view holds more lists of roles, parted by `;`. Whoever is shown the part passes `groups` and each of
them; a list in `and_groups` with `!` before a role no installed app has hides the part from everybody. Neither is ever sent to a client. An app that edits views asks `Base::WholeView(Env[Model].Sudo(), ViewId, Type)` for one with the roles written on its parts, and
`left_out`, a JSON list of what is left out (`view`, `name`, `change`, `at`, `why`); it is given under `Sudo()` alone.

A view is checked when it is saved, for a data file at install: well-formed, every change finds its place, every `<field>` is a field of the model. A
model nobody wrote a view for gets a plain list, form and search. A button (or a board card's `<a>`) with `type="object"` names a method the model has, not
starting with `_` and taking no arguments; in a field's sub-view it is the linked model's. In a form, `<label for="x">` names a field that is in the form, and
a label with neither `for` nor `string` is refused.

| For a client | |
| --- | --- |
| `GET /api/screens` | the screens apps bring themselves that are there for you (`ir.client.screen`): tag, name, module, icon and where its button is |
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
  A Gantt chart moves what waits for a bar along with it, each keeping its gap. With `done_field` (a yes or no, date or moment that has a value once a record is done) or `progress` it shows
  what is late and what that pushes back, and saves the new dates only when somebody says so. Give a large table a `done_field` that is stored or has a `Search` method: `progress` is known only
  once a record is read, so finished ones are read too, and more than 1,000 are too many to work it out. `whole_field` is the link to what a record is part of (a project), whose end it draws.
  `first_date_start` and `first_date_stop` are two read-only fields, kept by the app's own code (`.Aside()`, so that filling them is no change of the record), with the dates planned first: a thin bar under the one of now.
- **`<kanban>`**: a card is written in `<card>` and its menu in `<menu>` (no QWeb: no layout holds code), with `default_group_by`, `highlight_color`, `quick_create`, `<progressbar>`.
  `GroupExpand("<method>")` on a many2one gives the groups to show although they are empty (`read_group` with `"expand": true`; with a `"limit"` the answer
  says `"more": true` where there are more groups, and none of the empty ones).
  Two widgets draw a number there, and in lists and forms: `widget="percentpie"` a share of 0 to 100 as a ring, `widget="dashboard_graph"` a few small bars out of an `FJson` field that holds
  `[{"label": "Today", "value": 3}, {"label": "Late", "value": 2, "tone": "danger"}]` (at most 31; the tones are those of the tiles). The server works the numbers out, as the person asking.
- **`<activity>`**: what is planned as a table: `<activity><field name="project_id"/></activity>`, and `activity` in the action's `view_mode`.
- `create="0"`, `edit="0"`, `delete="0"`, `duplicate="0"` on a `<list>` or `<form>` take buttons away; they never give a right. A `<kanban can_open="0">` has cards that open nothing.
- **What a list says of itself**: `default_order="date desc, name"` and `default_group_by="stage_id, date:month"` hold until somebody chooses otherwise. On a column `sum="Total"` or `avg="On average"` puts a
  total of that name under it, also under the lines of a form, and `width="120"` its width in pixels.
- **`options` of a field**: `{'no_open': True}` takes the arrow of a link away, `{'search_threshold': 3}` searches only once three letters are typed, and `{'placeholder_field': 'code'}` shows what the record says in
  another field in grey while this one is empty. Whoever may not see that field is not told of it. `no_create`, `no_quick_create` and `no_create_edit` are taken and ask for what is so already.
- In a Gantt chart `precision="{'day': 'hour:half', 'week': 'day'}"` says by what steps a bar is dragged.
- What a view writes wrong in any of these is refused when it is saved, and so when its app is installed or upgraded. A view kept from before shows as it did.
- A button with `type="action"` and `name="%(app.action)d"` opens another screen, with the record's `active_id` in its conditions and defaults.
- **Smart buttons come by themselves**: a form has one for every other model with a stored link (`Many2one`, `Many2many`) to its own that a window action opens and whose records are not lines of yet another (a required link that is deleted with it), with how many of its records the reader may
  read. They stand in the top row beside the record's name; what a view writes into its `<div name="button_box" class="oe_button_box">` is drawn there too, and nothing of it in the sheet. No form needs
  code for them, and a view may say more:
  - name and place one: `<button type="linked" name="project.task.project_id" string="Tasks" icon="tasks"/>`, the other model and its link. Those a view names come first, in its order; `groups` and
    `invisible` hold as on any button. `icon`: calendar, chart, clock, cube, file, link, list, money, moves, pencil, people, plus, return, tasks, ticket, trash, truck; without one, the picture of the app that lists the records.
  - open them with an action made for one record: `action="%(app.action)d"`. Its `domain` has to find what is counted. Without one the action for all of the model's records opens, narrowed to these.
  - print: `<button type="print" name="%(app.document)d" string="Print"/>`, the record itself or, with `records="line_ids"`, the records it lists there. In a window it closes the window.
  - send the record's document by email: `<button type="email" name="%(app.text)d" document="%(app.document)d" string="Send by Email"/>` in a form with a `<chatter/>`. The customer, the ready-made text
    (`mail.template`) and the PDF are put into the chatter for the writer to read and send. Once such a letter goes out the model's `_document_sent` is called, and `_document_taken_back` when it is taken back.
  - hide one: `invisible="1"`. Replace one: any other button or list of that model's records in the form takes its place. `<form smart_buttons="0">` has only those it names.
  - Where the form's model is a tree (`parent_id`), the records of those below count too: a company's orders are also those of its people. An action of its own then asks with `child_of`.
  - A count goes to 1,000 and is "1,000+" beyond. All of a form's come with one request (`linked_counts`), and follow what others save.
- **`<field name="sequence" widget="handle"/>` in a list is a grip**, as in Odoo: rows are dragged by it, or moved with the arrow keys, and the number follows. The lines of a form are
  saved with their record; a list of its own keeps the order at once, and has grips only while it is sorted by that number. The number itself is never shown.
- **A button shows the fields inside it**, never typed in: `<button type="action" name="%(app.action)d"><field name="qty_available" widget="statinfo"/></button>` in the button box is a smart button with a number the
  model works out itself. A field the user may not see is not there and not asked for; give the button the `groups` of the field, so that no empty button stays.
- **A method answers with what to open next**: one declared to give `FVals` returns `Env().Vals({{"type", "ir.actions.act_window"}, {"res_model", "sale.order"}, {"view_mode", "form"},
  {"target", "new"}, {"default_partner_id", FValue::Ref(Id())}})`, and the button that called it opens that; nothing (`Env().Vals({})`) reads the screen again. `"view_mode": "form"` opens a form at once: a new
  record with the `default_...` values, or the one `res_id` names; `res_ids` says which records a list shows; `"id"` in place of `res_model` starts from a kept window action, whose `name`, `view_id`,
  `view_mode` and `target` the answer may replace. `ir.actions.act_url` (`url`, `target`) goes to an address, `ir.actions.act_window_close` only closes. A key it does not have, a model that is not there or an unsafe
  address is a fault of the app: it is written to the server's log and what the method did is taken back. What opens a model the user may not read is nothing for them.
- **A window over the screen** is what `"target": "new"` opens, from a method's answer or a kept action's button: the model's form, whose buttons stand at the foot where the view has a
  `<footer>` (`<footer><button name="give_back" type="object" string="Return"/><button string="Discard" special="cancel"/></footer>`; without one, Save and Discard). A button saves what was
  filled in and calls its method; then the window closes and the screen below is read again, or what the method answered takes its place. `special="save"` saves and closes, `special="cancel"` only closes.
- **Lines in a form** (`<field name="line_ids" context="{'default_location_id': location_id}"><list editable="bottom">...`): a new line starts with the model's defaults and what `context` says of
  the record, and the line's onchange methods answer what is typed before anything is saved, as in the record's own form. They see the record once it is saved; what a line needs of one that is not, the
  `context` gives it. What an onchange method sets shows when the field is in the list, also with `column_invisible="1"`. Conditions in the list name the record's values as `parent`:
  `column_invisible="parent.state == 'draft'"`, `readonly="parent.state == 'done'"`. Buttons in the list's `<header>` are for the lines ticked: the line model's method, called on them once what was typed is saved.
- **What a link offers** is what the `domain` of its `<field>` finds, or the model's own `.Domain(...)` where the view has none. `and_domain="[('active', '=', True)]"` narrows that and takes the
  place of neither: both hold. It has plain values alone, its fields are those of the linked records, and whoever may not see one of them gets the link without it. Neither protects anything: what somebody
  may link to is for access rights and record rules.
- In a search view, filters next to each other are alternatives; a `<separator/>` starts a set that must hold as well. `<filter name="when" string="Order Date" date="date_order"/>` offers the
  months, quarters and years of a day or moment (`start_month="-2" end_month="0" start_year="-2" end_year="0"`, counted from now, and `default_period="month"`, are what is used without
  a word); a `<field>` is looked for by itself, by `operator`, or by `filter_domain="['|', ('name', 'ilike', self), ('ref', '=', self)]"`. In an action's `context`, `search_default_<name>` starts
  with a filter, a grouping (by the order of their numbers) or a field's value. What a search view does not say comes by itself: the list's columns are searched and grouped by, its dates filtered by.
- `precision="minute"` (second, minute, hour, day) or `options="{'show_seconds': False}"` says how exact a time is shown; `widget="float_time"` shows and takes hours as 7:30.
- **Days and moments** take more `options`: `min_date` and `max_date` (`'today'` or `'2026-12-31'`) say which days can be chosen, `min_precision` (`'days'`, `'months'`, `'years'`) how exactly one is,
  `rounding` the minutes a time is chosen by, and `warn_future` marks a day still to come. `max_precision` is taken as Odoo writes it and changes nothing here: `'decades'`, its default there, asks for no more than `'years'` does.
  `widget="daterange"` with `end_date_field` or `start_date_field` shows both ends of a stretch of time on one line, each a field of the same type; the end may not be before the start.
- **More ways to draw a field**: `url`, `email` and `phone` open what they say, `CopyClipboardChar` and `CopyClipboardText` have a button that copies, `boolean_toggle` is a switch, `percentage` shows 0.5 as 50 %,
  `progressbar` a bar that is full at 100, at `max_value`, or at the number in the field that names; `selection_badge` and `radio` show all choices, also of a link to few records, `many2many_checkboxes` a box for
  each, and `size` (`[0, 90]`) says how large a picture is. `<widget name="web_ribbon" title="Archived" bg_color="text-bg-danger"/>` hangs a word over the corner of a form.
- **A condition of a view knows `uid`, `today` and `now`** besides the record's fields: who is signed in, the day and the moment on their clock. Beside a day or a moment a text such as `'today +7d'` or `'now -2H'` is the
  one it names, also in the `domain` of a link. An amount of money shows the sign and the decimals of its currency, and a total too where all of it is in one.
- In `options` `true` and `false` count as well as `True` and `False`; a `domain` and a `context` take only the second.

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
| read messages and activities, comment, follow | whoever may open the record |
| read and write notes, and know that there are any | whoever may open the record and is an Internal User (`base.group_user`) |
| plan, change, tick off an activity | whoever may change the record |
| change or delete a comment or a note | the one who wrote it |
| be named with `@`, be given an activity | whoever may open the record; nobody else is offered |
| see the old and new value of a field kept for some roles | those roles |

Messages are written only by the methods `message_post(body, "comment" or "note", [user ids])`, `message_update`, `message_delete`, `message_subscribe` and
`message_unsubscribe`. A comment goes to the followers' inboxes, a note only to the people it names; who asks for it is told by email instead
([Email](#email)). Notes stand below the messages in a place of their own, and no text for an email can name a record's messages (`message_ids`). `tracking_disable` in the context, from code only, keeps all of it silent.

For other apps with the same need:

| | |
|---|---|
| `One2many("message_ids", "mail.message", "res_id").OwnTable()` | on an abstract model: each model that takes it gets a line model of its own, `<model>.<last word>`, whose rights are those of the record it belongs to |
| `static constexpr FInsidersOnly _insiders_only{"kind=note"};` (since 19) | on a model whose rights are those of its record: records with that choice in that selection field are there for Internal Users alone |
| `_by_code = true` | the model is written by its methods under sudo alone, whatever the access rights say |
| `Relation("%_follower_rel", ...)` | `%` is the model's own table, so that each has its own relation table |
| `.Tracking()`, `.Assigns()`, `FieldsWith("tracking")` | marks on fields, and the fields with a mark that the user may see |
| `Records.AllowedFor(uid, EPerm::Read)` | those of the records another user may read |

### The web client

`client/` is a Vue 3 application that draws the installed apps from the menu, the window actions and the views the server sends. An app needs no
JavaScript; one that brings [a screen of its own](#a-screen-of-your-own) may have some.

```
cd client && npm ci && npm run build && cd ..
createdb --template=template0 --encoding=UTF8 --locale-provider=builtin --builtin-locale=C.UTF-8 mydb
build/strata serve build/apps --apps-trust-folder --allow-unsafe-start -d mydb --install sale --client client/dist
```

A PostgreSQL database is required ([strata.conf](#the-settings-file-strataconf) says how to reach it): every save is in it before it is answered, and without one the
server does not start. `--apps-trust-folder` and `--allow-unsafe-start` are for the computer you build on; a server others reach has
[a list of what it may load](#what-a-server-may-load), and does not start where an ordinary account could change its code.

Then open `http://127.0.0.1:8700/` and log in: the first time as `admin` with the code the server wrote on its console, which the next screen has you replace by a password. While working on the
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

#### A screen of your own

An app may bring a screen the client has nothing like: an editor, a map. Its files give it, and only they can:

```xml
<record id="screen_map" model="ir.client.screen">
    <field name="name">Map</field>
    <field name="tag">delivery.map</field>
    <field name="module">/delivery/map.js</field>
    <field name="icon">delivery,static/map.svg</field>
    <field name="bar">always</field>
    <field name="group_ids" eval="[(6, 0, [ref('delivery.group_driver')])]"/>
</record>
```

`bar` puts a button in the bar: `always`, or `view`, while records are shown; left empty it has none. The screen is at `#/s/<tag>`, and an `ir.actions.client` with that tag
opens it, from a menu too. `module` is a JavaScript module at a plain address that a route of an installed app answers (`App.Route`); one at another address, or on another
server, is never offered. Whoever holds none of the roles is not told that there is one. That hides a button and protects nothing: what the screen asks for is allowed or refused by
the server, as from anyone.

The module exports one function, which draws into the element it is given and gives back what ends it:

```js
export function mount(element, screen) {
  element.textContent = screen.seen ? screen.seen.model : 'nothing was open'
  return () => { element.textContent = '' }
}
```

| `screen` | |
| --- | --- |
| `tag`, `params` | which screen it is, and what the action that opened it gives |
| `seen` | what was on screen before: `model`, `viewType`, `viewId`, `actionId`, `recordId`; or null |
| `from` | the place in the client it was opened from, `#/...` |
| `lang`, `theme` | the language and `dark` or `light` |
| `unsaved(dirty, save)` | two functions: while the first gives true, whoever leaves is asked whether to save |
| `leave(changed)` | back to where it was opened; with true, every view and menu is asked for anew |

**With the client's own parts.** `client/src/parts.js` gives every component the client draws with: `import { parts, useParts } from '@client/parts.js'`, then
`useParts(app)` before `app.mount(element)`: `<form-view>` and the others are there by name, and in `parts` for a drawing function. What the app registers itself (`app.component`)
is found in the app's own templates; the client's parts draw the client's. An editor of screens puts parts of its own in the place of `FormNode`, `KanbanNode` and `ChatterPanel`
everywhere: `handOverParts(app, { FormNode: Mine })` of `@client/shared/own-parts.js`. `@client/` is `client/src/`: the app's own build says so, and gives colours by the client's CSS variables alone. Tests of such an
editor are `tests/apps/*.test.mjs`, run by `node tools/check.mjs` with that name and the client's packages at hand; one alone runs with
`node --import ./client/tests/client-loader.mjs --test tests/apps/<name>.test.mjs`.

#### Live screens

What somebody else saves shows by itself on every open screen, within a few seconds. Nothing in a model, an app or a view says so. The answer to a
question comes with a sealed note of what it was made from; the client sends the notes of all that is on screen every 1 to 4 seconds (`POST /api/live`), and only
what changed is asked again, with that person's rights.

- A changed row changes in place and lights up. New rows wait behind "3 new" while the screen is being used. A form does not change by itself: it says who
  saved the record and offers the new version, and shows who else has it open. What a person changed themselves is never offered to them: the server
  says with an answer whether they had a hand in it (`mine`), and it simply shows.
- A view asks with `live.ask` (from `useSearch`, or `useLive` in `client/src/server/live.js`) and says before its first question, with `follow`, how it is read again when
  others save: without that the question is refused. A question asked once says why in a comment `// asked once: ...`; a test refuses any other.
- Saving waits for none of it. With 5,000 open screens and ten saves a second a change showed after 1.8 s (half) to 3.9 s (95 of 100); measure with
  `node tools/journeys/crowd.mjs <build folder> --db "postgres:..."`.
- The switch is "Live Screens" in the settings. What a window asks by itself is sent with `Asked-By-Itself: 1` and does not keep a login alive.
- A screen whose XML was changed in the browser is drawn anew, once nothing typed in it would be lost by that.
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
  (or where `--secrets` says), not in the database. So is what a phone makes its two-factor codes from. **A backup needs both**: without the
  file the passwords are typed again, and people log in with a backup code, or `strata passwd <login> --two-factor-off` and set it up anew.
- A letter is shown as its words only: no pictures are fetched and nothing in it runs.
- A letter over 50 MB stays in the mailbox. More than 20 letters in two hours from one address go to the emails to sort. So does,
  over all addresses nobody here knows together, what comes after 100 letters or `mail.tray_megabytes` in two hours. Known is who is a contact or
  a user, or whom somebody here has written to. As nobody checks who really sent a letter, all letters that go on records by themselves are held
  to 2000 in two hours and to 4 gigabytes together (or `mail.tray_megabytes`, where that is more), whoever wrote them.
- What waits to be sorted is seen by those who sort in the company the letter was meant for; what is meant for nobody's record or address, by all
  who sort. Which record it answers, and what it quotes below its own words, is told only to those who may read that record. Of 20 letters from one
  address and 100 in all within two hours the whole is kept, up to 2048 megabytes together (`mail.tray_megabytes`); of more than that only who wrote, about what and why it is there, and
  the letter is still in the mailbox. What nobody sorted for 90 days (`mail.tray_days`) is cleared down to such a note, and the note goes after as
  long again. Both numbers are records of `ir.config_parameter`, as in Odoo.
- A stranger's notice carries none of the stranger's words. An address gets one a day (whatever stands behind a `+` in it), a domain five a
  day, all together sixty an hour; over that the letter goes to the emails to sort and no notice is sent. Lists, machines, `noreply` and
  `postmaster` are never answered. Who really sent a letter is not checked (no SPF, DKIM or DMARC): a notice can reach somebody who never wrote.
- What a provider permitted is sent to the mail server the provider's own form names and to no other.
- **Strata connects to no address inside on a record's word.** A mail server, a mailbox or a provider's address for permissions that is
  this computer, an address of its network (loopback, link-local, private, the computer's own addresses, in IPv4 or IPv6 and however they are
  wrapped) or a name that leads to one is refused. So is every address of a network one of this computer's interfaces is on, public ones too:
  **a mail server beside this one in the same public subnet has to be named.** Only `mail_inside_addresses` in the settings file allows a place inside;
  `mail_refused_addresses` adds what the computer cannot see by itself. The name is looked up once and the connection goes to the address that was judged.
- Connecting and logging in take twice the seconds to wait (Settings, 30, at most 300) together, however slowly the other server speaks; a provider
  has a minute for its whole answer.
- Whatever keeps a connection from being made (no such name, a refused address, a closed port, a certificate that is not trusted), a person
  is told that it could not connect and that the reason is in the server's log, three seconds after the attempt began at the soonest
  (in the log: `strata: no connection to ...`).
- A password is sealed for the login, the server's address, its port, its encryption and its certificate together. When one of them is
  changed the password must be typed again, for the server and for every mailbox people connected at it. What a provider permitted stays
  in the same way with the server as it was when somebody signed in for it: changed, somebody signs in again.
- An upgrade that seals passwords anew needs the key: every command that opens the database (`serve`, `passwd`) is given the same
  `--secrets` or settings file, and refuses to upgrade when the key is not there or opens none of what is kept, as that of another server.
  When some open, a password that does not is named in the log and stays as it was; a person whose own it is reads it in their preferences. Is the key lost for good, type one mail password again in the version before, which makes a new
  key, and upgrade then.
- Connecting one's own mailbox with a password is counted in the database for each person, at each login (five wrong tries) and over all logins (twenty):
  then comes a wait that doubles from 30 seconds to an hour. Nobody's tries keep anybody else out, and a server that is away is no wrong try.
- On Windows a certificate is judged with what the other server sent and what the computer holds. Nothing a certificate names is fetched,
  so a root Windows has not got yet is not trusted, and whether a certificate was withdrawn is not asked. This holds for mail, for signing in with
  Google or Microsoft, and for the bucket, Let's Encrypt, Sentry and the monitor. Where the log says that the root is missing, install it in Windows
  ("Trusted Root Certification Authorities" of the computer), or paste the certificate into the server's or the provider's form.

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

Beside the login page and the public routes of the apps that have some (`ST_ROUTE_PUBLIC`), one page needs no login: the one behind a secret link in an email,
`/open/<secret>/<choice>`, for one record and some days. Opening it changes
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

The server makes the PDF itself. An app describes a document as a view whose outermost element is `<document>` ([all there is of the format](docs/DOCUMENTS.md)), changed by others as screens are:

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
| `widget="barcode"` | a text as bars with itself below: on a field of its own, in a column, and in `<title>`, where it stands beside the title |

A barcode is an EAN when the text is one (8 or 13 digits, the last checking the others) and a Code 128 otherwise. A text no scanner could give back (over 80 letters,
or one with letters beyond a plain American keyboard's) and one too long for its room are printed as words alone.

`<document labels="4x12">` prints **labels** instead: four beside and twelve below each other on the company's paper, without its head and foot, each record on as many as the
whole number named by `copies="quantity"` says (without: one). `paper="57x32"` gives the size in millimetres, for a roll. A label holds what its layout does but tables, in the middle, from the top down as
far as there is room; `class="large"` makes a text stand out, as a price does. At most 5,000 labels go into a file.

A column with `hide_empty="1"` is left out where no row has anything in it, a number other than 0 if it is one of numbers. A field may be one of a linked record: `product_id.barcode`. Any of them takes a `domain`, and `groups` as on a screen (a column too): it is on the paper only when whoever prints holds the role. What is empty is left out. `address` names the link to whom it goes to, `lang` whose language it is in. Every model with such a view
has Print in its gear menu and on its form, and the document goes along with an email at one click. It shows only what whoever prints it may see.

A company's look is on its form, under Documents: one of four looks, two colours, the letters, the paper (any size from 5 cm to 1.20 m), a tagline, a
footer; the logo is a PNG or JPEG up to 4 MB (only what draws the picture goes into the document, not where a photo was taken). The fonts have the Latin, Greek and Cyrillic letters; others print as empty boxes.

A document can also go straight to a printer on another machine. A Settings administrator adds the printer (Settings, Printers) and names the account
of the machine beside it, which works in the printer's company; that machine keeps the Print Station screen open in Chrome or Edge in its silent printing mode (or runs `tools/print-helper`
where no browser stays open), and prints what comes. Only that account takes the printer's documents, at most 50 wait, 25 of one sender, and a document is deleted with
its PDF as soon as the machine says that it printed, or after a week. Its sender can take it back until then (`take_back`), and nobody else may open the PDF, a Settings administrator neither.
A document is for the account its printer had when it was sent: once the printer has another, what waited is not printed until its sender, and nobody else, lets the new one have it (Documents to Print, Print again).
What waited in a database that is copied or restored is put aside there and prints only once its sender or an administrator says so (Documents to Print, Print again). Several stations may be open for one account: each takes one document at a time for itself (`claim_job`),
for two minutes or until it says how it went (`end_claim`); one that did not print waits a minute.

### Files and pictures

```cpp
FMany2one Photo = Image("photo");       // a picture
FMany2one Contract = File("contract");  // one file
FMany2many Papers = Files("papers");    // any number
```

- Whoever may see the field of the record may open its files; whoever may change the record may add and remove them. Nobody has a right to the rows of
  `ir.attachment` themselves. A file nobody's record takes within a day goes, and so do those of a deleted record.
- A file can be 2 GB, sent in pieces of 256 KB to 8 MB (the last may be smaller) that go on from where they stopped. What it is is told from its first bytes: PNG, JPEG, GIF and WebP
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
    STRATA_MODEL_CLASS(FSalePartner)
	FFloat     CreditLimit = Float("credit_limit").Default(100.0);
	FSelection KindOrReseller = Selection("kind").SelectionAdd({{"reseller", "Reseller"}}).Required(); // the same field, only what is named changes; a member name of its own

	STRATA_METHOD("greeting", Greeting)              // contacts defines it; this overrides it
	std::string Greeting_Implementation(FSuper Super)
	{
		return Super() + " <" + Email + ">";         // Super(): the version this one replaces
	}
};

struct FSaleOrder : TModel<FSaleOrder>
{
    STRATA_MODEL_CLASS(FSaleOrder)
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

Folders under `apps/` are built with the tree. An app also builds on its own, with any compiler but [two of Microsoft's](#build-and-test), and needs only the headers:
`cmake -S apps/todo -B build-todo -DSTRATA_ROOT=<this folder>`. Drop the library in the folder the host mounts. The host looks for one symbol,
`strata_app_entry`, checks the interface version (now 20) and data layout, and lets the app register its models. A library goes on working with
every later Strata ("What stays as it is", below); one built for a newer interface than the host's, or for one before 18, is refused, saying so.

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

What an app adds to a model of an app it does not need is marked `Optional()`, or `static constexpr bool _optional = true;` in the class. Without that model the class is left
out, with a note in `strata apps check`; it comes with the model, its fields, methods, rules and columns, and goes with it. Code asks `Env.HasModel("sale.order")` and
`Records.HasField("weight")` before it works with either, and a view writes such a change `optional="1"`.

Code that works with models it does not know asks how they are declared: `Env.DeclaredField("res.partner", "email")` gives a field's type, label, choices,
size, whether it is required, stored, worked out or has an index, and `Env.DeclaredModel("res.partner")` what a model is and, with `May(EPerm::Read)`, what its
user's roles let them do. Both answer for whoever the environment works for: a field or model that is hidden from them gives no value, as one that was never
declared. `Env.Sudo()` is told everything, the roles a field is kept for too: that answer is not to be passed on to a person. (since 19)

An app can let people make models and fields in a database. It keeps what they say in records of its own and declares it from there:

```cpp
App.DeclareFromRecords([](FEnv Env, FDeclaring& Made)
{
	for (const FRecordset&& Row : Base::Search(Env["my.field"], FDomain()))
	{
		Made.Extend(Row.Get("model").AsStr()).Field(Row.Get("name").AsStr(), Char().Label(Row.Get("label").AsStr()));
	}
});
```

- It is asked when the database is opened and when its apps change: **a record that is written takes effect then**, and until a later version on one server alone.
- It works as the system, saves nothing and has a minute. When it throws, nothing it said counts, and what the fields hold stays.
- Names begin with `x_`. Nothing takes a name that is there, changes a part an app ships, or shows a field to somebody it is hidden from. A part that does not fit is
  left out alone and keeps its values: `Env.LeftOutOf("my_app")` tells an administrator which and why, and `Made.LeaveOut(model, field, why)` is how the app does it itself.
- A record that is gone takes its field away; administrators are offered to delete what it held.
- Code comes along as methods whose names begin with `_`: for `Compute` (stored, with `Depends`; `RuleText` says by which rule, and another one has the field worked out
  again), `DefaultFrom`, `GroupExpand` and `Constrains`.
- Records that declare parts of a model get a field `model` or `res_model` with its name: they are deleted when the app of that model is uninstalled. (since 19)

An administrator publishes such records while the server runs, with a route of its own kind (since 20):

```cpp
App.RouteThatChangesClasses("/api/my/publish",
	[](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply) // with the models of now: write the rows that declare
	{
		Base::Create(Env["my.field"], Env.Vals({{"model", "x_order"}, {"name", "x_color"}, {"label", "Color"}}));
		Reply.Status = 200;
	},
	[](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply) // may be left out: the new field is there, in the same transaction
	{
		Reply.Status = 200;
		Reply.Body = "published";
	});
```

- All of it is one transaction: when the answer is there, the fields are, on every server; an answer of 400 or more, an error or an
  app that commits leaves everything as it was. The first function is tried beforehand, while the others work on, and that is taken back: it runs more than once and does nothing outside the database.
- It is for `POST` and for administrators. For anybody else, and for an AI agent, it is not there.
- A part of the app that the models cannot have is refused with the reason (at a start it would be left out).
- Everybody waits while the models change: a minute at the most, and 20,000 values written into records that are there. For more, or for a time that is planned,
  `Env.ChangeClassesAfterThis("/api/my/publish", Body)` has a background job call the route once the work at hand is saved, as the same person; it has ten minutes.
- It is tried once in five seconds and 60 times in an hour, whether it succeeds or not, for the database as a whole (`429` with `Retry-After`). Where others
  do not let go of the models in time, a backup for one, the answer is `503` with `Retry-After`, and nothing has changed.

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

`--rebuild` starts the cmake the build folder names, which starts the build tool, the compiler and the linker. Where another account could change that folder or a file its
`CMakeCache.txt` names by a whole path, or a library beside one, nothing is built, unless `--allow-unsafe-start` is typed.

Add `--apps-trust-folder` on the computer you build on, or `-c strata.conf` for a server: `apps check`, `list`, `describe` and `gather` load libraries, and by
themselves only those [on the server's list](#what-a-server-may-load).

The choices are kept in `ir.config_parameter`, `strata.apps.<app>`; only this command and the Apps screen write them, no user and no app does. A switched-off app keeps its tables and records, nothing of it runs or shows, and the apps that need it are
switched off with it. `--off` does not replace a stale or older library; one that is lost for good can be switched off. A real break cannot be run anyway.
The check also lists every spot where only the apps' names decided the order; `"after"` decides it instead.

#### Apps while the server runs

The Apps screen (home, for whoever holds Settings) lists every app in the folder with Install, Upgrade and Uninstall. Running requests finish (30 s at most), new ones
wait a moment, nobody is logged out; if it fails, everything is as before. A library comes from the server's own disk, never from a browser: put it into the
apps folder, run `strata apps allow` there ([what a server may load](#what-a-server-may-load)) and press "Look for new apps". One built without the server's protections is refused unless "run anyway" is chosen for it.

A newer version is a file beside the old one (`sale-1.3.dll` beside `sale.dll`) and runs once Upgrade is pressed; the older file can go after the next start.
Upgrading an app sets up again every installed app that inherits it as well, after it, as in Odoo; upgrading `base` does so with all of them. When one fails, all stay as they were.
Uninstalling **deletes the app's tables with all their records**: the screen says how many of what and asks for the app's name to be typed. There is no way back but a
backup. Open pages show the old menus until they are loaded again.

### Pages of an app's own

An app can answer addresses itself. `App.Route("/api/shop", ST_ROUTE_USER, ...)` answers whoever is logged in, with their rights;
`ST_ROUTE_PUBLIC` answers anybody, as the public user (the role Public alone), who reads only what record rules give that role. A public route is never under
`/api`, `/open` or `/web`. `PublicRoute` says more of one:

```cpp
App.PublicRoute("/site", FPublicRoute().AnswersFrontPage(), [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
{
	Reply.Status = 200;
	Reply.ContentType = "text/html; charset=utf-8";
	Reply.Headers = {{"Cache-Control", "public, max-age=300"}};
	Reply.Body = "<!doctype html><title>Welcome</title><link rel=\"stylesheet\" href=\"/site/style.css\">";
});
App.PublicRoute("/site/contact", FPublicRoute().TakesForms(uint64_t(2) << 20).AtMost(10, 3600), [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
{
	const FRouteRequest::FField* const Name = Request.FieldOf("name"); // null when the form had none
	// ...
});
```

| Says | What it does |
| --- | --- |
| `AnswersFrontPage()` | The app can be chosen under **Settings → Front page**. From then on it answers the server's own address (`/`), and its handler is given that path. Nothing chosen, or the app uninstalled: the web client is there, as before |
| `TakesForms(bytes)` | It takes what `<form method="post">` sends, with files when the form says `enctype="multipart/form-data"`: 10 MB in all at the most, 200 fields. `Request.Form` holds them and `Request.Body` is empty. Only a page of this server may send one, and only a few large ones are read at once. A public demo takes none |
| `AtMost(requests, seconds)` | How often one sender may ask within so many seconds of their first request, a day at the most. Then the server answers 429 and the handler is not called. Everybody of one network is one sender (an IPv4 address, an IPv6 /64), and an IPv6 /48, which one customer may have, asks 8 times as often at the most. Each server counts for itself, from its start |

- **The web client is always at `/web` too**, whatever answers `/`. Links in letters lead there (`ClientPage` in an app's code). A bookmark of the client at `/` shows
  the site once an app is chosen; the same address with `/web` before the `#` is the client's.
- **Who sent it.** `Env.RouteSender()` is a name for the sender that says nothing else of them: 32 characters, the same for a network until the day (UTC) ends,
  on every server of the database. An app that counts over several servers, or over a restart, counts by it in the database. An answer that shows it must not say that it may be kept.
- **How long an answer is kept.** Nothing is kept (`no-store`) unless a public route's own `Cache-Control` says otherwise, on an answer to GET below 400. What a logged-in person is
  given is never kept.
- **What a page may do.** Every page is sent with the rules of the web client: scripts from this server's files alone, nothing from elsewhere, shown in no other site's frame.
  A page may ask for less with a `Content-Security-Policy` of its own, `sandbox` too, and for one thing more: `frame-ancestors 'self'`, to be shown inside this server's own pages.
  Whatever else it names is left out, and the server's log says so once: a script written into the page, another host and `unsafe-eval` cannot be had.
- **What strangers send stays theirs.** A form's text may be anything: write it into a page only with its `<`, `>`, `&` and quotes replaced. A page of the site and the web client share one
  address, so never answer a file somebody sent as a page or a script of this server, whatever its name or kind says.

### What stays as it is

From interface 18 on an app's library is built once, and a request, a setting or a database of today is still good after an update:
[what stays as it is](docs/STABILITY.md) says what is promised, what is not and how something goes, and
[what each version changed](docs/VERSIONS.md) lists the rest. A library built for an interface before 18 has to be rebuilt.

```mermaid
flowchart LR
    A17[app built for 17] -. has to be rebuilt .-> S18[Strata with interface 18]
    A18[app built for 18] --> S18
    A18 --> S19[a later Strata, with interface 19]
    A19[app built for 19] --> S19
    A19 -. needs a newer Strata .-> S18
```

A new interface: add to the end of `st_host_api`, raise `STRATA_ABI_VERSION`, give the table of the one before its end in
`src/mounting/AppVersions.cpp` (it does not compile without), let the story of `tests/fixtures/Kept.cpp` use what is new, and write the line in
CHANGES.md. At the release `node tools/interface.mjs --release` keeps the headers and the two apps of that day in `tests/released/`.

### Use it from a host program

```cpp
const Host::FProgramRun Run; // first in main(), and kept to its end: apps, database and threads end with it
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
(`res.partner` becomes `res_partner`) with a `bigserial` id; the installed apps are in `strata_app`. `strata list <folder> --apps-trust-folder` and `strata describe <folder> <app>... --apps-trust-folder` show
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
`.CurrencyField("currency_id")`, `.Compute("_compute_x")`, `.Depends({"a", "line_ids.b"})`, `.DependsContext({"company_id"})`, `.DependsOnModels({"stock.move"})`, `.Store()`,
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

A method given as `.Search("_search_x")` is called with the comparison and the value wanted: for `=`, `!=`, `<`, `<=`, `>` and `>=` in the field's own kind, a day for a
`Date` and a moment for a `Datetime`, however the client wrote it, and "not set" as an empty field holds it: `false`, `0` or `""`, else null. What the field could never
hold is refused before. For a part of a text, a list (`in`), and a field of many records it is what was written.

Without `OrderBy` a model's own `_order` applies, then the id; ties always come by id, so pages never overlap. Records can be ordered by any stored field, and by a
link: in the order of what they link to, as its model sorts itself; those without one come last going up and first going down.

### Computed and related fields

The compute method is an ordinary method, which another app can override. The value is worked out again when anything named in `Depends` changes, lines added,
removed or moved included. Without `.Store()` it is worked out when read, and can be searched only when the app gives a search method; with it, it is a column. A
stored computed field of a newly installed app is filled in for the records that exist. So is a new one of a newer version; a table of more than
10,000 records is gone through 10,000 at a time, and no message notes those changes.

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

Which models and fields are followed can also be said while the server runs, by an app that lets people choose them. A model with
`_inherit = "ir.follower"` gives a list, and is told once for each save, last before it is kept:

```cpp
Base::Follow(Env["shop.watcher"], {{.Model = "sale.order", .Fields = {"state"}, .bMade = true, .bDeleted = true}});

STRATA_METHOD("_told_of_followed", ToldOfFollowed)
void ToldOfFollowed_Implementation(std::string_view What, FRecordset Records, bool bFromOutside) // "made", "changed" or "deleted"
```

- The list replaces the one before, on every server, from the next save on. An app that works it out from records people change
  calls `Base::WaitToFollow(Env["shop.watcher"])` before it reads them, so that two who renew it go one after the other. `"*"` stands for every field that is set and not worked out.
- `Records` come with every right, and the environment's user is whoever is at work. For `"changed"`, `Records.Before("state")` says what it was.
- `bFromOutside`: a visitor's request or a letter that came in had a hand in it. Work done with `from_outside` in its context counts as such.
- An error refuses the save. What the method changes is saved with the rest, and told to no follower. It cannot commit.
- Lists of records and files cannot be followed, and what an app brings with it while it is set up, or takes along when it is uninstalled, is not told of.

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
| `[('partner_id', 'ilike', 'acme')]`: the link's name | `FDomain{{"partner_id", ST_ILIKE, "acme"}}`, a list of links too |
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
more than that in one environment, or takes more than twice that and 16 MB of the computer's memory; `strata serve` always sets one (`limit_memory_mb`).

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
  app.json             name, version, depends, and "data": ["data/sale_data.xml"], "files": ["static/img/paper.png"]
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
| `search="[('name', '=', 'X')]"` | the record that meets these conditions, of the model the field leads to or of `model="m"`; every one that does, in a field that lists records. `use="field"` gives that field of what is found instead. None found: the field is empty. Several, where one is wanted: refused. The conditions are plain values, as in `eval` |
| `file="app/static/x.png"` | what a file of this app holds: with `type="base64"` its bytes, for a binary field; with `type="html"` or `type="text"` its text; with `type="xml"` its root element, `%(id)d` in it read as in a view. The app names the file under `"files"` in `app.json`; it lies under `static/`, takes 1 MB at most and is packed into the library, the only place it is read from |
| `type="base64"` | a binary field's bytes, written in the data file itself |
| `<function model="m" name="method"/>` | calls a method of the model |
| `<delete id="app.id"/>` | removes a record an older version made |
| `<record id="x" formerly="other.x" ...>` | the record another app's file gave until now, or this one's under another id (also on a `<menuitem>`): it moves here as it is, with what leads to it and what a sequence counted. The app it comes from has to build on this one, so that it is loaded after it |
| `data/res.partner.tag.csv` | a CSV file named after its model: a column per field, `id` for the record's id, `field/id` for links |

In code, `Env().Ref("base.USD")` is the record with that id. A mistake in a file stops the install with the app, the file and the reason, and nothing of the
app is left behind. A record from a file follows the file on every upgrade, and goes when the file no longer has it, until a person writes to it: then
it is theirs. An upgrade writes only the fields to it that are new to the database, and never deletes it (`changed` in `ir.model.data` says so; the
server's log counts them). Whether one belongs to them is not for the file to say: `noupdate="1"` is read past. What belongs to the program follows the file whoever wrote to
it: views, menus, actions, access rights, jobs and every other model `ir.*`, and the roles; only a sequence (`ir.sequence`) is people's own. A record
that a person deletes is made again, unless what they put in its place forbids it (a currency of the same code): what they may delete for good, samples for one, is made in code (an `App.OnInstall` hook), where
`FIrModelData::Assign(Env, "app.id", Record)` gives it an id upgrades leave alone. The base app ships the common currencies (`base.USD`, `base.EUR`, ...) and a first company (`base.main_company`).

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

Apps also upgrade at start when only their build changed. A database notes the build each app was last set up with, in a table of the
host's own (`strata_app_build`, out of reach of every model and screen): a fingerprint of what the app declares that goes into the
database (its summary, its models, fields and rules, and its data files, whose line endings do not count). A server that opens the database with
another build of an app at the same version brings the app to its own build there and then, as `--upgrade` would, whichever of the two
builds was made first: new screens, menus and rules are there without anyone pressing Upgrade, and a build taken back (a reverted
commit, another branch, an older program put back) takes them back again. The server's log says each app it brings up to date, and
each record of the app it deletes because the build no longer has it. Only an older *version* is refused: raise an app's version when
a release must not be taken back by an older build. As with `--upgrade`, a field new to that build gets its column but no default in
the records already there: raise the version for that too. The installed apps that inherit an app brought up to date (that depend on
it, straight or through another app; every app inherits `base`) are set up again after it, in the order an install takes, as what
they change of it may just have been written anew; the log names them. Nothing is done when nothing changed: the start works out
each app's fingerprint (about 5 ms for the nine apps of the repository). A database from before these notes has none: its first
start notes the builds it runs with and sets nothing up again, and says so in the log; press Upgrade in Apps (or start once with
`--upgrade <app>`) to bring an app's screens and menus up to date with that build.

When the upgrade of one fails, the server does not start: it says which app and why. The records, screens, menus, versions and noted
builds of all of them go back to what they were. The new tables, columns and indexes stay, empty, and so do the new rules (unique
and check) of the tables: they are made before the upgrade, apart from it, and the server that failed has no definitions of the
build before to put back. They go once a server sets the apps up again: one with the build the database has opens it, or one with a build that works.
Until then a rule of the failed build can refuse a write of the servers still running. An upgrade cut off halfway (the server is
ended) is taken back the same way, and the next server to start does it again.

A renamed field (`RenamedFrom`) keeps its values in all of these ways, a build taken back and forward again included. The upgrade
copies the old column to the new one, and takes the old one away once it is lasting; the database notes, for each name a column had,
which column holds its values (`strata_moved_column`). A build that knows only the earlier name finds them by that note, copies them
back with whatever the later build wrote, and takes the later column away; the later build does the same when it returns. What a
server that still runs the earlier build writes to a column between the copy and its going is written to the other as well (a
trigger, there only for that time); once the column is gone, such a server's writes to it are refused until it has taken the change
up or is started again. What Strata itself keeps by a field's name goes with it: the files in the field, the numbers counted beside it, and the
messages about its changes, which stay hidden from whoever may not see the field. What people wrote the name into does not: a saved
filter, a view changed by hand, an action or an email text that names the old one is to be changed by a step of the upgrade
(`Migrate`), or by hand. A database in which both columns hold values and no note says which is in use (an earlier build ran on it
before Strata kept these notes) is not opened: the refusal names the two columns, and which one to empty is for a person to decide.

**Nothing that was saved is lost when a field changes or goes.** The database notes each field that keeps values, and what kind it is
(`strata_field_note`). An upgrade compares:

- *Another type.* Before anything is touched the values are looked at. A whole number becomes a number with decimals (up to 2 to the power
  of 53, beyond which not every one could be held) or a text; `Char`, `Text`, `Html` and `Selection` are kept alike and change into one another; a value worked out by the app is worked
  out again. Any other change is made only where no record has a value. When one value does not fit, the upgrade is refused: it names the
  field, how many records and the id of one of them, never a value, and the app goes on at the version it was. Then give the new field
  another name and move the values in a step (`Migrate`), or correct them first. A number with decimals never becomes a whole one,
  even if no record has decimals: a server that still runs the build before could write some, and they would be rounded. So a build
  taken back to a type of before is refused as well once there are values.
- *Fewer values.* A `Char` that takes fewer letters, a choice that is gone, fewer decimals, a link to another model, a text shown as HTML
  from now on (which may hold no `<` or `&`): the upgrade is refused while a record holds a value the field no longer takes. This is
  asked after the steps of the upgrade, which may have changed them: a step finds the records of a choice that is gone as those that have one
  (`state != False`) and none of those there are (`state != "draft"`, ...). It waits while an app is switched off.
- *No field any more.* The column, the table of links or the model's table stays as it is, and stops nobody from saving or deleting. The Apps screen
  shows "Kept data" on the app: what is left and of how many records. Whoever holds Settings deletes it there, by typing its name; there is no way back
  but a backup. Uninstalling the app deletes it too. A version that has the field again finds what it held: only records saved
  meanwhile get the default, where the field is required. A table or a column that any app uses now is never deleted so, whatever it was noted
  as before; nor is one of an app that is switched off, which has to be switched on first.
- *A table that was a list of links and is to hold the records of a model,* or the other way round: refused. The new one needs a name of its own (`Table`, `Relation`).

Changing the type of a column writes its table anew, in the one transaction of the upgrade: from that moment until the upgrade is done nobody else
reads or writes that table, and the log says so with the number of records. With five million records (1.1 GB with four indexes) PostgreSQL took
one to one and a half minutes for each such column on a busy desktop computer; twice the records take about twice as long. A table of which nobody can
be kept waiting so long is better served by a new field that a job fills bit by bit.
Changing what a field takes, or taking it away, writes no table anew.

Several servers of one database take turns as they open it, and as they install, upgrade or remove an app: a lock of a transaction,
which holds through PgBouncer in transaction mode. A server that waits tries again every fifth of a second, each time in a short
transaction of its own, so that it keeps no connection of the database between tries; after three seconds its log says it waits and
who holds the turn, and again every minute. The one that holds the turn works on a second connection: a PgBouncer pool of one
connection cannot hold the turn and work beside it, so give a database at least two. No time limit set for the server, the database
or its user ends the turn or the work done in it; a change of a table gives up when another connection works on that table for ten
seconds. A server that opens its database waits for its turn as long as it takes. One that serves keeps its requests waiting
meanwhile, so installing, upgrading or removing an app on the Apps screen gives up after five seconds and says that another server is
changing the apps.

Which classes the database is worked with has a number, in the table `strata_classes`: another one, by chance and not counted, after every
app that was installed, upgraded or removed, and after every publishing of what an app declares out of its records. A server compares it with its own, so it also
hears of a change that leaves the apps and their versions the same. When such publishing was tried stands in the table `strata_classes_try` for an hour; a copy of the database leaves it out.
A running server takes up what another did (within half a minute; at once with `redis_url`), also in its turn, and leaves the list of
installed apps to the server that changed it. Where it cannot, as its app is another build, or it has no library of the version the
database is at, it says so in its log once and stops: every request is answered `503`, `"busy"`, and its background jobs wait or are
done by another server, for its older classes and access rules are not the database's any more. It looks again every half minute, and
goes on by itself once the library is in its apps folder or the database is back at its version; for another build it is started again.
Nobody waits for that look to be told: each request and each background job finds out as it begins whether its server's classes are the database's.
So put a new version's library on every server before one of them upgrades.

`strata serve ... --upgrade sale` (or `Host::Upgrade`) loads an app's data files again without a version change, and then those of
the apps that inherit it.

#### Sequences, scheduled jobs, system parameters

```cpp
Order.Name = FIrSequence::Next(Env(), "sale.order");     // "S00042"; each number is given once, with no gaps
Cast<FIrConfigParameter>(Env()["ir.config_parameter"]).SetParam("web.base.url", "https://example.com");
```

A scheduled job is a record of `ir.cron` that names a model and a method (`<field name="model">sale.order</field><field name="method">_cron_remind</field>`), how often,
and when next. The method's name begins with `_cron_`: that says it is made to be run so, by nobody and as the system, and any other is refused. `strata serve` looks every minute and runs the due ones as background jobs.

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
one that does nothing else. The server's own work goes first (scheduled jobs, letters), then people take turns, however many jobs one of them has; with two or more
at once a person's own leave one thread of each server to everybody else's. A person has at most 50 requests kept for later (exports, imports), of 256 MB together, the lines that
imports left out among them; for a new one the oldest that are over let go of what is kept of them, and say so, and where that is not enough the answer is `429`. An AI agent leaves no job behind it. A method that reaches outside the database must bear being run twice: it commits that it is about to, and looks for that
when it starts. An import over 500 rows runs as a job; with `"later": "<a name>"` any import answers with the job, whose `result` is what the import
answers.

#### Settings

A setting is a field of one of two models; the values are rows of one table, `ir.setting`.

```cpp
// _inherit = 'res.config.settings': kept per company, or for the whole database
struct FSaleSettings : Strata::TExtend<FSaleSettings, Strata::FResConfigSettings>
{
    STRATA_MODEL_CLASS(FSaleSettings)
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

`strata gather apps/sale build/apps --apps-trust-folder` collects every `LOCTEXT`, the labels, help texts and choices of the models, and the texts of views, menus and actions into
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

- **Microsoft's compiler**: 14.50 or 14.44; an app also builds with 14.38. Versions 14.51 and 14.52 (`cl` 19.51.36248 and 19.52.37029) make wrong programs: an object that
  a function gives back can lose what it holds, without a word. CMake runs [a small program](cmake/CompilerTrust.cpp) once for each build folder and
  stops when an answer is wrong. An older version stands beside the newest: Visual Studio Installer, "Individual components", MSVC v14.50; then
  `vcvars64.bat -vcvars_ver=14.50` (in Visual Studio `"host=x64,version=14.50"` as the `toolset` of [CMakePresets.json](CMakePresets.json)) and a new
  build folder. The tools here take the newest that is right by themselves; `STRATA_TOOLSET` names another.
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
- Every warning of the compilers is on and stops the build: [Warnings](#warnings).

### Warnings

Every warning the compilers have is on and stops the build: `/Wall` with cl, `-Weverything` with clang, and with gcc, which has no
switch for all, each one it names itself. The linker's own warnings stop it too. What a warning says is mended in the code; `node tools/check.mjs` refuses a switch, a pragma or
a comment that turns one off. A few are said without stopping the build, each by its name and in its place alone, because no code can
answer them or because the code is not ours to change. [cmake/warnings-shown.txt](cmake/warnings-shown.txt) is the one list of them, with
the day the owner agreed to each and what it says:

| Where | Compiler | Warnings |
| --- | --- | --- |
| everywhere | clang, and clang-tidy, which says them again | the fourteen that say the code is newer than C++98, C++14, C++17, C++20, C++23 or C++26: `c++98-compat`, `c++98-compat-pedantic`, `c++98-compat-local-type-template-args`, `c++98-compat-unnamed-type-template-args`, `c++98-compat-bind-to-temporary-copy`, `c++98-compat-extra-semi`, `c++98-c++11-compat-binary-literal`, `pre-c++14-compat`, `pre-c++17-compat`, `pre-c++17-compat-pedantic`, `pre-c++20-compat`, `pre-c++20-compat-pedantic`, `pre-c++23-compat`, `pre-c++26-compat` |
| everywhere | cl; clang and gcc; clang-tidy | unused bytes inside a structure: `4820`; `padded` (clang counts `padded-bitfield` apart); `altera-struct-pack-align`, `clang-diagnostic-padded` |
| everywhere | cl; gcc | what the optimizer left out or built in, in the standard library too: `4514`, `4710`, `4711`; `inline` |
| everywhere | cl | a place the processor could be tricked at, which is known as Spectre (below, "Sanitizers and protections"): `5045` |
| everywhere | gcc | that C++ is used at all: `templates`, `namespaces`, `aggregate-return` |
| everywhere | gcc | a class or a function that has the library's new kind of text, whose name does not say so; everything here is built with that one kind: `abi-tag` |
| everywhere | gcc | what a function or a class could promise. Not followed: `suggest-attribute=pure` and `suggest-attribute=const`, as a function promised to have no effect that throws a refusal is left out, refusal and all, where nobody uses what it gives back (tried with gcc 15 and clang 21 at `-O2`); `suggest-final-methods` and `suggest-final-types`, as gcc sees one file, and those who override stand in others |
| everywhere | clang-tidy | how apps are written (`Order.State == "draft"`): `fuchsia-overloaded-operator`, `google-explicit-constructor`, `hicpp-explicit-conversions`, `misc-unconventional-assign-operator`, `cppcoreguidelines-c-copy-assignment-signature`, `cppcoreguidelines-macro-usage` |
| everywhere | clang-tidy | house rules of other projects, or that contradict a rule that stays: `modernize-use-trailing-return-type`, `llvm-prefer-static-over-anonymous-namespace`, `fuchsia-default-arguments-calls`, `altera-unroll-loops`, `llvmlibc-callee-namespace`, `llvmlibc-restrict-system-libc-headers`, `llvmlibc-inline-function-decl`, `llvmlibc-implementation-in-namespace`, `readability-redundant-member-init` (gcc's `effc++`, which stops, wants a text or a list in a class to be given its first value; this one forbids it) |
| `&&` and `\|\|` of two search conditions, in [SdkEnv.h](include/Strata/sdk/SdkEnv.h) | gcc | both sides are always worked out: `effc++`, between two pragmas around these two functions |
| the JSON library, around its `#include` in [Json.h](include/Strata/Json.h) | gcc | a sum is taken never to run over: `strict-overflow` (writing a number with a fraction, in 235 files) |
| the standard library's sort, around its `#include` in [TextPatterns.h](include/Strata/TextPatterns.h) | gcc | the same: `strict-overflow` (called by httplib in 13 files, by `std::regex` in 9). Code of Strata's own sorts with `stable_sort`, of which gcc says nothing; `node tools/check.mjs` stops at any other sort |
| `std::regex`, around its `#include` in the same file | gcc | a list with no places may be asked for: `alloc-zero` (19 files) |
| `third_party/pugixml`, `miniz` and `libharu` | cl | `4061`, `4127`, `4242`, `4244`, `4365`, `4389`, `4456`, `4464`, `4548`, `5039`, `5286` |
| the same | clang | `unsafe-buffer-usage`, `unsafe-buffer-usage-in-libc-call`, `old-style-cast`, `sign-conversion`, `zero-as-null-pointer-constant`, `implicit-void-ptr-cast`, `reserved-identifier`, `reserved-macro-identifier`, `extra-semi-stmt`, `double-promotion`, `comma`, `missing-prototypes`, `nrvo`, `switch-enum`, `cast-qual`, `float-equal`, `unused-macros`, `implicit-int-conversion`, `cast-align`, `covered-switch-default`, `unused-member-function`, `shorten-64-to-32`, `bad-function-cast`, `tautological-unsigned-enum-zero-compare`, `implicit-int-float-conversion`, `missing-variable-declarations`, `used-but-marked-unused`, `vla`, `declaration-after-statement`, `unreachable-code-break`, `nonportable-system-include-path`, `exit-time-destructors`, `global-constructors`, `assign-enum`, `documentation-unknown-command`, `shadow`, `float-conversion`, `switch-default`, `language-extension-token`, `implicit-enum-enum-cast` |
| the same | gcc | `sign-conversion`, `suggest-attribute=malloc`, `arith-conversion`, `useless-cast`, `double-promotion`, `missing-declarations`, `effc++`, `float-equal`, `conversion`, `switch-enum`, `cast-qual`, `strict-overflow`, `unused-macros`, `null-dereference`, `cast-align`, `redundant-tags`, `nrvo`, `zero-as-null-pointer-constant`, `unused-const-variable`, `redundant-decls`, `format-truncation`, `switch-default`, `sign-compare`, `shadow`, `enum-conversion`, `multiple-inheritance`, `stack-protector` |
| [SdkValueParts.h](include/Strata/sdk/SdkValueParts.h), the one place that takes a value of the app interface apart | cl's analyzer; clang-tidy | a C union is read: `26476`; `cppcoreguidelines-pro-type-union-access` |
| [Abi.h](include/Strata/Abi.h), where that union is declared | clang-tidy | the compiler's own copying of it: `cppcoreguidelines-pro-type-union-access` |
| [SystemCalls.h](src/basics/SystemCalls.h), the one place that calls `open` and `fcntl` of Linux | clang-tidy | what stands behind `...`: `cppcoreguidelines-pro-type-vararg`, `hicpp-vararg` |
| everywhere | clang-tidy | rules that contradict one that stops, or were made for another kind of program: `llvm-header-guard`, `portability-avoid-pragma-once`, `altera-id-dependent-backward-branch`, `fuchsia-default-arguments-declarations`, `misc-use-internal-linkage`, `readability-convert-member-functions-to-static`, `readability-make-member-function-const`, `modernize-use-nodiscard` |
| everywhere, in this release only | clang-tidy | of style; each is gone through afterwards: `cppcoreguidelines-avoid-magic-numbers`, `readability-magic-numbers`, `misc-non-private-member-variables-in-classes`, `cppcoreguidelines-non-private-member-variables-in-classes`, `readability-identifier-length`, `google-build-using-namespace`, `misc-no-recursion`, `bugprone-easily-swappable-parameters`, `cppcoreguidelines-avoid-non-const-global-variables`, `readability-function-cognitive-complexity` |
| [FuzzWire.cpp](tests/fuzz/FuzzWire.cpp), [PretendMail.cpp](tests/worlds/PretendMail.cpp) | clang-tidy | `android-cloexec-socket` |
| the app interface of version 18 as it was released ([tests/released/18](tests/released/18)), which cannot be changed and stay that | clang-tidy | what is let be in the same headers of today: in `Abi.h` `bugprone-macro-parentheses`, `cppcoreguidelines-pro-type-union-access`, `cppcoreguidelines-use-enum-class`, `performance-enum-size`; in `Model.h` `bugprone-crtp-constructor-accessibility`, `bugprone-macro-parentheses`; in `ModelBasics.h` `cppcoreguidelines-special-member-functions`, `hicpp-special-member-functions`; in `SdkBoundary.h` `cppcoreguidelines-pro-type-const-cast`, `performance-unnecessary-value-param` |
| [Model.h](include/Strata/Model.h) | clang-tidy | `bugprone-crtp-constructor-accessibility` |
| [ServeMany.cpp](src/commands/ServeMany.cpp), [Env.cpp](src/records/Env.cpp), [MonitorReport.h](src/server/MonitorReport.h), [ServerLive.cpp](src/server/ServerLive.cpp), [Harness.cpp](tests/Harness.cpp), [LetGo.cpp](tests/fixtures/LetGo.cpp), [Probe.cpp](tests/fixtures/Probe.cpp), [JobTests.cpp](tests/server/JobTests.cpp) | clang-tidy | `bugprone-exception-escape` |
| [Abi.h](include/Strata/Abi.h), [Model.h](include/Strata/Model.h) | clang-tidy | `bugprone-macro-parentheses` |
| [RegistryTests.cpp](tests/models/RegistryTests.cpp) | clang-tidy | `bugprone-throwing-static-initialization`, `cert-err58-cpp` |
| [ModelFields.h](include/Strata/sdk/ModelFields.h) | clang-tidy | `cert-oop54-cpp` |
| [AcmeAuthorityTests.cpp](tests/server/AcmeAuthorityTests.cpp) | clang-tidy | `clang-analyzer-core.StackAddressEscape` |
| [WithoutThrowing.h](src/basics/WithoutThrowing.h), [PersonsShare.cpp](src/server/PersonsShare.cpp) | clang-tidy | `clang-analyzer-cplusplus.NewDeleteLeaks` |
| [SdkValue.h](include/Strata/sdk/SdkValue.h), [RegistryTests.cpp](tests/models/RegistryTests.cpp) | clang-tidy | `clang-analyzer-optin.core.EnumCastOutOfRange` |
| [SdkMemory.h](include/Strata/sdk/SdkMemory.h) | clang-tidy | `clang-analyzer-security.ArrayBound` |
| [SdkFixed.h](include/Strata/sdk/SdkFixed.h), [Paper.cpp](src/documents/Paper.cpp), [Cache.cpp](src/records/Cache.cpp), [Cache.h](src/records/Cache.h), [CrashCatcherTests.cpp](tests/crashes/CrashCatcherTests.cpp), [HaruTests.cpp](tests/documents/HaruTests.cpp), [FixedText.h](tests/worlds/FixedText.h) | clang-tidy | `cppcoreguidelines-avoid-c-arrays`, `hicpp-avoid-c-arrays`, `modernize-avoid-c-arrays` |
| [SdkBoundary.h](include/Strata/sdk/SdkBoundary.h), [HttpEdge.cpp](src/server/HttpEdge.cpp) | clang-tidy | `cppcoreguidelines-pro-type-const-cast` |
| [ModelBasics.h](include/Strata/sdk/ModelBasics.h) | clang-tidy | `cppcoreguidelines-special-member-functions`, `hicpp-special-member-functions` |
| [Abi.h](include/Strata/Abi.h) | clang-tidy | `cppcoreguidelines-use-enum-class`, `performance-enum-size` |
| [Crypto.cpp](src/basics/Crypto.cpp), [ArrivingTurns.cpp](src/server/ArrivingTurns.cpp), [AcmeTests.cpp](tests/server/AcmeTests.cpp) | clang-tidy | `google-runtime-int` |
| [OpenFile.cpp](src/basics/OpenFile.cpp), [Secrets.cpp](src/basics/Secrets.cpp), [CrashCatcherTests.cpp](tests/crashes/CrashCatcherTests.cpp), [StoreTests.cpp](tests/storage/StoreTests.cpp) | clang-tidy | `hicpp-deprecated-headers`, `modernize-deprecated-headers` |
| [WithoutThrowingTests.cpp](tests/basics/WithoutThrowingTests.cpp) | clang-tidy | `hicpp-exception-baseclass` |
| [AppBuilds.cpp](src/mounting/AppBuilds.cpp), [NoMemoryTests.cpp](tests/basics/NoMemoryTests.cpp), [StartUpgradeTests.cpp](tests/mounting/StartUpgradeTests.cpp) | clang-tidy | `misc-const-correctness` |
| [res_currency.h](apps/base/models/res_currency.h) | clang-tidy | `misc-header-include-cycle` |
| [ManagerTests.cpp](tests/databases/ManagerTests.cpp), [Leaves.cpp](tests/fixtures/Leaves.cpp) | clang-tidy | `misc-include-cleaner` |
| [OutsideTextTests.cpp](tests/basics/OutsideTextTests.cpp) | clang-tidy | `misc-misleading-bidirectional` |
| [EveryWorld.cpp](tests/worlds/EveryWorld.cpp) | clang-tidy | `modernize-return-braced-init-list` |
| [HelpdeskTicket.h](apps/helpdesk/HelpdeskTicket.h), [Project.h](apps/project/Project.h), [SdkBoundary.h](include/Strata/sdk/SdkBoundary.h), [PassedKeys.cpp](tests/fixtures/PassedKeys.cpp), [ClassTests.cpp](tests/models/ClassTests.cpp), [LongAnswerTests.cpp](tests/server/LongAnswerTests.cpp) | clang-tidy | `performance-unnecessary-value-param` |
| [App.cpp](tests/fixtures/keys/key_quiet/App.cpp) | clang-tidy | `readability-avoid-unconditional-preprocessor-if` |
| [SdkChecks.h](include/Strata/sdk/SdkChecks.h), [SdkDates.h](include/Strata/sdk/SdkDates.h), [SdkNumbers.h](include/Strata/sdk/SdkNumbers.h), [ServerConnection.h](src/wire/ServerConnection.h) | clang-tidy | `readability-redundant-parentheses` |
| [MemoryTables.cpp](src/storage/MemoryTables.cpp) | clang-tidy | `readability-suspicious-call-argument` |
| `third_party/pugixml` and `miniz` | cl's analyzer | `6054`, `6326`, `6386`, `26051`, `26400`, `26402`, `26408`, `26429`, `26430`, `26432`, `26438`, `26440`, `26446`, `26447`, `26448`, `26451`, `26455`, `26457`, `26460`, `26461`, `26462`, `26467`, `26471`, `26472`, `26474`, `26476`, `26481`, `26482`, `26485`, `26490`, `26491`, `26492`, `26493`, `26494`, `26495`, `26496`, `26497`, `26814`, `26818`, `26819`, `26831`, `28182` |
| `third_party/zxing` | cl | `4242`, `4365`, `4625`, `4626`, `4668`, `4800`, `5219`, `5246` |
| the same | clang | `old-style-cast`, `unsafe-buffer-usage`, `unsafe-buffer-usage-in-libc-call`, `sign-conversion`, `missing-braces`, `double-promotion`, `shadow-uncaptured-local`, `float-conversion`, `comma`, `shorten-64-to-32`, `documentation-unknown-command`, `extra-semi-stmt`, `implicit-int-float-conversion`, `nrvo`, `implicit-int-conversion` |
| the same | gcc | `missing-braces`, `old-style-cast`, `sign-conversion`, `effc++`, `strict-overflow`, `shadow`, `conversion`, `unused-const-variable`, `double-promotion`, `arith-conversion`, `noexcept`, `nrvo` |
| the same | cl's analyzer | `6239`, `6323`, `26429`, `26440`, `26446`, `26451`, `26472`, `26473`, `26481`, `26482`, `26490`, `26493`, `26494`, `26496`, `26497`, `26814`, `28020` |
| [Probe.cpp](tests/fixtures/Probe.cpp), which misuses memory on purpose | cl's analyzer | memory is given back by hand: `26409` |

Why each stands there is said beside its name in the list. One check has an option: `cppcoreguidelines-pro-bounds-avoid-unchecked-container-access` passes over the types
whose `[]` asks by itself whether there is such a place or makes it (`std::map`, JSON, `Env["res.partner"]`, `Records[0]`, `TListView`), and stops at every other `[]`.

Everything else stops, in those places too. The build tells a place by the files a target is made of: one with any other file in it has none.
Around an `#include` the two names of gcc's stand between a push and a pop, with nothing of Strata's between them. A sum or an empty list of our own stops in
the same file too, also in a function that gcc makes into one with the library's ([warnings.test.mjs](tools/tests/warnings.test.mjs)). A file that needs `std::regex` or httplib
includes `<Strata/TextPatterns.h>` before anything else.
Two of the rows hold on a condition. Unused bytes are shown because no whole structure that has them is sent, saved or compared as bytes:
`node tools/check.mjs` stops at one (`bytes`), and [SdkMemory.h](include/Strata/sdk/SdkMemory.h) takes only what has none. How apps are written is shown because what
turns into what without a word is tested by itself ([ConversionTests.cpp](tests/models/ConversionTests.cpp)): an address is no yes, and a text no number.
A build does not show warnings inside the headers of the compiler, of Windows and of `third_party`. Those of `third_party` are read by
themselves instead, with every warning of each compiler there is, and counted by name (`node tools/outside.mjs <file>` writes each line
into the file; `node tools/check.mjs --all` does the same count): none of them stops anything (the owner, 2026-12-24).

They come by the ten thousand. `node tools/shown.mjs warnings-shown.txt cmake --build build` keeps them in that file, counts them by kind
at the end and leaves the log to what stops the build; `tools\test.ps1` and the checks on GitHub build this way. A plain
`cmake --build build` prints each where it arises.

What is still off, and why (gcc 15; clang has nothing off, and cl is asked for every number there can be):

- For the next release, by the owner's word for each by name (known since 2026-12-24, ROADMAP 860), in `third_party` alone. gcc's warnings for C, whose only code here is libharu:
  `traditional`, `traditional-conversion`, `c++-compat`, `unsuffixed-float-constants`, `missing-prototypes`, `bad-function-cast`,
  `missing-variable-declarations`, `declaration-after-statement`, `write-strings`. And in all of `third_party`: `long-long`,
  `suggest-attribute=returns_nonnull`, `trailing-whitespace=any`, `vla`. In Strata's own code these are on where they are for C++.
- For the release after base 1.6, everywhere (the owner, 2026-12-24 and 2027-01-01, ROADMAP 860): `leading-whitespace=`. It takes tabs, spaces or blanks, and
  none of them lets tabs with spaces behind them be, as `.clang-format` lines broken lines up: about 2,200 lines in 349 files.
- Three of gcc's ask for a size, from which on they speak. In Strata's own code: 1 MB for one thing (`larger-than`), 64 KB for what a
  function takes of the stack (`frame-larger-than`, `stack-usage`); in `third_party` 132,000 bytes for the last two, as one function of libharu takes 128 KB.
- `abi=` compares with an older gcc, and nothing of Strata's meets a library one built. `tools/tests/warnings.test.mjs` fails when gcc has another one that is off.

An app built on its own shows every warning and stops at none, unless `STRATA_WARNINGS_AS_ERRORS` is `ON`: whether they stop is for who writes the app to say.
Strata's own stop, built with the host and alone (`tools\test.ps1 -Cross`). `tools/noticed.mjs`, which breaks lines on purpose to see that a test notices, builds its copies
the same way and throws them away.

### Sanitizers and protections

`strata_target_flags()` in [cmake/StrataApp.cmake](cmake/StrataApp.cmake) gives the host, every app and the tests the same switches. Set with `-D`
when a build folder is made:

| Setting | Default | What it does |
| --- | --- | --- |
| `STRATA_PROTECT` | `all` | the protections below, or `none`, or a list of their names |
| `STRATA_SANITIZE` | empty | `address` (cl, clang-cl), `address;undefined` (clang-cl), and on Linux `thread` |
| `STRATA_WARNINGS_AS_ERRORS` | `ON` for the host and Strata's own apps, `OFF` for an app built on its own | a compiler warning stops the build ([Warnings](#warnings)) |

| Name | Windows switch | What it stops |
| --- | --- | --- |
| `guard` | `/guard:cf` | a call through a damaged pointer (needs `aslr`) |
| `ehcont` | `/guard:ehcont` | an exception that returns somewhere no `catch` ends (needs `guard`) |
| `cet` | `/CETCOMPAT` | a return to an address other than the caller (the processor's shadow stack) |
| `stack` | `/GS` | a function returning after a buffer on its stack was overrun |
| `sdl` | `/sdl` | unsafe C functions and uninitialised reads at compile time; with cl also a pointer used after `delete` (clang-cl has nothing for that) |
| `aslr` | `/DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT` | code at a guessable address; data run as code |
| `stl` | `_MSVC_STL_HARDENING=1` | an index or size past the end of a standard container |

On Linux the same names give `-fcf-protection` (on ARM `-mbranch-protection`) for `guard` and `cet`, `-fstack-protector-strong -fstack-clash-protection`,
`-D_FORTIFY_SOURCE=3 -ftrivial-auto-var-init=zero` for `sdl`, position-independent programs with full RELRO, and `_GLIBCXX_ASSERTIONS`; there is no `ehcont`.
A protection asked for that has no switch for the processor or the system stops the build.

A name left out is switched off, also where the compiler has it on by itself. None costs more than 5% on the million-row benchmark: build one
folder with all of them and one with a name less, and `node bench/compare.mjs <without>/strata_bench <with>/strata_bench` says for each line
how much slower the second is. A bare method call costs about half as much again with them. `node tools/check.mjs --all` proves them from the built files, and by a
program that breaks each rule and must be stopped. `tools\test.ps1 -Sanitize` runs the whole suite under the sanitizers.

**Not guarded: Spectre.** Another program on the same computer may be able to work out what a server's memory holds from how the processor runs ahead
past a check. cl's guard against it (`/Qspectre`) made reading a field a third slower and filtering records twice as slow, so it is off unless you
build Strata and its apps with `-DSTRATA_SPECTRE=ON`. Without it, run a server on a computer, or a virtual machine, that no stranger's programs share, and keep the system up to date.

### The code Strata is built on

Strata keeps in `third_party/` the libraries it compiles itself: cpp-httplib (HTTP), nlohmann/json (JSON), pugixml (XML), miniz
(compression), libHaru (PDF), ZXing-C++ (barcodes) and the Noto fonts. `third_party/pinned.json` holds each one's version, where it comes from and the SHA-256
of every file; `tools/check.mjs` ("pinned") fails when a file differs, is added or is gone. The JSON library leaves its checks out of a
finished program; `include/Strata/Json.h`, which is what `#include <json.hpp>` finds, leaves them in: a name or a place that is not there
refuses the request. The web client's packages are exact versions,
and `package-lock.json` holds where each comes from (the npm registry only) and its SHA-512; `npm ci` installs just that and refuses
anything else, and `client/.npmrc` lets no package run a script when it is installed. OpenSSL (3.2 or newer, required by the build),
libpq and ICU come from the system or the PostgreSQL package and are taken up by building again: the build says which OpenSSL it used.

Taking in a security fix:

1. Read the library's advisory and its release notes, and download the release from the address in `third_party/pinned.json`,
   checking its signature or checksum where the project publishes one.
2. Put its files in place of the old ones, keeping those named `strataOwn` (Strata's own changes) as they are, unless the fix touches them.
   In `httplib.h`, `miniz.c` and `json.hpp` those are a few places in the library's own file, each with `Strata (number)` beside it: take the new file and
   make them again there, where the release has not mended the same itself.
3. `node tools/pinned.mjs --accept <name> <version>` lists the files that changed; read their diff, then correct `versionSaid`.
4. For a client package: `npm install <package>@<version>` in `client/`, then read what changed in `package-lock.json`.
5. `node tools/check.mjs --all --cross`: the build, every test, the sanitizers and the fuzzers.

### Code style

The C++ follows the Unreal Engine coding standard: `F` for classes and structs, `T` for templates, `E` and `I` for enums and interfaces, PascalCase for functions, variables, members and
namespaces, `b` before booleans, braces on their own line around every block, tabs. Model attributes (`_name`, `_inherit`) are written as Odoo writes them, a method's body is
`Name_Implementation`, and standard C++ types, data (`"res.partner"`), JSON keys and the plain C in `Abi.h` stay as they are. `clang-format -i <files>` applies the layout.

</details>
