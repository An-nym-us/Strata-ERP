# What changed

First what to know before a server is updated, then, for whoever builds apps, what each interface added. From interface 18 on
an app runs with the interface it was built for and every later one: [what stays as it is](docs/STABILITY.md). What each version of
Strata added, changed and took away is listed in [docs/VERSIONS.md](docs/VERSIONS.md).

## 0.9.0: updating a server of 2026-12-22 or before

- **Do not build with Microsoft's compiler 14.51 or 14.52.** They make wrong programs without a word, and the build now refuses them (README.md,
  "Microsoft's compiler"). A server or an app built with one of them is to be built again with 14.50, 14.44 or 14.38.
- **The first login needs a code.** A new database's `admin` with the password `admin` opens nothing any more, from this computer neither. The
  server writes a code on its console at each start until a password is chosen; without a console: `strata passwd admin -c strata.conf`.
  A database whose administrator has chosen a password notices nothing.
- **The database manager is reached with a key.** Its address, with a key that is new at each start, is on the console and in
  `database-manager.txt` in `data_dir`. With `proxy_from` it answers nobody unless `db_manager_everywhere = True`.
- **PostgreSQL on another computer needs a certificate that can be checked** (`db_sslmode = verify-full`, `db_sslrootcert`). A server that
  connected without one does not start until that is there, or a weaker `db_sslmode` is written in `strata.conf`; every start then warns.
- **Memory is limited unless said otherwise** (`limit_memory_mb`). The installers used to write `0`, no limit, which stays as it is and is
  warned of at every start: take the line out for the limit that suits the computer.
- **What a request may hold counts its answer too**, and all requests of a server together have a limit of their own (`limit_memory_all_mb`,
  half of the computer's memory unless said). A client that is told `503` with `"busy"` asks again a moment later. It is also told so once the
  server really holds three quarters of the computer's (or the container's) memory. On Linux what was freed goes back to the system.
- **A server that cannot take up another server's change of apps answers `503` until it can**, and does no background job meanwhile. It used to go on
  with its old classes and access rules. Put a new version's library on every server of a database before one of them upgrades (README.md).
  Every request and background job finds that out as it begins, not at the server's next look: it takes the change up first and is then done. A server whose
  apps declare other models and fields from the database's records than the one that made the change, or cannot read them, stays behind as well, and its log says why.
- **A change of apps is not taken for failed when it was saved.** Where the connection to PostgreSQL breaks just as an install, an upgrade or a removal
  is saved, the server asks on another one whether it was, and goes on with the apps the database has.
- **Work that was saved in part when another server changed the apps is not done again**: a request is answered `409`, `"SavedInPart"`, without
  `Retry-After`, and a background job ends as failed. Look at what is there before asking once more. What had saved nothing is done again by itself.
- **A record rule that forbids, and that no installed app declares, forbids every record of its model** to the roles it is on. It used to forbid none.
- **A record named several times in `"ids"` is answered once**, where it first stood.
- **A background job may use an hour of the processor's time** (`limit_time_cpu_cron`) and is stopped for good past it.
- **Inventory's locations have shorter names, as in Odoo**: "WH/Stock/Shelf 1" where it was "Physical Locations / WH / Stock / Shelf 1". A search
  kept, or a file to import, that names a location by its whole name is to be written anew.
- **A wrong password takes twice as long to refuse.** Its hash is worked out a second time before anybody is refused, and a new password's twice
  before it is kept, so that one wrong result of the computer's memory or processor locks nobody out. A right password takes as long as before.
- **A custom filter on a field that leads to other records can ask for text in their name again.** "Name contains" and "name does not contain"
  were refused by the server; a search kept that way works again as it is. "Does not contain" also finds what leads to no record. The two
  are not offered where those records have no name the person may search.
  The choices of a selection stand there with their words again.
- **The moving background of the home screen moves only where a graphics card draws it.** Without one (a remote desktop, a virtual computer) it
  kept about ten processors busy for as long as the home screen was open: there one picture of it stands still.
- **Every start warns of a PostgreSQL user who may do too much**: a superuser, one who may make roles, start programs or reach files there.
- **The certificate given on the Settings screen is shown only for the names it is made for.** Under others the server shows its own.
- **A Settings administrator no longer opens the PDF of a document that waits for a printer**, and sees only what waits for printers of their
  companies. The sender and the printing account open it as before: the account the printer had when it was sent. What waits during the
  update is of before that was kept: it is not printed, only its sender opens it, and it is to be sent again.
- **A document nobody printed for a week is deleted**, one sender has at most 25 of a printer's 50 places, and in a copied or restored database what
  waited is put aside until somebody chooses Print again.
- **On Windows the start also looks at a disk that is mounted in a folder**: a server whose program, apps, list, settings or web client lie on one where another
  account could change them, or point that folder or a link to them elsewhere, does not start until that is put right or `allow_unsafe_start` is set.
- **`strata apps check --rebuild` builds nothing where another account could change the compiler**, the linker, the build tool or another file the build folder
  names, unless `--allow-unsafe-start` is typed.
- **`strata master-password` leaves the owner, the group and the rights of `strata.conf` as they are**, and changes nothing where it may not.
- **Give the print helper an account of its own** (tools/print-helper/README.md): run as root or as an administrator it now warns. It runs from a
  whole checkout, as it uses a file of `client/src/shared` too: a copy of its folder alone no longer starts.
- **On an encrypted connection a request has a set time to arrive, however it is cut up.** 20 seconds at the most for the handshake with the head of the first
  request, for each head after it, and for a body of up to 64 KB, 3 minutes for a large form of somebody not logged in; a larger body keeps its
  pace of 120 KB a minute, and each encrypted piece of it (16 KB) has a minute. A line of 4 KB a second passes as before.
- **Bringing a backup back takes three days at the most** (`limit_time_restore`; `0` for no limit, as before), and the user it is brought back as should write nothing in
  PostgreSQL's own log: `alter role strata_restore set log_min_messages = 'fatal'`, once, as a superuser. Without it the log warns before each restore.
- **With `dbfilter`, `limit_memory_all_mb` is never exceeded by the databases together**: every server's part shrinks when a database is made, where each kept
  what it had when it started, and is no longer 64 MB at the least. With many databases on a small computer raise the setting: the log says when.
- **A backup that could not be read whole is refused**, while it is made and while it is brought back: one of a file that was cut short, or of a disk
  with read errors, used to look like any other. Make a new one of a database whose last backup was made while its disk had errors.
- **A whole number above 9223372036854775807 in a request is refused** (`400`; `422` where a session's companies are chosen), as a value and as an id.
  It used to be taken for a negative one.
- **A file asked for in more than 16 pieces at once is sent whole.** One piece, as browsers ask for, or a few are sent as asked.
- **Files leave half a gigabyte of the disk free** (`files_free_mb`): with less than that none is added, where the disk could be filled to its end before.
  `files_most_mb` limits what the files of one database may have together; it is off unless set. Of it one person may have a quarter in files that
  no record has yet, so a single file is no larger than that either.
- **A piece of a file is 256 KB at the least**, but for the last one: a program of your own that sends smaller ones is told `400`. The web client never did.
- **`strata.apps.…` in the system parameters is written by `strata apps check` and the Apps screen alone**, as `database.…` is by Strata itself: whoever
  administers a database cannot change by hand which of its apps run.
- **An all-or-nothing batch (`/api/rpc/atomic`) may last ten minutes** (`limit_time_batch`), all its calls together; past that it is stopped and nothing of it is
  kept. A program that sends longer ones sends them in parts, or the setting is raised.
- **Files imported at the same moment that name the same external ids are done one after the other**, so that each finds what the one before it made.
  An import that keeps nothing, inside such a batch, takes back only its own work and not the calls before it.
- **What keeps a record from being deleted is said only to who may know of it.** To others the refusal is the one a record rule gives
  ("... does not exist, or you may not delete it", status 403); it used to say "it is still in use", which told that something hidden is there.
- New: `public_demo`, for a server whose administrator's login is given to strangers (README.md, "A public demo"); with it `demo_disk_mb`
  and `limit_time_request`.
- **A request may last an hour** (`limit_time_request`), all the calls it brings together; it had no limit before. `0` is none, as before. Background
  jobs, and installing or upgrading apps, are not held to it.
- **Reading a file into rows (`POST /api/sheets/read`) is for whoever may import** (`base.group_allow_import`), as the import screen always was, and one
  file is read at a time: more wait, and are told `503`, `"busy"`, after a minute.
- **Behind a front door (`dbfilter`) a request ends when its browser goes away**, where a server without one ended it already: waiting for a turn, and between
  the pieces of a long answer. A program that closes its side of the connection before it has read the answer gets none.

- **What a request takes to read is counted by what it is made of, for every address**, `/api/session` too, where it was not counted at all: one past
  `limit_memory_mb` is told `413` and to send it in smaller parts, where it used to be told `422`. A request to `/api/session`, or JSON to the database
  manager, is no larger than 64 KB.
- **A search counts what it finds while it finds it**, toward `limit_memory_mb`. It still returns any number of records; one that would hold more than
  the limit is told so while the database is still answering, and no longer after everything was read. The same for the records a `child_of` finds
  each time it stands in one search, for moving a branch of a tree, and for every text a grouping reads.
- **The conditions of a search follow at most 1,000 links to other records** (`partner_id.name`, `tag_ids`, `any`): a condition that goes over two
  links counts twice, a list of values is one condition. Its 5,000 conditions in all are as before.
- **A text for emails that comes out longer than 1 MB is not sent**, however short it is written: whoever writes the letter is told, and the text's
  example says so. A letter that would go by itself does not go.
- **The inbox and the activities in the top bar show the first 1,000 bytes of a long text** (message, summary, name of a record, of a person or of a
  kind of activity) and the people named in what they show; the record shows all of it.
- **An answer to a page opened from an email is 64 KB at the most** (`/open/`, status 413). The comment it may bring is a fraction of that.
- **Menu entries deeper than ten levels are not shown.** An action offers each kind of view once and none there is not, and a domain or context
  longer than 64 KB reaches the client as text alone.
- **A background import or export counts the request it was started with**, as that request itself was counted, and gives up at once when it is too large.
- **Printing, exporting and importing count all the memory they take** against `limit_memory_mb`, before they take it, and what is past it is refused in plain
  words. An export needs less than it did: its rows are written and packed one record after the other. With the limit at 1024 a print of some hundred
  pages and an import of a million ordinary cells go through as before.
- **What is too long for the paper is cut**: a company's name, tagline or address longer than the head of a page, and a title, label or addressee longer than
  a page. A picture larger than it is printed (2000 points across, 400 down) is reduced to that, so that the file is smaller; it looks the same.
- **Changes to a view keep to a view's limits after each of them**, not only once all are made, and an XPath counts for more of what they may cost
  together. A few forms are no longer run, and say so when the app is installed or the view is saved: in a condition a `|` (write `or`), two sets
  of attributes or children compared with each other, and `contains`, `translate`, `substring-before` or `substring-after` with something else than
  a text in quotes to look for. Every function within a condition counts as one more pass over the view. No app that comes with Strata uses one.
- **Moving an element into itself, or into the place of itself that is replaced, is refused**; the first did nothing, the second lost the element.
- **Some texts have a longest length when they are written**: a page's name 1,000 bytes; a company's tagline 1,000 and its footer 4,000; the kinds
  of view of a window action 200, its conditions and its context 32 KB each; the name of a saved filter 1,000, its context and its order
  32 KB each. What a database holds already that is longer is read as before. It has to be shortened when it is next changed, or when a text named
  beside it here is: a page's description and picture go with its name, a company's footer with its tagline.
- **`web.base.url` counts for the website only as an address of at most 300 letters that begins with `http://` or `https://`.** With anything else the pages name
  no address of their own and there is no sitemap, as when it is empty.
- **A page of the website has at most 5,000 lines and cells in its lists and tables together**, and an arrangement of a screen or a page 150,000 commas and
  opening brackets. A page that has more is shown as before, and has to be cut when it is next changed.
- **A filter made in Studio has 200 rules together with those about linked records**, and the way to a field 200 letters.
- **What a request or a background job takes of the computer's memory counts whole**, not only its records and its answer: also the lists an app makes, a
  spreadsheet or a PDF while it is made. It may take twice `limit_memory_mb` and 16 MB; more is refused in words (`422`, or `503` when all
  requests together hold too much), and the server goes on. Unless said that is a gigabyte or more, on a small computer half of its memory: a server with a `limit_memory_mb` of its
  own that prints or exports very much at once may have to raise it.
- **On Windows, build your own apps anew to have their memory counted** (`strata_add_app` does the rest). A library built before goes on as it did,
  and what it takes for itself is not counted. On Linux every app counts, as it is; build your own anew there too: one built before this version
  that is refused memory while it clears JSON away (`json.hpp`) ends the server.
  a page. A PNG with more points than are printed (2000 across, 400 down) is reduced to that, so that the file is smaller; it looks
  the same. A JPEG stays as large as it is.
- **A list and a board follow what is typed in the search field**, a moment after the last letter and without Enter. The address, kept searches and links
  hold what was chosen from the lines under the field, as before.
- **The counter of a list takes places**: a click on "1-80" and "100-500" typed there shows those records of all the list finds. What is picked with the
  box over the column, deleted or exported is then those shown and no other.

## What an upgrade leaves alone (2026-12-30)

- **What a person has changed in a record that an app's data file made stays as it is at every upgrade**: a currency, a text for emails, working hours, a
  sequence, the first company. It used to be written over. Screens, menus, actions, jobs, rights and roles go on following the program. The first
  start with this version finds what was changed before by who wrote to the record last, and the log says how many there are.
- **A field that every record leaves empty is no longer taken for a new one**: an upgrade used to give all of them its default.
- **An upgrade adds no line of a list a second time** (the hours of a working week).
- **What moves from one app to another is there once and is seen by whoever saw it**, also where the app it leaves is switched off. A record rule
  says so in the code: `Rule(...).Formerly("purchase.its_key")`, or `RuleFormerly("key", "purchase.its_key")` for a model that is declared without a class.
- **Rules that people added to a warehouse's routes, or changed, stay** when Inventory or Purchase is upgraded.
- **A new name or other steps of a warehouse leave the rest of its routes alone** too: rules it no longer uses are archived, not deleted.
- On the form of a sales order the group `customer` is called `order`, as it was in the version before; the totals stand in `amounts`.
- For whoever builds apps: samples that people may delete are made in an `App.OnInstall` hook and not by a data file, which would make them again.

## Copies and prices (2026-12-31)

- **A copied record has its pictures and files too**, each a file of its own with the same bytes, which are stored once. What whoever copies may not see
  stays behind, and the copy an AI agent makes has none. An app that wants a field left out says `Image("photo").Copy(false)`; one built before goes
  on leaving its files out until it is built again.
- **A price of a vendor says from how much and what it costs behind the vendor's name** where one is chosen: "Acme (10 Dozen - $ 5.00)".
- **`and_domain` on a `<field>` that links to records** narrows what it offers beside what the app asks (README.md, "Views, actions and menus").
- **What a view says of its list, links and board is obeyed**: `default_order`, `default_group_by`, `avg`, `width`, `duplicate`, `can_open`, `precision`, `no_open`, `search_threshold` and
  `placeholder_field` (README.md, "Views, actions and menus"). Lists of stock moves and of packages begin with the newest, as their views always said, and the word of a total stands before its number. A line of a form
  whose list marks a column as required holds up saving while that is empty.
- **More ways to draw a field, as Odoo has them** (README.md, "Views, actions and menus"): addresses that open, copying, switches, percentages, bars, days in stretches, choices in sight, the size of a picture and the
  ribbon of a form. Amounts of money show the sign of their currency. Conditions of a view know `uid`, `today` and `now`.
- **An app whose view says one of these wrong is refused when it is installed or upgraded**, with the attribute named.
- **`Base::PictureToShow(file, most)`** gives a picture for people who are not logged in, without the notes inside it: where and when a photograph was
  taken, by whom and with what.
- **`Base::Follow`**: an app is told of new, changed and deleted records of models it names while the server runs (README.md, "When something
  changes").
- An order that names a product which has got choices since is not confirmed before one of its kinds is chosen.

## Data files (2026-12-25)

- `search="..."`, with `model=` and `use=`, and `file="..."` work in a `<field>` as in Odoo; both were refused before (README.md, "Data files").
  `"files"` in `app.json` lists the files that travel in the library for it. Nothing of the interface changed, and no app has to be built again.
- `type="base64"` on a binary field is read as base64. The letters themselves were kept as the bytes before.
- An app whose picture in `static/` changed is brought up to date at the next start, as one whose data file changed.

## Upgrades that change or drop a field (2026-12-25)

- **A field may change its type, and nothing saved is lost.** The values are carried over where every one of them fits exactly; otherwise the upgrade is refused,
  with the field, how many records and the id of one, and the app stays at its version. The same goes for a shorter text, a choice that is gone and a link to another
  model. Before, the column kept its old type, and what did not fit read as empty (README.md, "Upgrades").
- **What an app no longer has a field or model for stays until somebody deletes it**: "Kept data" on the Apps screen, for whoever holds Settings.
  The first start with this version also lists what earlier versions of the apps left. Uninstalling an app deletes it too.
- **An app whose field had changed its type before may not start with this version** when a value does not fit. The refusal names the field and one record.

## Updating a server from before 23 December 2026: what it may load

The interface for apps is the same 17. A server is stricter about the code it runs, and **does not start as before** until this is done
([README.md](README.md#what-a-server-may-load), "What a server may load"):

- **Apps are loaded from a list.** Run `strata apps allow -c strata.conf` once, and again after every new version of an app. Without the list no app is loaded,
  and a database that has apps does not open; nothing in it is changed by that.
- **An unsafe start is refused**: as root or an administrator, or where an ordinary account, the server's own too, could change the program, the apps, the list,
  strata.conf or the web client. The server says what is wrong. `allow_unsafe_start = True` starts it all the same, on a computer only you use.
- **Backups need `pg_path` as a whole path.** `pg_dump` and `pg_restore` are no longer looked for in PATH.
- `strata list`, `describe`, `gather` and `apps check` load what the list allows (`-c`, `--apps-allowed`), or everything in a folder with `--apps-trust-folder`.
- **Stop every server of a database before the first one of this version starts.** The names that keep two pieces of work apart
  (`LockKey`, `AddByKey`, the moves in a tree) are now each schema's own, so a server of the version before and one of this
  version do not wait for each other.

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
  `POST /api/session/apikeys`, for an integration as the user it works for. Those there are go on working. Nor does any role let a
  request change or delete them, or two-factor logins, the login history and what AI agents did: only the login code does.
- **Logins that begin with `__` are the system's own.** If somebody has the login `__public__`, the new version does not start and
  names them: start the version you had, give them another login under Users, and start the new one again.
- **A request about a record of an abstract model** (`mail.thread`, `res.config.settings` and others, which only lend their fields to
  other models) is refused with status 422. Before, some such requests stopped the whole server. Only an administrator could make them,
  or an AI agent an administrator had given the app, also one that may only look. Update for this reason alone if anybody you do not fully
  trust has either. In an app's code, `Browse` on such a model gives no records.

## 0.9.0, not published yet: what an update changes (2026-12-27)

What is new in Strata and its own apps, first what an update changes:

- **Sales needs Inventory now.** Where Sales is installed the update installs Inventory with it, and every company gets a first warehouse. A confirmed
  order makes its delivery. Orders confirmed before the update get none by themselves.
- **Inventory insists on less**, as in Odoo: goods an inspection does not reject go on as accepted (the button Accept All is gone); a new warehouse no longer asks for a package on every packed line ("Must Be Packed" on the operation type does, and stays on where it was); a package may be opened at the door; a confirmed line that no other step goes on with can be deleted.
- **A delivery or a receipt in several steps goes one step at a time**, as in Odoo since 18: the pack is made once the pick is done, the delivery once the
  pack is. It used to make all of them at once. Transfers that are open at the update keep their steps.
- **Goods that arrive are held for the deliveries that wait for them**, first come first served, and a delivery made to order waits for its own goods and
  takes none from the shelf.
- **A confirmed order is cancelled, not deleted**, and a line of it is set to 0.
- **A company with records of its own is archived, not deleted**: its contacts and records would otherwise become every company's.
- **An update goes through a large table in parts of 10,000 records**, so a table may be larger than the memory. It is still one step that is kept
  whole or not at all: keep the server for itself meanwhile. What an update fills in for old records leaves no notes on them.
- **Reordering rules are looked at as soon as goods are asked for**, not only once a day.
- **A customer's credit limit warns and never refuses.** It is off until the company switches it on, and 0 is no limit. A quotation warns when what the
  customer confirmed and was not invoiced for goes above the limit with it, their whole company taken together. Each company has its own limit for a
  customer; who has none follows the default of the settings. Only Sales administrators see and change limits (before, whoever could change the contact).
- **An order starts in its salesperson's own warehouse** where they have one. The dates and addresses of its open deliveries follow the order, and
  changed quantities and prices of a confirmed order are written down beside it.
- **Several batches can be merged into one.** The first keeps its number.
- **A wave is a pick round over chosen lines**: "Goods to Pick" lists what is held for transfers, and "Add to Wave" puts lines of several of them on
  one round. Of a transfer that moves more, only those go, on a transfer of their own. An operation type can make waves by itself, by product,
  product category, location or day.
- **Inventory's menus are fewer, and each thing has one place.** What had a menu of its own is a button where it is needed: "Count Now" above Counts,
  "Goods to Pick" above Batch Transfers, "At a Date" above Stock on Hand. Stock by Product is the list of products (Incoming and Outgoing are columns to
  switch on), the forecast is behind a product's Forecasted, a rule stands in its route, a unit in its kind, and Move History has the chart of Moves
  Analysis. A bookmark of a list that went opens nothing. A product has one page, Inventory, for all about storing and moving it.
  On a transfer, the packages moved whole are chosen on the page Packing, and the batch it is in stands under Additional Info.
  Putting packages into a bigger one is called Nest; Put in Pack is for goods.
- **A lot, a serial number or an expiration date is asked for only of products that have them.** On a transfer, a count, a correction, a scrap and
  "Update Quantity" the others show no such field, and a column no line needs is not there.
- **A transfer has buttons for its scrap, returns, corrections and backorders only once it has some.** Scrapping is in its gear menu, and under Operations. `hide_empty="1"` on any
  button that counts records leaves it out while there are none.
- **Settings: printers and home screen pictures are pages of General Settings** (Printers in the list on the left, the pictures under Home screen), and
  no longer entries of the menu on top. An entry of that menu that is a button, such as Studio, is as wide as its words.
- **A button that counts records and finds none stands behind "More"**, on every form; on a phone it is the last of the row.
- **On a round more can be picked than was asked for**, and the goods can be said to come from another shelf. As on a transfer, what the shelf does not have can be typed but is not held, and does not go out.
- **A batch's day can be typed**, for all its transfers, and goods can be packed into several new packages of one size.
- **A cancelled order set back to a draft may ask for less than was delivered or received**: confirmed again, the difference is brought back. A placed
  purchase may be lowered below what came; nothing is sent back by itself. Goods a customer adds to a return come off the order.
- **Packages can stand in packages**, one transfer can be split into two, and alike lines of a transfer become one.
- **A sales order has a promised day, a shipping policy and a lock.** A quotation can be marked as sent and expires after the company's days; an expired
  one can still be confirmed. Deliveries are planned the company's days in hand before the promised day. A line may name routes of its own.
- **A delivery is in the product's own unit**, whatever unit the order's line is in.
- **A purchase above the company's amount waits for approval** by a Purchase administrator, once the company switches that on.
- **A vendor can be reminded by email** some days before their goods are expected, once the company switches that on and the vendor is set to it. An order
  the vendor acknowledged reminds nobody.
- **The products of an order can be chosen from their cards**: the button Catalog shows them with what one costs there, and a press puts one more on the
  order. A board does so for any model that has `catalog_cards` and `catalog_put`: `<kanban catalog_of="sale.order">` (`<stock/ProductCatalog.h>`).
- **Goods of one line that are put on several shelves go on by the rule of their own shelf**, each with a step of its own, and those of a shelf no rule
  names stay there. A kind of package may bring routes too (a route's "Selectable on Package Types"): what is in such a package goes its way.
- **Purchase agreements**, an app of their own: a blanket order holds a vendor's prices for a period, and says how much of it was ordered; a template
  begins a request with its lines.
- **Labels** for products, for what a transfer moves, for lots, locations and packages, on a roll or on sheets, with their barcode: Print Labels in the
  menu of a product or a transfer. Transfers, returns and packages have their number as a barcode on paper.
- **Requests to one vendor can be merged by hand**, and a vendor's contact says how much of what they were to deliver came by the promised day.
- **Each vendor says which needs share one request**: on order, daily, weekly or always. On order is the default: what a sales order waits for is now
  asked for with that order alone, where it used to join the vendor's one draft.
- **A reordering rule** may name a vendor's price and a multiple, a manual one may be snoozed and given a number by hand, and Replenish on a product
  orders without a rule. What a rule orders is rounded up to whole ones of the unit its vendor sells in. A rule may have a route of its own, and looks
  as many days ahead as the company says, a year to begin with.
- **A reordering rule may be for one location**: a shelf has a least and a most of its own, and what is ordered for it is brought there. Locations
  with "Replenish Location" ticked are looked at by themselves, beside the stock of the whole warehouse. "Step Days" on operation types did nothing
  and is gone.
- **The Replenishment menu shows what runs short by itself**: opening it makes a manual rule for every product a warehouse would lack, and takes it away
  once nothing is lacking. A company may say how many days its requests wait before they are confirmed.
- **A confirmed sales order is not confirmed a second time**: it says so instead.
- **What was delivered or received of a service is typed**; goods are counted from their transfers.
- **A person's columns, kept filters and their defaults** are each person's own; a default filter counts for one company.
- **A quotation or a purchase order goes out by one button**, Send by Email, with its PDF. A draft counts as sent then, and is a draft again when the
  letter is taken back in time.
- **Discounts**, once Settings > Sales switches them on: a percentage on every line of a sales order, and a window that takes a percentage or an amount off
  the whole order.
- **An order line may ask for less than nothing**: on a sales order the customer brings the goods back, by the operation deliveries go back with; on a
  purchase order the vendor is sent them. What is raised, lowered or turned around later is followed, and the order says pending until it is done.
- **A reordering rule says by which day to order**: as long before the goods run below the minimum as they take to come (a column to switch on).
- **A reordering rule suggests its minimum and maximum**: "Suggest Limits" looks at how much customers take in a day over a
  period, says for how many days the minimum lasts, and gives the rule the limits that follow.
- **Price lists**, once Settings > Sales switches them on: prices by product, category, quantity and period, fixed or worked out from the sales price
  or from another list, in any currency. A customer has a list of their own for each company, else the first for their country. An order says which
  one it goes by: choosing another prices its products anew when it is saved, and once it is confirmed the list stays. Whoever sells reads the lists;
  Sales administrators change them. Orders in other currencies are added up in the company's own.
- **A line of a confirmed order may sell another product** while nothing of it is under way; the other one is delivered then.
- **A product's form leads to its reordering rules**, and Automate lets a manual rule order now and by itself from then on.
- **The Sales menu is laid out anew**: quotations, orders and customers under Orders, then products, and for Sales administrators the report.
- **A list's own buttons stand beside its title** while records are picked, no longer inside the gear (on a phone they stay there). Text typed into the
  search bar is also looked for in the first field of the screen's search when that is a link, such as the product of moved goods.
- **An administrator changes a screen's XML in the browser**, in debug mode. The change is tried before it is kept, stands beside the app's own view and
  stays through updates. `strata views` lists such changes, and `--take-back` takes them back should one keep people out. A public demo refuses them.
- **What an unsorted letter quotes is asked for by another name**: `mail.received.quoted`, given only to who may read the record it answers. The field
  `mail.received.earlier` is told to nobody any more. The method `res.partner.sale_default_credit` is gone; a customer without a limit follows the setting.
- **Settings > Emails says how email stands**: which server or sender is missing, a letter to try it with, and what waits or failed and why. A record says
  why nobody can be written to from it.

## 20, not published yet (2027-01-02)

**Before an app uses it: upgrade every server of the database first.** The models and fields of a database can now change while its servers
work. Each server of this build lets go of them for that moment; one of a build before it does not, and could go on for up to half a minute
with the ones of before.

An app built for 18 or 19 goes on working. New for whoever builds apps:

- `App.RouteThatChangesClasses(prefix, Before, After)`: an administrator publishes what an app declares out of its records (`DeclareFromRecords`),
  and the models and fields are there in the answer to that request, on every server and without a restart, or nothing at all has happened.
  `Before` writes the rows and sets a status below 400; the host tries it first and takes that back, so it runs more than once and does nothing
  outside the database. `After`, which may be left out, works with the new models in the same transaction. Neither may commit. The route is for `POST` and
  administrators; for everybody else, and for an AI agent, it is not there.
- What does not fit is refused with the reason, and so is more than 20,000 values written into records that are there. Everybody waits while the models
  change, for a minute at the most; where others do not let go of them in time the answer is `503` with `Retry-After`. It is tried once in five
  seconds and 60 times in an hour at the most, for the whole database: `429` with `Retry-After` beyond that.
- `Env.ChangeClassesAfterThis(path, body)`: a background job calls such a route once the work at hand is saved, for more records than a request may fill. It
  is for administrators, works with the person's own rights and companies, and is done once. What is refused with 400 to 499 is not tried again.
- Open screens notice that the models are others, whichever way they changed: what is shown is asked for again, and nothing typed is lost.

## 19 (2026-12-27)

An app built for 18 goes on working. New for whoever builds apps:

- `DependsOnModels({"stock.quant", "stock.move"})` beside `Compute(...)`: the field adds up records that no field of its own leads to. It is worked out
  again whenever a record of those models is made, changed or deleted. For fields that are not stored.
- `DependsContext` and `DependsOnModels` stand on a field of a model others delegate to as well, such as a contact's: the users read it through the contact,
  and see the value of the company at work. Until now an app that said so was refused at start.
- `_insiders_only = FInsidersOnly{"kind=note"}`: the records this holds for are kept from people outside, such as portal users.
- `AfterChange`: whoever follows a change is told once a value being worked out is there, not in the middle of it, where it still read as empty.
- **An app that brings a new field with a default raises its version**: the default is written for the records there are when the version rises.
- `Env.DeclaredField(model, field)` and `Env.DeclaredModel(model)` say how a field and a model are declared, to whoever the environment works for: what is
  hidden from them gives no value, as what was never declared.
- `App.DeclareFromRecords(...)`: an app declares models and fields that people made in a database, out of its own records (README, "App dependencies").
  `Env.LeftOutOf(app)` tells administrators what of it does not fit, and why. **An app built for 19 before these came has to be built again.**
- What an app is given to define itself with is good until its definition returns, and on that thread: a call with it afterwards does nothing and is told in the
  server's log. It used to change the running app, or to end the server.
- `_rec_name` may name a link: the record has the name of what it leads to, as a stock line that of its product. Names that lead back to where they began are refused.
- A link to `res.company` refuses the deletion of its company, unless `OnDelete` says otherwise.
- A condition, a domain or a context may name a field the view does not show: the screen reads it all the same, as in Odoo. It used to count as empty without a word.
- What a link field's `.Domain(…)` rules out is no longer offered on screens, unless the view gives a domain of its own; it used to be refused only when saved.
- `formerly="other.x"` on a `<record>` or a `<menuitem>` of a data file: a record that moves from one app to one it builds on stays the same record.
- In views: `optional="show"` and `"hide"` for columns, `invisible` on a list's cell, `create`, `edit` and `delete` on a list inside a form, and
  `widget="handle"` to drag its rows into order. In printed documents `hide_empty="1"` leaves out a column of numbers that has none. `widget="radio"` shows
  every choice of a selection as a button. A smart button stands on a form for every model that links to it.
- A button in the `<header>` of a list or a board with `type="action"` and `display="always"` stands above it whether records are picked or not, as in Odoo.
- `<button type="action" name="ir.actions.server,12"/>` runs a kept server action, named by its number or its external name: in a form, over and in the rows of a list or of lines, and on a board's
  card. It is there for whoever may run the action, and runs with their rights ([docs/VIEWS.md](docs/VIEWS.md)). A view that names none, or one for another model, is refused when it is saved.
- **Buttons among the columns of a list and of lines are drawn**, each row's own. Until now a `<button>` there was left out without a word, so an app that has one shows it now.
- `invisible` of a button in the `<header>` of a list is obeyed, as far as it asks for no record. It was not read before. A button on a board's card shows its `icon` and its `help`.
- `counts="1"` on a button of the button box that opens a window: it shows how many records the window has for this record, up to 10,000.
- In printed documents: `widget="barcode"` draws a text as an EAN or a Code 128, a `<field>` may be one of a linked record (`product_id.barcode`), and
  `<document labels="4x12" paper="57x32" copies="quantity">` prints labels, each record as often as its whole number says. `<button type="print">` prints
  the form's record, or the records one of its fields lists.
- An app may have menus and windows shown otherwise without writing to the rows of the app that ships them: it overrides `_menu_looks` of `ir.ui.menu`
  and `_window_looks` of `ir.actions.act_window`. Nobody gets an entry, a window or a record by it that is not for them (README.md, "Views, actions and menus"). As shipped nothing changes.
- `web_icon="sale,static/icon.svg,#1d7a5f"`: the drawing is given this colour wherever it says `currentColor`.

## 18 (2026-12-25)

- **Every app has to be rebuilt.** This Strata takes only apps built for interface 18: a library built for 15, 16 or 17 is refused when it is mounted, with
  the words that it has to be rebuilt, and a database that has it installed does not open until the new library is there or the app is switched off
  (`strata apps check --off <app>`). From the release of 18 on what is built once goes on working.
- For apps, once they are built again: a key's `Name` and `Id` (`Base::Create.Id`, `CreditLimit.Name`) are gone. A key is handed to what needs it, and
  `Text` is what it is called.
- `EnsureOne()` refuses when there is not exactly one record, and gives nothing back any more. Write `Order.EnsureOne();` in a line of its own and go on
  with `Order`.

## 0.9.0, not published yet: what else changed since interface 17

- **What stays as it is, is written down** ([docs/STABILITY.md](docs/STABILITY.md)), and Strata has a version of its own from here on:
  `strata --version`, `"version"` in `GET /api`, and About Strata in the menu under your name. What is said to go is warned of: programs in a
  header `Warning`, the operator in a notice, whoever starts the server for a setting, and `strata apps check` for apps.
- **Two methods of the mail app take something else.** `mail.notification.mark_read` takes the entry's number as an argument, and no record: nobody
  may read an entry as a record, so it could not be named as one. `mail.mailbox.connect_mailbox` takes as a fifth argument the host of the server, as
  `own_mailbox` gives it ("host"): a password goes to no server but the one the person saw.
- `GET /api/debug/view` was never answered, and is off the list of addresses. An app built anew has another fingerprint when it has headers in
  subfolders: they count now, so that an app beside it built with the older ones is warned of.
- **Strata connects to no address inside on a record's word.** A mail server, a mailbox or a sign-in provider that is this computer, or in a network
  one of its interfaces is on (a public one too), is refused until `mail_inside_addresses` in the settings file names it. The first start after the
  update writes a line to the log for each server in use that has to be named (`strata: no connection to ...`). A server behind a translating router or in a
  Docker container names its own public address under `mail_refused_addresses`. `mail_connections = False` ends all connections people name.
- **Kept mail passwords and what providers permitted are sealed anew at the first start**, which needs the key: `strata passwd` and every other command
  that opens the database takes the same `--secrets` or settings file as the server, and changes nothing when the key is not there or opens none of it
  (that of another server). When some of it opens, what does not is named in the log and has to be given again; whose own mailbox it is reads that in
  their preferences.
- **An upgrade leaves the addresses of a mail provider that has a client ID alone** (the sign-in page, the address for permissions and its mail
  servers), so that a tenant written into them stays. The rest of the app's own providers is loaded again as before.
- **From people nobody here knows at most 100 letters go on records by themselves within two hours**, or as many megabytes as `mail.tray_megabytes`
  says; what comes after waits under Emails to Sort. From everybody together it is 2000 letters, and 4 gigabytes or that setting where it is more. A
  message on a record is 1 MB long at the most.
- **What an email to sort quotes below its own words is shown only to those who may read the record it answers**, and so is the file with the whole
  letter. Put on another record by somebody who may not, the email goes there without either; both are then in the mailbox alone. A file of a
  whole letter that waited before the update stays with that email until it is sorted or cleared.
- **What a phone makes its two-factor codes from is sealed in the database**, those there are at the first start. A backup brought back without its
  `secrets.key` lets people in with their backup codes, or after `strata passwd <login> --two-factor-off`; stop every server of the version before first.
- **Every server of a database needs the same `secrets.key`**, and one that has another says so in its log at each start and in Settings, Notices. A
  certificate given on the Settings screen is no longer replaced by a server that cannot open its key.
- A password in `--db` on the command line is warned of: whoever lists the programs of the computer reads it. `db_password` or `PGPASSWORD` keep it.
- The log says which rule of the database a value broke, and no longer the value. On Linux a crash leaves no copy of the server's memory,
  also where a program collects crashes (apport, systemd-coredump). Nobody but root can look into the running server any more: a debugger, `strace -p` and
  `/proc/<pid>/environ` need root now, also from the server's own account.
- **On Windows a crash leaves none either, and no entry in the Application log**: Windows writes no report of it any more, as such a report holds
  pieces of the memory, and with them what is kept secret there. What is left is the server's exit code and Strata's own report in the `crashes`
  folder of its files, which the next start shows as a notice. Whoever watches the Application log for `strata.exe` watches these instead.
- **What is saved is worked out from what counts at that moment.** Somebody who adds a line to an order while another does the same, or saves a record
  linked to one that is just being changed, gets the total and the copied values of both changes; the request is done again when it has to be.
- **The notice of a crash is there now.** The next start was to show one under Settings, Notices, and never did: the log said that it "could not be
  written down". The reports themselves were kept, and sent where `sentry_dsn` says.
- **A server that ended without being able to write anything down is told of too**: when it was ended from outside, the computer went down, or the system
  ended it at once because its memory was broken. The notice says when that server had begun, as nobody knows when it ended. It comes after a kill or a power cut as well. The front door of many databases keeps
  crash reports too now and says them in its log, and a server without a files folder writes its crash there. A crash while a server loads its apps or
  opens its database, and one of a stack that is used up in any of the server's threads are written down as others are.
- For apps: an address is no value. `Order.Ready = "no"`, a pointer given as a value and `nullptr` as a text used to compile, as a yes or as a read
  of nothing that stops the server; they do not compile any more. A text, a number, a yes or no and a record are taken as before.
- For apps: the JSON library (`#include <json.hpp>`) keeps its checks in a finished program. Asking a constant value for a name it does not
  have, or a list for a place past its end, read stray memory or stopped the server; it throws `nlohmann::json::out_of_range` now, and the
  request is refused. An app that was built before has the library as it was and gets this when it is built again. Include
  `<json.hpp>`, never `nlohmann/json.hpp`, which has none of them.
- For apps: while an app's data files are loaded, the context holds `loading_data`.
- **A sequence gives its numbers to code alone.** `next_by_id` and `next_by_code` of `ir.sequence` are refused from outside, on a button and in an action
  ("Call a Method"): each number taken without work that uses it left a gap. What a program from outside makes gets its number by being made.
  An app calls them as before.
- For apps, once they are built anew: `Records[Index]`, a recordset's iterator and `FValue::IdAt(Index)` refuse a place behind the end, in words
  ("place 3 was asked of a list of 3, whose places start at 0"). Until now they read the memory behind the list. `HasField` of a reference that
  names no record is an error, as every other question to it.
- For apps, once they are built anew, and only seen by who looks for it: `A.X = B.X` gives back the field itself, no longer a const one. What takes
  a text takes it as `const std::string_view&`: a call is written as before, a pointer to such a function has another type. A member that
  `STRATA_METHOD` and its kin declare beside the method ends with the number of its line. A model class may begin with
  `STRATA_MODEL_CLASS(FMine)`, which says that nobody copies it; one that leaves the line out works the same.
- **An error that was passed over is told or stands in the log now.** A server without any such trouble gives the same answers as before. Told:
  a context value that could not be looked up as the connection was lost (it read as "not there", and a company chosen as none);
  the question before saving whether somebody loses their own rights, when it could not be answered (it read as "no"); a certificate whose
  dates cannot be read (it had a made-up date); a counter that could not be made, with PostgreSQL's reason instead of "it is missing".
  In the log: a name of a record that could not be made (the link has none, as before), a crash report that is damaged, a folder of the
  database manager that could not be cleared away, whatever goes wrong while something ends, and an app's line in full, also behind a zero byte.
- **A trouble in one thread of the server no longer ends the server.** What plans jobs, does them, says that they live, tells the other servers, reports to
  the monitor or asks for certificates begins anew after a second, later after up to thirty, and leaves a crash report. When the thread that answers
  requests meets one, the server ends with an error, as before, and leaves a crash report too. A request that is refused in the middle of a
  long answer or of the database manager's work ends that answer or that work.
- **A mail provider's next permission is asked for only where it can be saved.** Asked for inside a piece of work that is saved as a whole, as an AI
  agent's, the letter waits for Strata's own next try; the permission used to be renewed there and could be lost with that work. One that the database
  refuses is written again up to three times within five seconds.
- After a broken connection to a mailbox every connection kept open for new letters is opened anew, and a connection to any mail server is
  closed without waiting for its farewell. A connection that is refused at once is an error at once, not after the wait.
- For apps: a model names the methods only code calls with `_code_methods = "a, b"` (`CodeMethods`), when their names cannot begin with `_`; and
  `KeepNumbersBeside` keeps a counter while a new start is worked out from it, as changing the step of a sequence now does.
- For apps built with clang on Windows: `strata_app` builds them without a precompiled header. With one, clang 22 loses the copy constructor of an
  exception type whose `throw` stands in that header, so that an error caught by value is copied byte by byte and its text freed twice. An app built
  another way leaves its precompiled header out for clang on Windows as well.
- Wrong tries to connect one's own mailbox count for the person who made them alone, and only a login the mail server refused is one.
- "Wait for mail servers" is 300 seconds at the most, and connecting with logging in takes twice what is chosen at the most.
- On Windows, the clients for the bucket, Let's Encrypt, Sentry and the monitor judge a certificate by what this computer holds, as mail does: a missing root
  certificate is not fetched, and has to be installed.
- **Wrong passwords count for the address they come from as well**, whatever logins they were for: after 10 the next attempt from there waits, 30
  seconds at the most, but at browsers the user logged in from before. A proxy or tunnel that `proxy_from` does not name is one address for all behind it.
- **One address holds only so many of the server's threads by sending slowly**: 16 small bodies from people who are not logged in, and on an encrypted
  port 256 handshakes and request heads.
- For apps: the models `ir.outgoing` (`Base::OutgoingRule`: where an app may connect) and `ir.apart` (`Base::RunApart`: work that is saved whatever
  becomes of the request, as a count of tries), and `Base::HasSecretsKey`, which an upgrade step asks before it seals secrets anew.

An app whose build changed is brought up to date by itself when a server starts, also at the same version, and an upgrade (at
start, on the Apps screen, with `--upgrade`) sets up again every installed app that inherits the upgraded one, after it: what an
app changes of another's data is there again. When one of them fails, none of them is upgraded (README, "Upgrades", says which new
columns and rules can stay). Servers of one database take turns at it. A field renamed with `RenamedFrom` keeps its values when a build is taken
back and forward again, and what a server that still runs the earlier build writes meanwhile is kept too; its files, the numbers counted
beside it and the messages about it go with it, while saved filters and views that people wrote its name into do not. The first start on a database of 17 or before brings up to date the apps whose version is newer, with those that inherit
them; of the others it only notes the build they are set up with.

Base's own contacts and users say more, and refuse more:

- **Where a user's links to choose a password go** is for the user and for who manages users (Access Rights) to say. Nobody else changes
  the e-mail address of a user's contact, or ties a user to another contact. The first address of a user counts when who manages users
  gives it; any other one waits, and links, notices of messages and answers to the user's letters go to the address before, until who
  manages users confirms it on the user's form with their own password (`POST /api/session/password/address`). An address changed
  earlier, by whoever could write contacts, counts as confirmed: look through the addresses of all users once after the update.
- **What a company shows of its contact** (name, tax number, address) is written by who may write that company.
- **Whoever manages users does it for users the record rules let them change**: giving a password or a link, confirming an address, switching
  two-factor login off, and taking away a passkey, a key, a login or an agent. Any other user is answered as one who is not there, and
  their keys, logins and passkeys are shown as none to who may not see them.

The form of a new record opens with what its first values lead to, as in Odoo: the client asks `onchange` without a `field`, and every onchange method that watches a field with
a value runs, and computed fields are worked out. What an action gives (`default_...`) stays as given. A view that changes another may write its changes side by side, without `<data>`: all are made. A window action whose `view_mode` is `form` alone opens its form at once, also from its address.

**Background jobs:**

- **A scheduled action (`ir.cron`) calls only a method whose name begins with `_cron_`**, one its model has. Any other is refused when the action is saved, and an
  action saved before fails with the reason: rename the method, in the app and in its data file.
- **Nobody writes rows of `ir.job` by hand**, whatever the access rights say; `stop`, `try_again` and `put_aside` are for whoever sees the job. `stop` on one
  that runs is saved at once, also when the request it is part of is taken back.
- **People take turns.** The server's own jobs go first, then whoever's last job began the longest ago; of two or more threads of a server one person's jobs
  leave one to the others. One person has at most 50 exports and imports kept for later, of 256 MB together (`429`).
- **`Base::Later` is refused to an AI agent**, as its requests for later were.

A form being filled in is held to no rule of its table (CHECK, UNIQUE), as in Odoo: `onchange` answers whatever is typed so far, and saving asks every rule as before.
An onchange method can no longer commit: what a form holds is never saved by one.

A form's button draws what stands inside it: `<button class="oe_stat_button" ...><field name="order_count" widget="statinfo"/></button>` is a smart
button, whose number says how many records it opens. Fields in a button are shown, never typed in. The contact's form has a `<div name="button_box">` for them.

A method that gives `FVals` may answer with an action for the client to open: `{"type": "ir.actions.act_window", "res_model": ..., "view_mode": "form", "target": "new",
"res_id": ..., "default_...": ...}`, a kept action's `"id"`, an address or `ir.actions.act_window_close` (README.md, "Views, actions and menus"). Until now such a method's answer never reached the client. With the target `new` a form
opens in a window over the screen; its view may have a `<footer>` for the window's buttons, with `special="cancel"` and `special="save"`.

The lines of a record in its form follow Odoo in four more things: a new line starts with what the field's `context` gives (`default_...`), a line's onchange methods answer before anything
is saved, conditions in the list may name the record's values as `parent` (`column_invisible="parent.state == 'draft'"`), and buttons in the list's `<header>` are for the lines ticked.

`widget="percentpie"` draws a share of 0 to 100 as a ring and `widget="dashboard_graph"` a few small bars out of a list of `{"label", "value", "tone"}`, on a card, in a list and in a form.

`groups` on the outermost `<document>` of a printed document is refused when the view is saved: it never kept anybody from it. On the parts inside, columns too, it holds as on a screen.
- **The search field looks for typed words in one field at a time as well**, records of a link chosen by name among them, and offers for every model, without a line in its search view, the list's columns
  to search and group by, the months, quarters and years of its dates, and what is archived. In a search view: `<filter date="date_order">`, `filter_domain` and `operator` on a `<field>`, and
  `search_default_<field>` with a value in an action's context (README.md, "Views, actions and menus"). A `<filter date="...">` that names no stored day or moment is refused.
- **A kept search (`ir.filters`) can be the one a screen starts with** (`is_default`, for the window action in `action_id`, 0 for all of the model): its owner's screens alone, or everybody's where it is
  nobody's. One default a person, model and screen: a new one takes the place of the other. `get_filters` gives `sort`, `is_default` and `action_id` too, leaves out a search whose
  grouping or order names a field the person may not see, and names one's own that is of no use any more as `"broken": true`.
- **A text looked for in a link** (`[('partner_id', 'ilike', 'acme')]`, and `like`, `=ilike` and their opposites) is looked for in the names of the records it leads to, as in Odoo; so far it was refused,
  also when a custom filter said "name contains".
- **`read_group` takes `"limit"` with `"expand": true`**, and says `"more": true` where there are more groups. `"offset"` is refused there as before.
- **A view is refused whose widget cannot draw its field**, naming both: `widget="percentpie"` on a JSON field, `widget="priority"` on a
  text. Before, the place on the screen stayed empty and nobody was told.

Interface 18 is what an app's public pages asked for ([README.md](README.md#pages-of-an-apps-own), "Pages of an app's own"):

- `def_public_route` (`App.PublicRoute`): a route that anybody may call and that says it may be the front page (`/`), takes forms a browser sends, with files up to a size it
  names, or how often one sender may ask. `route_form` (`Request.Form`, `Request.FieldOf`) gives the form's fields.
- `route_sender` (`Env.RouteSender()`): a name for whoever sent the request that says nothing else of them and changes every day.
- `ClientPage` ("/web"): where the web client always is. Links in letters lead there; no public route is under it.
- An answer's `Cache-Control` holds: a public route's, to a GET that was answered below 400. Until now `no-store` was added to every one. A signed-in person's answers are never kept.
- **A page's `Content-Security-Policy` can ask for less than the web client's, and no longer for more**: a source that is not on the fixed list is left out. Every
  page an app answers carries the rules now, one under `/api` too when it is not JSON. `X-Frame-Options` and `Referrer-Policy` follow the same way; without a word of its own a page is sent with `same-origin`.

- `ReadJson` (`<json.hpp>`): reads JSON that anybody may have written, also inside a request's own, and gives a discarded value for what is none or nests more than 64 deep.
  `IsJsonDeeperThan` only looks. A plain `parse` is for what the app wrote itself: copying or writing out a value of a million levels ends the server.
- `NumberAs`, `NumberCutTo`, `RequirePointed` and `TListView` (`Strata/sdk/SdkChecks.h` and `SdkNumbers.h`, part of `Strata/Sdk.h`): a whole number as another kind that has to hold it, the
  same where losing some of it is meant, what a pointer points to, and a `std::span` whose places are checked. What does not hold is an error, and the one request is refused.
- `Ascii::` (`Strata/sdk/SdkLetters.h`, part of `Strata/Sdk.h`): of what kind a letter is (`IsDigit`, `IsLetterOrDigit`, `IsHexDigit`, `IsSpace`, `IsControl` and others), whether
  a text has only letters, digits and the signs you name (`AreLettersDigitsOr`), and a text in small or capital letters (`Lower`, `Upper`): of ASCII alone, whatever the
  computer's language, and from a `char` as it stands in a text. `InLettersOf` gives a text in letters of another C++ type.
- **A text or a list of conditions that an app hands over with a length and no start, or from an address where none can stand, refuses the one request.**
  Asked for with `AsStr()` or taken as an argument or a result, it ended the server; `AsStr()` is `noexcept` no more. `AsInt()`, `AsFloat()` and the others still are.
- **A text, a list of ids or a list of conditions too long for its length in 32 bits is refused**: it was cut to what was left of the length, a text of 4 GB and a letter to one
  letter, and nobody was told.
- A name the host has no memory left for is an error where it is asked for. Before, it was 0, the number of no name, and what was given under it was lost.
- `ir.printer.job` has `print_again`, `take_back`, `waits_since`, `aside` and `account_id` (the account its printer had when it was sent), and `Base::MayFetchPrinted` says who may open its PDF.

A role that is only forbidden something on a model, where no role is allowed anything, no longer takes the model away from the administrators: they keep it, but for those who hold that role.

**For apps that change other apps' screens, and bring their own** (all since 18; README.md, "Views, actions and menus", "A screen of your own", "App dependencies"):

- **A view can be a layer** (`ir.ui.view.layer`): what of it no longer fits is left out, change by change, and the screen still opens. A layer comes after what every app
  changes and only takes away: it cannot change `groups`, and what it moves or replaces stays for the same roles.
  It moves no text and nothing out of a field, and once the layers have spent the work a view may cost, the rest is left out.
- **Inside the `<field>` of a link** a client is sent views of the linked model only. Anything else there was sent as written, with the names of its roles, and drawn by nothing.
- **`optional="1"` on one change of a view** leaves it out while what it writes of is not there. A notice (`ir.notice`, kind "Change of a screen") tells the operator of either.
- **`and_groups`** on a part of a view: more lists of roles, parted by `;`, each asked beside `groups`. `groups=""` and an empty `and_groups` are for nobody.
- **`Base::WholeView`** gives a view with the roles of its parts and what was left out, under `Sudo()` alone.
- **`Optional()` and `_optional`** for what an app adds to a model that may not be installed; **`Env.HasModel`** and **`Records.HasField`** ask.
- **`ir.client.screen`**: a screen an app brings itself, its button in the bar, its roles. `client/src/parts.js` gives such a screen the client's components by name,
  `client/src/shared/own-parts.js` puts an editor's own in the place of three of them, and `tests/apps/*.test.mjs` are its tests.
  A component an app registers under the name of one of the client's is drawn in the app's own templates: the client's parts draw the client's.
- **A search method is given the value in the field's own kind** (a day, a moment, "not set" as the empty value), and never one the field could not hold.
  One that read text itself still works for `ilike`; one that read a `Date` as text has to take the day.
- **A typed call works as the records it is called on**, also inside the engine: `Base::GetView(Records.Sudo(), ...)` is the system's, and `Records.Sudo(false)` inside
  a method that runs as the system is the person's again. Before, such a call took the environment's rights: it showed hidden parts of a view, and asked no roles for
  settings, onchange and printed fields.

**Sending a record's document by email** (interface 19; README.md, "Views, actions and menus"):

- **`<button type="email" name="%(app.text)d" document="%(app.document)d"/>`** gets a letter ready in the chatter: the customer, a ready-made text and the record's own document as a PDF. Nothing goes out before the writer
  has read it and pressed Send. Quotations, orders and requests for quotation have it.
- **`_document_sent` and `_document_taken_back`** (`Mail::DocumentSent`, `Mail::DocumentTakenBack`) are called on the record once its document went to a customer, and once that was taken back in the seconds there are for it:
  a quotation is "Quotation Sent" and a draft again. They are called only for whoever may change the record.

**Smart buttons and notes** (interface 19; README.md, "Views, actions and menus", "The chatter"):

- **A model that links to another has a smart button on its form by itself**, with a count of what the reader may read. `<button type="linked" name="sale.order.partner_id"/>` in the button box names,
  orders or hides one, `<form smart_buttons="0">` wants only those it names. A view that names no such link is refused.
- **The button box is drawn in the top row** beside the record's name, no longer in the sheet; views need no change. On a phone it is a row that scrolls sideways, in a window it stands at the top.
- **`InsidersOnly("kind=note")`**, in a class `static constexpr FInsidersOnly _insiders_only{"kind=note"};`: some records of a model whose rights are those of the record it belongs to are
  for people with `base.group_user` alone. It has a type of its own so that a class with it does not build with the headers of 18, which would pass over it and hide nothing.
  An app built for 19 is refused by a Strata of 18, with the words that it needs a newer one; an app built for 18 runs on both, and the host hides the same from it.
- **Notes stand below the messages in a place of their own, for Internal Users alone**: anybody else who may open a record no longer finds, counts, reads or writes its notes, nor is told of them.
- **An email text that names `message_ids`** is refused, and one kept before leaves the place open: it could have sent notes to a customer.

**A screen's XML** (interface 19; README.md, "Views, actions and menus"):

- **A screen's XML can be changed in the browser** by the Settings role (README.md, "Views, actions and menus"). The changes to a screen are a layer whose `key` is `strata.own_changes`
  (`FIrUiView::OwnChangesKey`), one for each screen, applied after every other view; `ir.ui.view.change` keeps who saved what and when, for that role to read. An app's own views are
  not written to. New: `POST /api/debug/view`, `/view/try`, `/view/save`; `screens` in the answer of `GET /api` and in `POST /api/live`; the context `without_own_changes`, heeded
  for that role; `strata views`, with `--take-back`.

What else apps notice, some of it once they are built again:

- **A link of none** read by its name (`Related("parent_id")`) or its typed field is none of the model it leads to, as `Mapped`
  gives. A reference that names nothing is none of no model, as Odoo's `False`: following it gives none again, and its `Model()`
  is an error. `FRecordset()`, which stands for none of no model, holds nothing, and whatever is asked through it (`Browse`,
  `Sudo`, `Env()`, `CheckAccess`, `LockForChange`, `ReadGroup`, ...) is an error instead of a crash; its `Seen()` is none.
- **`Increment` past the largest or smallest whole number** is refused, on both storages.
- **A method called by its name or a route that runs out of memory** while its answer is made says so as an error instead of
  ending the server. `Hold` of conditions copies bytes values too.
- **A library built before its interface was released** (its table of host functions is not the one that interface ended with)
  is refused: rebuild it.
- **A link marked `CheckCompany()` on `res.company`** must lead to a record that company shares: the record is its own company.
  On any other model with no `company_id` or `company_ids` the mark does nothing, as before.
- **A file row that names bytes in the store**, made, copied or changed, is refused before it is written unless another file
  still names them or the same work stored them: bytes of a file deleted meanwhile are gone. Who may not make files is refused
  a copy before any file is held.
- **The furthest days**, those of the furthest moments, are kept in PostgreSQL as its infinities, and its infinities are read as
  the furthest moments and days also from totals it writes out.
- **`AddByKey`** adds to a record that is there without holding its key, and holds the key only to make one: who holds the record
  of a key (through `TakeFree`) and adds to it no longer waits in a circle with another who adds to that key. It looks for the
  record of a key as the system, archived ones too, so that one the caller may not see is not made a second time; the caller
  adds to it or makes it with their own rights.
- **Deleting a record with children very deep below it** no longer ends the server. As far down as the thread's stack has room,
  which is as far as such a delete went before, nothing changes: what is below a record is gone when `Super()` of its `unlink`
  returns, and so is the record. Below that, several hundred levels down, each `unlink` is still called from the top down, but
  after `Super()` its records and those below them are still there, and are removed soon after: an app that counts what is left
  after `Super()` counts them too down there.
- **A program that works with Strata itself** (`Strata/Host.h`; apps do not) makes a `Host::FProgramRun` first in its `main()` and keeps it
  to the end: apps, the database and the threads end with it, whichever way the program is left. Without one the first call of `Host` is
  refused. `STRATA_MEMORY_MB` is read there, and one that is no whole number of megabytes is an error to catch; it used to end the program.
- **What works with the SDK and has neither `STRATA_APP()` nor the host** (a small program of your own, a second library beside an app, a
  library with a `strata_app_entry` written by hand) writes `STRATA_KEEPS` once, in one of its files and outside of any namespace. Without it
  the linker says that `Strata::GApi` is missing, or something of `Strata::FError`, whose classes have what they need from there too. An app
  with `STRATA_APP()` has it already, and so has a program linked with the host (`Strata/Host.h`): written there as well, the linker finds
  everything in it twice.
- **`Detail::BindKeys()` is gone.** A second library beside an app only sets `Strata::GApi`. Its keys ask for their numbers when they are first
  used, or by `Key.Bind()`, and a wrong one is refused then: as the app is mounted only the keys of the app's own library are looked at.
- For apps: a key is best written `inline constexpr TMethod<bool()> Confirm{"action_confirm"}` (`TField<double>` and `FName` likewise): nothing runs when the
  library is loaded. Without `constexpr` it is built as before. An app that calls a method with other arguments or another result than it has is
  still refused as it is mounted: the host finds the keys in the library, however it was built. That goes for keys outside of functions and for
  `static` ones inside of them, also of a function that never runs. A key a function makes anew each time asks for its number when it is first
  used, and is refused then.
- **The apps of a folder are mounted in the order of what they depend on**, no longer by name alone, and a method means what the app says that has
  it, no longer what the first app says that calls it. So a wrong call is held against the app that makes it, whatever the two are called. An app
  that does not say that it needs the other is refused as well when both are mounted together; when the other comes later, the
  log says it and the call is refused.
- **A search path goes through at most 8 fields** (`order_id.partner_id.name` goes through three), in a search, a rule, a filter, a view and a printed layout. A
  longer one is refused in words; one of any length ended the server.
- **A view's change may not replace the whole view** (`<xpath expr="/" position="replace">`): it is refused in words. Name its top element, as in `expr="/form"`.
- For apps: `ReadNumber(Text, Number)` reads a number from a text and says whether all of it was one; `HasFlag(Flags, Flag)` asks for one bit.

## Not an interface: where an app's library finds others (2026-12-22)

What a library is linked with is looked for beside the `strata` program and in the system's folders, no longer beside the library
itself: a file is no code by lying in the apps folder. An app that brings a library along links it in (a static library).
- **An app's own `unlink`, when more records are deleted than go in one go**, runs once for all of them, to hear whether it lets them
  go, and what it did then is taken back; it runs again for each lot the background job removes, and is saved or refused with that
  lot. It sees the records as they are by then. Before, it ran once, and what it had deleted beside them stayed deleted when the job
  was refused. What an `unlink` does outside the database it now does more than once. An `unlink` that does something else than
  deleting them (archiving them, for example) runs once, as before.
- **Files are deleted only where the database is certain that they are its own.** For three hours after PostgreSQL was started
  again the bytes of deleted files stay, and while a copy of the database still reads them (one that was not started for 30 days counts as gone); then they go by themselves. Removing
  a database in the database manager within that time keeps its files and says where; what a copy of the whole PostgreSQL server
  has in the same folder stays as well. Files brought from `data_dir` into a bucket are deleted in `data_dir` only once it is certain
  that they are this database's there, and stay when that cannot be told; the operator is told so once. Files that no record names are no longer
  deleted: the operator is told how many there are.
- **What Strata keeps about the database itself** (rows of `ir.config_parameter` whose key begins with `database.`) is written and
  deleted by Strata alone: a user, an import, a data file and an app are refused with an access error, also under `Sudo()`, and no user
  finds these rows. An app that keeps something under such a key gives it another name.
- **Uninstalling an app** deletes the files in the file fields it had added to other apps' records, and counts lists of files too
  in the warning before.
- **Records that name one another as parents in a circle** (`_parent_store`), from before Strata refused it, get the paths of a
  tree that is opened at the lowest number of them, and the log names them at the start.
- **What Google and Microsoft permit goes to their own mail servers alone.** Their servers and pages stand in the program: a mail provider with a
  sign-in page or an address for permissions of theirs, and another server or a certificate of its own beside it, is refused when it is
  saved and when it is used. Of a provider added by hand each person is asked before they leave for its page, with the servers named that get what they allow.
- A mail server's words about a refused login are not kept or shown any more, only the number of its answer. Strata sends no
  password to a server that offers neither PLAIN nor LOGIN.
- A new link to choose a password ends the earlier ones when the mail server took its letter, not before; whoever asked for one
  whose letter did not go out finds that in their inbox. Such a letter is not tried again with "Try again": send a new link.
- A link whose letter went to an address the user has no more opens nothing, at once: whoever reads there may be a stranger.
- **What waited is not done twice in a copy.** In a database copied or brought back from a backup, silent or not, the letters that waited
  are marked "Not sent" and the background jobs that waited or ran are stopped, each with the reason; the database they come from may
  have done them. "Try again" does one here too. So look through both after moving a database to another server with a backup. A
  delete of many records that was under way goes on.
- For apps: what waits in a model of your own is settled for such a database by extending `ir.job`'s `_settle_copy`.
- For apps: one that sends links to choose a password itself (`_send_password_link` answers true) ends the user's earlier links once the letter went out;
  who asked for it is `password_link_by` in the context.
**One person can no longer hold the whole server.** Requests wait for a connection to PostgreSQL in the order they came (`db_maxconn`), and of
one person only so many are worked on at once; the rest wait for these ([README.md](README.md), "The settings file: strata.conf"). A program that sends many
requests at the same time under one user gets all of them answered, a few at a time. What waited in vain is answered 503 with the error's
name "busy" and `Retry-After`: nothing was done, and it may be sent again.

**Long answers are written in pieces**, and sent from a file when they are longer than 4 MB: the folder for temporary files needs room for them.
A list of more than 1,000 records is read a thousand at a time, so a record deleted while it is written is in neither `ids` nor `records`.

**Large requests are read eight at a time of one person** (more than 64 KB, as uploads are); eight more wait, the rest is answered 503. An upload no longer has to be there within
ten minutes: it goes on for as long as 120 KB of it arrive in each minute.

**A 503 of the kind `busy` says that nothing was done, always.** One person has 32 requests under way at a time, long answers that are still being sent among them, and one more is
refused before its work instead of after it: a program that sends a refused order again no longer makes two. An answer is sent for as long as 120 KB of it go out in each minute.

**An answer has parts by its size too**, not only by a thousand records. An agent's tool that would answer with more than
8 MB of text is refused and told to ask for fewer records or fields.

**With several databases, one of them has a quarter of the front door at the most**; of the disk that long answers are kept on until they are sent, one person has a quarter.

**A database that knows capitals of A to Z only is said**, in the log and once under Settings, Notices: a search there does not find "CAFÉ" for "café". The warning there was
never came for a database named in strata.conf. How to make one that knows them, on each version of PostgreSQL: README.md, "A database that knows accented letters".

No interface was added. What a request is refused now, with status 4xx and the reason, and how a few answers differ:

- **Lists without end**: more than 5,000 search conditions, 50,000 commands on lists of records (counted for every record written), 32
  fields to group or order by, 64 totals, or a grouping by the same list of links twice or by more than two (README.md, "Remote calls").
  Send the rest in another request; link many records with one list of their ids.
- **A record named twice** in a write or a copy counts once: the copy makes one of it.
- **A link is given as a record's number** or `false` for none: `true` is no longer taken for record 1, nor `1.0` for 1.
- **The least or greatest (`min`, `max`) of a yes/no field, a document or a list of values**, and a text search (`like`, `ilike`) in `id`.
- **What a record keeps on another one** (a user's name, kept on their contact) reads as empty for whoever may not read that other one,
  and is not found, ordered or added up for them.
- **A method called from outside** on a record its caller may not read is not run. An AI agent calls only methods of the apps it is ticked for.

A Gantt chart moves what waits for a dragged bar along with it, later and earlier, each keeping its gap, and saves all of it at once; each person may turn that off. Four new attributes of
`<gantt>` say more: `done_field` (or `progress`) lets it show what is late and what that pushes back, `whole_field` the end of the project a record is part of, `first_date_start` and
`first_date_stop` the dates planned first, as a thin bar. Views without them stay as they were, apart from the moving along. The project app has them, keeps the first plan of its tasks and
projects itself (existing ones get their dates of the day of the upgrade; who changed them last, and when, stays), and has a button on a project that takes the dates of now as first plan.
`done_field` may be a yes or no that is worked out, if it has a `Search` method; `project.project` has one, `all_tasks_closed`.

On the focused bar Shift with the left or right arrow moves it and Alt with one moves its end; the arrows alone go through time. Undo after a move, here, in a calendar and on a board, puts back
exactly what that move changed, and is refused where somebody changed it again since. A move is refused, too, where the record was finished or stopped waiting for another meanwhile.

`was` of a save may name a list of links: it is the same when it holds the same records, in any order.

## 17 (2026-12-20)

An empty record set stays a set of its model: `Mapped("partner_id.country_id")` of records with no partner is none of
`res.country` (`linked_cache`), and locking, adding to, writing or deleting none does nothing. Apps never guard with
`IsEmpty()`. A set of no model at all is refused with an error, never a crash.

A number field may be a total of children worked out when read: `Float("revenue").SumOf("order_ids", "total_amount")`,
`Integer("order_count").CountOf("order_ids")`. The database adds it up as the reader, so a user's total holds what they
may see. A stored value worked out from records that are not the model's own parts (through a one2many whose
children are not deleted with it, or through a many2many) is refused, with the total to use instead. The Sale app of
interface 16 had one, a customer's `revenue`.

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

The first interface written down. It holds what apps could do that day:
models, fields, methods, rules, data files, texts, services, events, settings, and the records themselves.
