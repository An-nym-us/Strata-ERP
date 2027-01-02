# Odoo 18 importer — checks first

A Python 3.12+ standard-library-only tool that reads an Odoo 18 zip backup, made by Odoo's database
manager (`manifest.json`, `dump.sql`, `filestore/`) or downloaded from Odoo.sh (no manifest: the dump,
packed or not, and the filestore are found in whatever folder they lie, and the version is read from the
database itself; logs and sessions are not read; files that are missing are warnings there), checks it thoroughly, compares it with a Strata
server, uploads through Strata's web API, and reads everything back.

Nothing in `dump.sql` is executed. The backup zip is read in place and never unpacked.

## Running

From this repository's `tools` folder (so the package name resolves):

```powershell
cd tools
python -m odoo_import                 # local page on 127.0.0.1, free port, random token in the printed URL
python -m odoo_import check C:\backups\odoo18.zip --work C:\imports\acme
python -m odoo_import plan --work C:\imports\acme --server https://strata.example --company "Acme Ltd"
python -m odoo_import upload --work C:\imports\acme --server https://strata.example --company "Acme Ltd"
python -m odoo_import verify --work C:\imports\acme --server https://strata.example
```

`PYTHONPATH=tools` works from the repository root too. `STRATA_API_KEY` is read from the
environment; without it the command asks at a hidden prompt. The key is never a command-line
argument, never written to staging, reports, logs or errors. `plan` and `upload` need the key;
`check` needs no server and no key.

Every command writes `report.html` (one escaped file, no scripts, bars per table) and
`report.json` into the work folder. Exit code is 0 only when that command found nothing wrong.
`check` warnings are findings that are fully listed (unknown columns with values, required
mapped columns missing, unmatched optional links, zero bytes, over-long values, unknown
choices); missing optional mapped columns are notices, still listed with what depends on them. Blocking
backup errors (cut-off dump, bad UTF-8, bad zip, missing/changed filestore file, malformed COPY)
refuse `plan`, `upload` and `verify` until fixed.

`upload` asks for a typed `YES` and names the server before the first save. It runs a fresh plan
only when none exists for that server/company; a stopped upload continues from its SQLite
checkpoint. It sends each batch in mode `test` first and then mode `save`; rows are identified by
`id = odoo_import.<table>_<id>`, so a retry after a broken connection updates instead of making a
second record. At the end it says `verify` is still to be done.

## What the four commands do

- **check** — validates zip paths/links/duplicates/ratio, declared sizes, CRC, manifest version
  18.0, complete pg_dump footer, every `COPY ... FROM stdin` block and row width, strict UTF-8,
  PostgreSQL text escapes (`\N`, `\\`, `\t`, `\n`, `\r`, `\b`, `\f`, `\v`, octal, `\x` hex), every
  table/column against the first-version map and metadata tables. It stages rows in
  `<work>/staging.sqlite3`, computes counts, sums/min/max/empties with `decimal.Decimal`, checks
  foreign keys and many2one links, parent loops, filestore SHA-1 names, `ir_attachment.checksum`
  and `file_size`, missing/changed/unnamed files, and values Strata would cut or refuse. Every
  table and column lands in one of four groups: **carried**, **computed** (merged/metadata/files),
  **left out**, or **unknown**. Unknown things holding values produce the large warning banner.
- **plan** — asks the server (as the key's user) for visible models and fields, writes per-table
  and per-column destinations/reasons, matches countries/states by code, companies by exact name
  (`--company` names the company for Odoo's primary company), languages by code, and existing
  currencies by ISO code. What the server already has is linked to and never changed; countries,
  states, companies and languages are never made. A record whose company is not on the server stays
  behind with that reason: without its company, every company could see it. Custom models/fields are carried when Strata
  exposes the exact model and field name with a compatible type. Everything left out is
  written, one JSON line per row, to `<work>/not_carried/<table>.jsonl` (secret columns and
  secret tables are never written). `plan` changes nothing on the server.
- **upload** — uploads only rows planned as carried. A batch refused by the server is split in
  halves until the refusing row is found; that row and the server's own words are reported,
  the rest continue. 429/503 are waited for and retried a few times; a broken connection during
  a save is retried safely by external id. Files go through `/api/files` in bounded pieces,
  have their bytes read back and SHA-256 compared, and are then attached by writing the file
  id(s) into the carried record's file field. Attachment ids are persisted before pieces are
  sent so a resume continues the same server file.
- **verify** — streams every sent record back in groups of 100 from `/api/models/<model>/read`,
  compares direct values, many2one/many2many links, tag/company relation writes, uploaded file
  membership and file bytes, counts (read / staged / sent / server) and per-numeric-column sums,
  minima, maxima and empty counts (Decimal only). Any changed value, missing record, different
  count, bad link or changed file fails verification.

## What is carried

Currencies and rates (those the server has stay as they are); countries and states (matched); languages (matched if
the server has `res.lang`; current Strata has no language catalogue, so languages are left out
while the contact's `lang` code is carried as text); companies (matched); contact tags and the
tag relation; contacts with parents and company/state/country links; users (always inactive,
never a password); units and unit categories; product categories; products (one Strata
`product.product` per Odoo `product_product`, merged with its `product_template` and variant
attribute values put in the name, e.g. `Widget (Red, Large)`), with barcode, days to deliver and
whether it is counted, by lots or by serial numbers; and attachments on those carried records, each in
the field it filled in Odoo. Odoo's smaller copies of a picture are not carried: Strata makes its own.
Odoo 18 says how many of a unit make one of its category's first unit (a dozen: 0.0833), Strata how
many of the first unit it is (a dozen: 12); the importer turns the number round. English translation text is taken from Odoo 18 JSON translation values; other
languages are counted and listed as left out.

Beside these, where the server has the app (`business.py` names every table):

- **Projects**: projects, their columns, tasks with parents, people and what they wait for, tags. Templates and the
  columns of one person's own board stay behind, and a task whose project stays behind does too: alone it would become
  somebody's private task. A project open to invited people only stays so, and the report says to invite them again.
- **Helpdesk**: teams, stages, tags, deadlines (SLA) and tickets. An import writes to no customer; handing out and closing
  tickets by themselves are switched on again by hand. Tickets get numbers of the server's own.
- **Working hours**: calendars, their hours and the days the company is closed.
- **Warehouses**: warehouses, places, operation types, routes and rules, package types, lots and serial numbers,
  reordering rules. A new warehouse makes its own places and operations; those of Odoo's are paired with them, not made
  twice. Reordering rules arrive as "by hand": nothing is in stock yet, and the server would order all of it at once.
- **Prices**: pricelists and vendor prices. Odoo gives one to a product with all its variants, Strata to each variant:
  one becomes several. A price worked out from the cost stays behind; Strata has none of those.

What came with an app on both sides (a stage, a route) is paired by its outside name, a warehouse by company and name,
a person by their login; it is linked to and never changed. For this the key has to be an administrator's: only they may
read the outside names. Without them those tables stay behind and the plan says so.

Before the plan, on the server: make the companies; let the key's user work in all of them; switch on Multi-company,
Lots & Serial Numbers, Storage Locations and Packages where Odoo had them. What a setting hides cannot be carried, and
the plan names the setting.

The import can be run again: what an earlier run made is filled in again, a file that is there is not added twice, and
a private task the key's user may not see stays as it is.

## Deliberately left out, and what is not claimed

- Orders, invoices/accounting, stock moves/pickings/quants, purchase orders, messages/mail,
  website, HR, POS and other business tables are left out with counts,
  sums, reasons and full row JSON (except secret columns/tables). `NEXT.md` records what was
  learned about them and what must be decided before carrying them. Odoo's own technical tables
  are read only as metadata or left out. Enterprise tables are read like any other table; no
  Enterprise code was used.
- Secrets are never carried, staged, reported or written: passwords/hashes, API keys, sessions,
  two-factor/passkey secrets, mail server passwords, payment tokens, `ir_config_parameter`, and
  columns matching secret patterns. Imported users are forced inactive and sent without a
  password, so no mail/password link should be produced by the import itself. `upload` sends
  `tracking: false`; message/mail tables are not imported.
- Custom **many2many** relation fields and binary fields on custom tables are not yet resolved
  dynamically; they are counted, left out with a reason, and custom unknown column values are
  saved in `not_carried`. Custom scalar, selection, date/number, JSON and many2one fields are
  carried when the server exposes the exact name and a fitting type.
- Lots can only be switched on for a product by a key whose user sees lots (Inventory's setting). Else the
  product is carried as counted by quantity and listed with a warning.
- Values Odoo keeps for each company (`{"1": 4}`), such as a product's cost or a contact's payment terms,
  are left out and saved in `not_carried`.
- Standard Odoo columns on a carried table that this version does not map are listed with their
  value counts and reasons in the column table; they are not sent to Strata. Unknown/custom
  columns go to `not_carried` so nothing is lost silently.
- Odoo's filestore file naming (basename must be SHA-1) is enforced. URL attachments are not
  downloaded; attachments whose record/table is left out are listed by name. A file is read in
  pieces of at most 1 MB. Strata's import endpoint cannot set binary fields itself and caps a
  file at 2 GB and a JSON request at 32 MB; this tool attaches through `/api/files` + `/write`
  and splits oversized batches/runs rows separately when needed.
- Odoo dump formats other than plain SQL `COPY` (`INSERT` dumps and `PGDMP` custom format) are
  refused with a sentence telling what to make instead. Backups from versions other than 18.0
  are refused.
- Tried on 2026-12-28 with a backup Odoo itself made (sample data, 1,324 files) against a real Strata: every
  contact, unit, product and picture came back the same. That Odoo was version 19, with its units of measure
  rewritten the way 18 keeps them, so **a backup of a real Odoo 18 is still to be tried**, and so are one
  with Enterprise or a customer's own apps, and a large one. The tests use a small pretended Strata on
  127.0.0.1 and made-up backups; `tests/test_real_shapes.py` holds what the real one taught. On 2026-12-31 the same
  backup's projects, warehouses and vendor prices went to a real Strata, twice in a row: nothing was refused, all came
  back the same, and the second run made nothing twice. Helpdesk, pricelists and calendars of its own it does not have:
  those were tried with a made-up backup alone. The API shapes were read
  from this checkout's README and `src/exchange/`, `src/server/ServerFiles.cpp`,
  `src/server/ServerDescribe.cpp` and `src/server/ServerInput.cpp`.

## Security notes for the local page

With no command, the page binds only `127.0.0.1` on a free port and prints/opens a URL carrying a
new random token each start. Every request requires that token; the `Host` header must be
`127.0.0.1:<port>` or `localhost:<port>`, and a present `Origin` must be exactly the same local
origin. Anything else is refused (403). GET never changes files or starts work; only POST `/run`
starts one background job. The page and reports have no scripts; every shown string is HTML-
escaped. The API key exists only in the password-box request and the job's in-memory closure;
it is never stored, logged or echoed. HTTPS certificates are verified with the system trust
store, there is no switch to disable verification, plain HTTP is allowed only for loopback
addresses, and redirects are never followed with the key.

## Tests and how the promises are watched

`python -X utf8 tools/odoo_import/run_tests.py` runs unittest without external packages and
without network except the pretended server on 127.0.0.1. It takes about a minute; the slow
test is the 200,000-row `tracemalloc` bound. Tests include:

- every COPY escape (`CopyAndSqlTests.test_every_copy_escape_is_decoded`), quoted hostile table
  and column names, row width, UTF-8, cut-off dump, missing COPY terminator, versions 17/19,
  PGDMP refusal, INSERT refusal, zip traversal/backslash/absolute/drive/duplicate/symlink/bomb/
  CRC (`ZipTests`), filestore missing/changed/unnamed/checksum/size (`FileCheckTests`), broken
  links, parent loops, over-long/rounded/unknown-choice/zero-byte/date checks, unknown columns
  and tables, grid of the four groups, metadata app groups (`LinkAndValueTests`), secret
  markers absent from every file and output, report HTML escaping (`SecretTests`).
- end to end contacts/products/files/links/edit-in-place currency, custom table + custom fields
  to `not_carried`, missing standard column and unknown choice, product-template image,
  multi-piece file, refused single row split, dropped connection after save, wrong id count
  retry, stop after every batch and resume, 200,000-row bounded `tracemalloc` memory
  (`test_flow.py`), and verification failures for changed value/missing record/changed file.
- projects, warehouses and prices: links in a circle, records the server makes by itself, a warehouse that is there, a
  second run, companies the key does not work in, private tasks (`test_business.py`).
- address validation, no redirect with key, 429/503 retries (`test_server.py`), token/Host/
  Origin refusals, GET purity, progress report link and no-save without typed YES (`test_web.py`).
