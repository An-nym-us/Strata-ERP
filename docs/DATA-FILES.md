# Data files, upgrades and translations

What an app brings along beside its code.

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

## Data files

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

## Upgrades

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

## Sequences, scheduled jobs, system parameters

```cpp
Order.Name = FIrSequence::Next(Env(), "sale.order");     // "S00042"; each number is given once, with no gaps
Cast<FIrConfigParameter>(Env()["ir.config_parameter"]).SetParam("web.base.url", "https://example.com");
```

A scheduled job is a record of `ir.cron` that names a model and a method (`<field name="model">sale.order</field><field name="method">_cron_remind</field>`), how often,
and when next. `strata serve` looks every minute and runs the due ones as background jobs.

## Background jobs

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

## Settings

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

## Branches

A branch is a company with a parent (`res.company.parent_id`), switched on in Settings. It has from the companies above it their contacts and
currency rates, its parent's currency, and each setting it keeps no value of its own for; never anything of a sibling or of a company below.

- In a rule, `{"company_ids", ST_PARENT_OF, UserCompanies}` is "of the companies worked in, or of one above them"; `ST_IN` is "of exactly those". A `CheckCompany()` link
  may go to a record of a company above.
- A company's parent is set when it is made and does not change. Archiving a company archives its branches; one with branches cannot be deleted.
- Who has only the branch sees its parents' names and never learns of the other branches. Ticking a company ticks the branches of it the person has.

## Translations

The English in the code is the source, as in Unreal, and each language is one table.

```cpp
#define LOCTEXT_NAMESPACE "Sale"
throw FError(LOCTEXT("OverLimit", "The order is over the customer's credit limit"));
std::string Text = FLocText::Format(LOCTEXT("LineCount", "Order {0} has {1} lines"), Name, Count);
```

`strata gather apps/sale build/apps` collects every `LOCTEXT`, the labels, help texts and choices of the models, and the texts of views, menus and actions into
`i18n/sale.pot`, and brings each `i18n/<language>.po` in line with it. A text whose English changed shows in English until it is translated again. The language
is the context value `lang` (`"context": {"lang": "fr_BE"}`; `fr_BE` falls back to `fr`).
