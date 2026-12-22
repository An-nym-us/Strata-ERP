# Write an app

Models, inheritance, what an app needs, and what stays the same between versions.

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

  ![How Super() walks the chain of overrides and comes back](pictures/method-chain.gif)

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

### How Odoo's inheritance works in compiled code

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

## App dependencies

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

### Apps while the server runs

The Apps screen (home, for whoever holds Settings) lists every app in the folder with Install, Upgrade and Uninstall. Running requests finish (30 s at most), new ones
wait a moment, nobody is logged out; if it fails, everything is as before. A library comes from the server's own disk, never from a browser: put it into the
apps folder and press "Look for new apps". One built without the server's protections is refused unless "run anyway" is chosen for it.

A newer version is a file beside the old one (`sale-1.3.dll` beside `sale.dll`) and runs once Upgrade is pressed; the older file can go after the next start.
Uninstalling **deletes the app's tables with all their records**: the screen says how many of what and asks for the app's name to be typed. There is no way back but a
backup. Open pages show the old menus until they are loaded again.

## What stays as it is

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
(`Host.h`, `Server.h`, `src/`), and the wording of messages. [CHANGES.md](../CHANGES.md) says what each interface added.
The headers of [include/Strata](../include/Strata) are everything an app may use.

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

## Use it from a host program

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

## Transactions and threads

Everything done through an environment is one transaction: nobody else sees it until `Env.Commit()`; `Env.Rollback()`, or closing the environment, throws it
away. `Env.Atomic([&] { ... })` makes one step all-or-nothing inside it.

An environment takes a connection from a pool while its transaction lasts and is used by one thread at a time; any number of threads may open
environments at once. Services with database or process scope are shared and guard their own data. Apps may be installed or removed while environments are
open; these keep the classes they were opened with.
