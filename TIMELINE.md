What Strata has done, what is under way, and what comes next.

## Phase one

### Built

- **Done** — The core: records, apps that load while it runs, PostgreSQL, several companies
- **Done** — Logins, roles and rules, checked on the server
- **Done** — Screens: list, form, board, calendar, Gantt, pivot, chart, activities
- **Done** — Messages and change log on every record, import and export, settings, the Apps screen

### Finish what we have

- **Done** — Big files split, clear names, no unused code, and checks that keep it so
- **Done** — What was decided on the first night and left out; uninstall deletes an app's data; no QWeb
- **Done** — Easier lists and forms, app icons, big lists with 10,000 rows on one screen
- **Done** — Tests that drive the screens, and tests for the older lines that had none
- **Done** — Attempts to break in, and fixes for what turned up
- **Done** — Add an app, change it and extend another one while Strata runs, with one file to start it
- **In progress** — 383 of 684 known problems fixed

## Phase two

### Security

- **Done** — Encrypted connections
- **Done** — Two-factor login and passkeys
- **Done** — Login length per role, and a list of logins
- **Done** — Roles limited to chosen companies
- **Done** — AI agents with their own limits
- **Done** — Outside code held to what was taken in, by version and checksum, with a routine for security fixes
- **Done** — A time limit on each request's database work (limit_time_real), none on background jobs
- **Done** — A published way to report a security hole, with private reports on GitHub

### Files, jobs, email, PDF

- **Done** — Files and pictures on records: up to 2 GB, viewer, drag and drop, camera
- **Done** — Background jobs: tried again, a red mark and a Jobs page when one fails; big imports run as jobs, with a window that shows how far they are
- **Next** — Email out: company server and people's own mailboxes (Microsoft, Google, any server), recipients shown first
- **Done** — Email in: answers on the record, one catch-all mailbox, a tray to sort
- **Done** — An editor for email texts
- **Done** — PDF documents, ready-made by the apps, with layout, colours and logo to choose: quotation and order first
- **Done** — A small Help Desk app: tickets from mail, time promises, handing out by itself, ratings, an overview
- **Next** — Every line of the files, jobs, email, PDF, Help Desk and live parts is watched by a test, then they are uploaded

### Live screens

- **Done** — The live part: its own library that saving never waits for, with a switch to turn it off
- **Done** — Every model and every screen is live by itself, through the one place all saves and all questions pass; no live code in a view
- **Done** — Who else has a record open, on every form by itself
- **Done** — Measured with 5,000 people at once before it stays

### Apps that keep working

- **Next** — Upgrading an app also upgrades the installed apps that inherit it, so upgrading base upgrades them all, as in Odoo
- **Done** — Apps go on working with a newer Strata without being built again
- **Next** — A written promise of what stays as it is, with a reference and a list of what each version changes
- **Done** — The code sorted into folders by subject, each part with headers of its own and a check that says which part may use which
- **Done** — The biggest classes split into small ones that keep their data to themselves: the request first, then storage, access and the server
- **Done** — The base models in apps/base, laid out as Odoo's odoo/addons/base: a file for each model, with views, security, data and translations beside them
- **Done** — Tests for the some 800 lines of the framework that no test notices being broken; each found fault fixed at its cause
- **Done** — Protection against SQL injection and malicious input: SQL made only of written text and quoted names, by the compiler, and read by a second reader; every reader of outside text fuzzed and held by a check of the project; memory owned by smart pointers

### Security and access

- **Done** — A company's own certificate, added on a Settings screen: checked before it is used, taken up without a restart
- **Done** — Certificates by themselves: got free from Let's Encrypt and renewed in time, so no browser warns
- **Done** — Access rules in one shape, checked on every way in: search, groups, sorting
- **Done** — The same checks on export, totals, printing, files and messages

### Several databases

- **Done** — One config file for the server (strata.conf), with the names of Odoo's odoo.conf
- **Next** — A database manager, as Odoo has, which the config file can switch off; a copy or backup takes its files along
- **Next** — Each web address opens a Strata of its own: its own database, people and apps
- **Next** — Linux
- **Next** — Docker: one setup that brings up Strata from nothing on a fresh computer: PostgreSQL, Redis and Strata each in a container of its own (docker compose), the Strata image built from the source, versions and checksums held, passwords made at the first start and never printed; everything kept survives the containers: PostgreSQL's data, the files folder, the keys and settings and Redis's file in folders on the host, and the test script destroys and makes every container again and finds the record and the login still there
- **Next** — Several Strata servers behind a balancer with one PostgreSQL, one Redis and the monitor hub, and a load tester on a computer of its own that checks speed per route and correctness under load
- **Next** — Two people at the same record: what is held of a record is a copy of the version read, a change from an old copy is refused and the request done again at once, three times at the most; a number counted down to a lowest one and records taken before they are looked at, for rows many take from; a save from a screen says what the screen showed and is refused per field with what is there now.
- **Done** — Files in a store that several servers share
- **Next** — Redis, optional, shared by the servers of one Strata: changes for open screens, new jobs and wrong passwords told at once (`redis_url`); PostgreSQL stays the truth, and without Redis all still works

### Everyday use

- **Done** — Print straight to another machine, through a browser left open there
- **Done** — Very large exports in the background: more than 20,000 records run as a job, and the job window gives the file
- **Done** — A background for the home screen, each person's own: slow waves of dots on a dark ground, plain, or a picture of the company's gallery; an administrator may override everyone's, with a playful warning; Dreaming City colours, no search box, the edit button a small icon at the bottom right
- **Done** — Custom filters and groupings in the search bar, as Odoo's "Add Custom Filter", from the fields the user may see, checked on the server; kept filters shared with chosen people or a company, received only while every field is visible
- **Done** — The other kinds of action, as Odoo has them: server actions in the Actions menu of lists and forms and in menus, run as the person with their rights; addresses; client screens. Odoo's Python code is a named method here

### Very big data

- **Done** — Huge lists stay fast to the last page
- **Done** — Totals and pivots over huge tables, asked of the database in one go
- **Done** — Deleting millions of records goes on in the background, in steps, while others work

### Ready for others to run

- **Done** — Which app changes what, shown and checked when it is added
- **Done** — Whoever runs the server is told when something on it fails
- **Done** — Crashes reported to Sentry, when wished: what failed and where in the code, never anybody's data
- **Done** — A monitor hub beside Strata, at its own address: requests, load, PostgreSQL health of every server, and sessions, jobs and connections

## Phase three A

### Debug mode for developers

- **Done** — Decide who may turn debug mode on, and what it shows to whom
- **Done** — Debug mode switched on and off from any screen, as in Odoo, with a sign that it is on
- **Done** — Pointing at a field tells its name, model, type, widget, where it leads, its choices and its conditions
- **Done** — A bug menu on every screen: the view's XML as a tree, the finished view and which app changed what in it
- **Done** — The window action, search view, fields, rights and record rules of the screen, a click away
- **Done** — A record's own data: its id, external id, who made and changed it, and its values as they are kept
- **Next** — A view's XML changed in the browser, with what is wrong in it told at the line, and seen at once
- **Next** — An installer, as Odoo has: PostgreSQL and Redis if wished, Strata, its service and the whole strata.conf; run again, it brings the code up to date
- **Done** — The arrow of a drop-down list sits a little in from the right edge, not against it

## Phase three B

### An enhanced mobile view

- **Next** — Decide what a phone and a tablet should do better than today, screen by screen
- **Next** — An enhanced mobile view: lists, forms, boards and the home screen made for a phone, with the same rights and the same data as on a computer
- **Next** — Smart buttons on forms, as Odoo's button box: counts of the linked records (a customer's orders, a project's tasks) that open them in one click
- **Next** — The stage bar on every form whose record has stages or a state, as Odoo's statusbar: a sale order's Draft, Confirmed, Done in the box at the top, the current one marked, a click moves it where allowed
- **Next** — Notes apart from the chatter, below it, so people see them; messages stay in the chatter
- **Next** — The search bar laid out as Odoo's, with group-bys and custom filters refined
- **Next** — Settings > Emails: every part tried and fixed (company server, own mailboxes, catch-all, test send)
- **Next** — Gantt: tasks dragged and dropped, and the tasks that depend on them follow, later and earlier, keeping their gaps
- **Next** — Deep research: more pictures, charts and everyday conveniences worth adding, in Odoo and outside it

## Phase three C

### Studio and website builder

- **Done** — Plan Studio: Odoo Studio's good and bad parts, how ours is built and our own Vue block editor
- **Next** — M1, a safe website page: draft, preview with the viewer's rights, publish, roll back; Studio is an app of its own (apps/studio) and the website builder another that depends on it (apps/website), no monolith; anonymous visitors are Odoo's public user, who cannot log in and reads only what is published, never the system.
- **Next** — Studio: fields, screens and apps made on the screen, without code
- **Next** — Computed fields made in Studio: a value worked out from other fields, kept up to date when they change, worked out on the server only, in a formula language of our own that can reach nothing but the record's fields
- **Next** — A designer for printed documents
- **Next** — Automation rules
- **Next** — Website builder, made with the same Studio as the ERP's screens
- **Next** — An AI website builder on top of it

## Phase three D

### The whole ERP planned

- **Next** — Plan every app of the ERP
- **Next** — Build the apps: Inventory and Purchase, Manufacturing, Sales and CRM, HR

## Phase four

### A VS Code toolset for Strata

- **Next** — Decide what the toolset does and for whom: working on Strata itself, and on apps for it
- **Next** — Build from VS Code, with every error and warning shown at its line
- **Next** — Names filled in as they are typed: models, fields, methods, and in view and data files
- **Next** — Hints on what a thing is and does, and going to where it is written
- **Next** — A larger piece of work made as several apps at once, not always one: a main app and the apps beside it that depend on it (as Odoo has sale, sale_stock, sale_project), each with as many models and files as it needs

## Phase five

### Accounting and growing

- **Next** — Accounting that matches Odoo Enterprise 18
- **Next** — Bring in an Odoo database
- **Next** — Upgrades that are rehearsed on a copy first, and keep what people changed
- **Next** — Servers that can be added and taken away around one central PostgreSQL, tried with 5,000 people at once
- **Next** — Offline swarm: several Stratas that install and work without internet, and share their changes when they see each other
- **Next** — Draft is a state: a State field on the record, a selection that starts at Draft, as in Odoo; nothing is kept beside the record
- **Next** — Login with the company's Microsoft or Google account
- **Done** — CMMC Level 2: a list of what meets it, what does not, and how to get there
- **Next** — The seven pieces of CMMC Level 2

## Phase six

### Audit log

- **Next** — Audit log, kept apart from the main database

## Phase seven

### The API for others

- **Next** — Pages that explain the API, made from the code
- **Next** — Firm rules for the API: pages, limits, several changes as one, what is phased out

## Phase eight

### Manufacturing

- **Next** — Decide what each part does, and how close to Odoo's MRP it stays
- **Next** — Firm and infirm jobs: a planned job is infirm until it is confirmed, and only firm jobs hold materials and machines
- **Next** — Process manufacturing: recipes by quantity and ratio, batches, yields and by-products, not only parts lists
- **Next** — A tooling app of its own: each tool's life tracked by use (cycles, hours, parts made), warned before it wears out, and taken out of jobs when it has
- **Next** — Scheduling that looks at when ordered materials will arrive, and starts no job before what it needs is there

## Later

### Later

- **Done** — A look of Strata's own, not like the other project called Strata: a copper core of rock as the mark, copper in place of green (the name stays)
- **Next** — The license text, written by a lawyer, before the first release: no reselling without permission, no use by governments, the military, or companies that work for them or make parts for them
- **Next** — Start screen of your own, and better KPIs
- **Next** — Other languages than English: the way texts are translated is kept ready, nothing is kept up until then
