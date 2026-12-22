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

If the build can't find PostgreSQL or OpenSSL, see [Build Strata](docs/BUILDING.md). For a real server, see
[Run a server](docs/SERVER.md) and the [installers](installer/README.md).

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
Start with [Write an app](docs/WRITING-APPS.md).

## Documentation

| To… | Read |
| --- | --- |
| build and test Strata | [Build Strata](docs/BUILDING.md) |
| set up and run a server | [Run a server](docs/SERVER.md) |
| watch several servers at once | [The monitor](monitor/README.md) |
| write an app | [Write an app](docs/WRITING-APPS.md) |
| work with fields, searches and rules | [Fields and records](docs/RECORDS.md) |
| decide who sees what | [Companies, users and roles](docs/ACCESS.md) |
| add menus and views | [Screens](docs/SCREENS.md) |
| ship data, upgrades and translations | [Data files](docs/DATA-FILES.md) |
| use email, printing, files and the help desk | [Features](docs/FEATURES.md) |
| click through the newer features step by step | [Trying it out](docs/TRYING.md) |
| see what is new and what comes next | [Changes](CHANGES.md) and [Timeline](TIMELINE.md) |

## Security

Found a hole? Please report it privately: [SECURITY.md](SECURITY.md).

## License

Free to use, change and host for your own organization. You may not sell it, use it for military or harmful purposes, or host it for
others without written approval. The [license](LICENSE.md) has the exact terms.
