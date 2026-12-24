# What changed

First what to know before a server is updated, then, for whoever builds apps, what each interface added. An app runs with
the interface it was built for and every later one ([README.md](README.md), "What stays as it is").

## Updating a server of 23 December 2026 or before

Security: three faults in how the server deals with memory are mended. Update a server that people you do not trust can reach. Nothing
has to be done before or after, and apps need no change.

- **All requests together have a limit for the memory it takes to receive and to read them**: half of what the computer, or the container,
  has, and with everything else the server holds three quarters. On Linux what was freed goes back to the system. A request
  that needs more than that by itself is answered `413`: send it in smaller parts. One that comes when others hold the memory is
  answered `503` with `"busy"`: ask again a moment later. A request of up to 64 KB is never refused for this, and with 4 GB of
  memory the largest import the server takes (32 MB) still goes through.
- **A request under `/api/session`, and one to the database manager that is not a piece of a backup, is no larger than 64 KB**, from people
  who are logged in as well (`413`).
- **When the computer has no memory left, the request that wanted it is refused** and the server goes on for everybody else, in
  three places where it could end.
- **JSON that `message_send` is given as a text, or that a sign-in provider answers, nests at most 64 levels deep**, as every request does.

## Updating a server from interface 16 to 17

**Before the first start.** Stop every server of the database, not one after the other: the old version and the new one count
numbers differently, and running together they give two orders the same number. Keep a backup of the database, its files
folder and its key: once the new version has opened a database the old one refuses it, and only the backup leads back. Then
start one server, let it upgrade, and start the others when it serves. Of two that start at the same moment on a database that
is not upgraded yet one stops with an error ("Somebody else changed the same records at the same time", or another while the
database is prepared); nothing is damaged, and it starts normally when it is started again.

**What is different afterwards:**

- **Number sequences may leave gaps.** A "Standard" sequence, which is what a sequence is unless somebody chose otherwise, no longer
  makes anybody wait; a number taken by work that is then refused or cancelled is skipped for good. Whoever needs every number
  used, as the law asks of invoices in many countries, sets Implementation to "No gap" on that sequence, best before people work
  with the new version. The next number is the one it would have been. A sequence that counts down keeps its numbers as before.
- **A customer's revenue is added up when it is read**, from the orders the reader may see, and is no longer stored. It can no longer be searched
  or sorted by, in a kept search or through the API; search by the orders instead: `["order_ids.total_amount", ">=", 1000]` finds
  the customers with an order of 1,000 or more.
- **A connected mailbox sends only for the addresses its mail server is listed for.** Where a server's "Sends for" list does not hold
  a mailbox's address, letters from that mailbox are not sent any more, and say so. Add the address or its domain to
  the list, or leave the list empty. A mailbox connected with a login other than its address (including a login that is
  only a name, like `bob`) stops sending too, until an administrator names the address in full under "Sends for".
- **Keys, sessions and password links are made by logging in alone.** No app, data file or import makes or changes a row of
  `res.users.apikeys`, `res.users.session`, `res.users.passkey`, `res.users.password_link`, `res.users.agent` or `res.users.agent.app`,
  not under `Sudo()` either; it is refused with an access error. A person makes their own key under "My account" or with
  `POST /api/session/apikeys`, for an integration as the user it works for. Those there are go on working.
- **Logins that begin with `__` are the system's own.** If somebody has the login `__public__`, the new version does not start and
  names them: start the version you had, give them another login under Users, and start the new one again.
- **A request about a record of an abstract model** (`mail.thread`, `res.config.settings` and others, which only lend their fields to
  other models) is refused with status 422. Before, some such requests stopped the whole server. Only an administrator could make them,
  or an AI agent an administrator had given the app, also one that may only look. Update for this reason alone if anybody you do not fully
  trust has either. In an app's code, `Browse` on such a model gives no records.

## 17 (2026-12-20)

An empty record set stays a set of its model: `Mapped("partner_id.country_id")` of records with no partner is none of
`res.country` (`linked_cache`), and locking, adding to, writing or deleting none does nothing. Apps never guard with
`IsEmpty()`. A set of no model at all is refused with an error, never a crash.

A number field may be a total of children worked out when read: `Float("revenue").SumOf("order_ids", "total_amount")`,
`Integer("order_count").CountOf("order_ids")`. The database adds it up as the reader, so a user's total holds what they
may see. A stored value worked out from records that are not the model's own parts (through a one2many whose
children are not deleted with it, or through a many2many) is refused, with the total to use instead. The Sale app of
interface 16 had one, a customer's `revenue`: an app built for 15 or 16 that has such a value runs as it did, and
`strata apps check` and the server's start warn of it, with what to write when it is built again.

Taking records out of a list for a user (`FValue::Unlink`, `FCommand::Unlink`, `FCommand::Clear`, or a value of none) leaves
the links to records that user may not see, without a word. So does a new list (`FValue::Ids`, `FCommand::Set`): for a user who may
read nothing of the linked model it only adds. Code that means all of them writes under `Sudo()`.

A route (`Route`), a hook (`OnInstall`, `OnReady`, `OnUninstall`, `Migrate`) and a subscriber (`Subscribe`) are given as a
lambda without captures, as a method is: a named function no longer compiles (it was called through a null pointer when first
used). A route's answer the host has no memory for, or one with more than 64 headers, is a 500 and the route's work is undone
(it went out as a 200 that said less, or without its headers). An app has both when it is built again.

A background job that clashes with somebody else's change is run again at once, three times in all, before it counts as failed and
waits. A method that reaches outside the database commits that it is about to, and looks for that when it starts. A call of
JSON-RPC, a batch on `/api/rpc/atomic` and an AI agent's tool follow the same rule, as every other request did; a call that still
clashes is answered with the code -32001, and so is each call of such a batch. An import that clashes is done again whole.

`claim_job` and the calls about a document answer for a printer or a document the account may not see as for one that is not there.
A printing account works in the company of its printers: `ir.printer` refuses another one when either is chosen. A printer that is
so already stays, and receives nothing until the account works there. A Print Station page and the print helper read which printers
they have again after a refusal, so that one that was taken away does not stop the others.

`ir.printer.take_jobs` gives one document at a time, which no other station gets for two minutes. A station that says who it is
calls `claim_job`, `renew_claim` and `end_claim` instead. A Print Station page that was open during the upgrade prints the document it
had at that moment once more; load it again.

A method is given as a lambda without captures; a named function is called from one. Anything else no longer compiles.

`App.Route(prefix, ST_ROUTE_USER or ST_ROUTE_PUBLIC, handler)` answers HTTP requests itself, a user's under `/api/` beside the
server's own paths, the public's outside `/api` and `/open` as the public user (`base.user_public`, who reads only what its
rules publish, in every company). A path two apps claim is answered by neither, and a route's changes are kept only when it
answers below 400. Its `Path` holds the query string after a `?`; the route is found by the path alone, so a `?` the path itself
holds, sent as `%3F`, is no query: the handler sees it as `%3F`, and `%`, `#`, a space, a control byte and DEL of the path as
`%XX` too. The server's own paths no longer end at such a `?` either, and `Handle()` reads the query string among the request's
headers (`Server::QueryString`), where the edge writes it.

`App.OnReady(...)` runs after apps are installed or upgraded (not when a server starts); `Sha256Hex(text)` gives a digest.

Nobody but the system changes what the public user may do through its roles: giving it a role or taking one from it from
the role's side (`user_ids`), building a role it holds on another or another on one it holds (`implied_ids`,
`implied_by_ids`), deleting such a role, making, changing or deleting a line that limits its role to some companies, or
changing what such a role may do (its rules, its access rows), or linking two roles in its reach. Its contact and its
`all_companies` are kept as its other fields are, nobody gives it a password (`/api/session/password/give` answers as
for a user who is not there), and the system does not delete it either; a login that begins with `__` is the system's
own. At the end of every sync of the apps (a start, an install, an upgrade, after every hook) and of every uninstall, the
public user is put back as base ships it: found by its login if its external id is lost, made again if its row is gone,
holding `base.group_public` alone, limited nowhere, without a password; what is put back, an app's data file or hook
included, is written to the log and to a notice on Settings. What `base.group_public` is built on is left as it is, and
said in the same way. A public route's work has the time limit of a signed-in
request. A refusal at its end is a plain 409 to the stranger, its words in the log, and a public route asked for before
base made the public user is a plain 503; a clash with somebody else's work inside any app route, or when its work is
kept, has the request done again, whatever the app's handler made of it. Behind the front door a path with a space or
a control byte reaches the server as it was asked for (it was answered 502).

`IncrementDownTo(field, by, lowest)` adds to a whole-number field in one step of the database, only while the result stays
at `lowest` or above; it gives what the number was, or nothing when it would go below (nothing is changed then). For stock,
seats, numbers handed out: many at once never take more than there is. `AddTo(field, amounts)` adds to a decimal field of many
records in one step, and every amount counts; `AddByKey(keys, amounts, rows)` does so by what the records hold, and makes those
that are missing.

`LockForChange()` takes the records for this piece of work, in the order of their ids, and reads them again as they are now;
whoever else wants to change them waits until this work ends. Use it before deciding from records that many change at once
(a decision read from one record and written to another is not caught by anything else). `TakeFree(conditions)` finds records and
keeps them the same way, passing over those somebody else has; `Env.LockKey(name)` keeps a name, for what has no record yet.
`TakeNumberBeside(field)` counts beside a whole-number field, as a standard `ir.sequence` does.

What an app holds of a record is a copy of the version it read; changing or deleting from an old copy is refused as a clash,
and a request that clashes is done again at once by the server, three times at the most, then answered 409 "Clash". Apps need
do nothing for this.

The access snapshot tells apart a rule that is forbidden for roles: one held by no role but forbidden for some is written
`forbidden for [roles]` (and one removed for roles, `removed for [roles]`) instead of reading as a rule for everybody. At run
time a forbid still wins over every allow, and a company rule still holds for every user: `.Global()` on a company field with
`Strata::UserCompanies`, or `.ForbidFor({...})` for a role that must not see what another rule lets through.

A model may declare an index over several fields, or over some of its records (`Index(name, fields, among)`), a unique rule in which
an empty value counts as a value (`UniqueKey`), and the name of the field its tree goes by (`ParentName`).

## 16 (2026-12-16)

Conditions on the records a field leads to, as Odoo's `any` and `not any`: `ST_ANY` and `ST_NOT_ANY` apply to the next
condition, which names the fields of those records (`FDomain::SomeLinked("order_line", {{"price_subtotal", ST_GT, 100.0}})`,
`FDomain::NoLinked(...)`). All of it holds for one and the same record; those the user may not read do not count.

A model may keep its tree as Odoo's `_parent_store` does: `static constexpr bool _parent_store = true;` (or
`ParentStore()` when declaring by builder) gives it a `parent_path` the host writes, and `child_of` and `parent_of` read it in
one search instead of a level at a time. A user is never sent it and cannot search by it.

## 15 (2026-12-14)

The first interface that is kept: libraries built for it go on working. It holds everything apps can do today:
models, fields, methods, rules, data files, texts, services, events, settings, and the records themselves.
