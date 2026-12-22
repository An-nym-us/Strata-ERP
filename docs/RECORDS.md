# Fields and records

Fields, relations, searching, computed values, rules and big tables.

## Fields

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

### Currencies, companies and context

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

## Relations between models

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

## Searching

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

## Computed and related fields

The compute method is an ordinary method, which another app can override. The value is worked out again when anything named in `Depends` changes, lines added,
removed or moved included. Without `.Store()` it is worked out when read, and can be searched only when the app gives a search method; with it, it is a column. A
stored computed field of a newly installed app is filled in for the records that exist.

- A compute method can also give a list of records (a `One2many` or `Many2many` with `.Compute(...)`, not stored).
- `.Inverse("_inverse_x")` lets it be set: the method carries the value over to the fields it is worked out from. A related field with `.Readonly(false)` writes
  to the record it reads from. Only a computed field that can be set may be `.Required()`.
- **A worked-out value a person may overwrite**, in place of most `onchange` methods:
  `FFloat Price = Float("price").Compute("_compute_price").Depends({"product_id"}).Store().Readonly(false);`. What was given stays until something it depends on changes.
- **`Depends` is checked**: a compute method that reads a field its `Depends` does not name stops with an error that says which.

### When something changes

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

## Rules, copies, forms and lists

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

## Big tables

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
([bench/odoo](../bench/odoo/bench_odoo.py); Strata 2026-12-12, mean of two runs):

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

On records already in memory ([bench/Ops.cpp](../bench/Ops.cpp)) Strata's own code is 6 to 270 times faster. More: [bench/lists](../bench/lists/lists.mjs) for long lists,
`strata_bench` for single calls.

A list on the screen draws the rows in sight only. It asks for the first 80 records, then once for the ids of the first 100,000 in order, then for 80
records at a time by their ids where one looks; the arrows go on to the next 100,000.
