# Companies, users and roles

Who may see and change what.

## Several companies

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

## Users and roles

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

## What is not there for a user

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

## What a user may do and see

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
