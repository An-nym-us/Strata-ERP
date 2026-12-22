# Screens

Views, actions, menus and the web client.

## Views, actions and menus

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

A view is checked when it is saved, for a data file at install: well-formed, every change finds its place, every `<field>` is a field of the model. A
model nobody wrote a view for gets a plain list, form and search. A button (or a board card's `<a>`) with `type="object"` names a method the model has, not
starting with `_` and taking no arguments; in a field's sub-view it is the linked model's. In a form, `<label for="x">` names a field that is in the form, and
a label with neither `for` nor `string` is refused.

| For a client | |
| --- | --- |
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
- **`<kanban>`**: a card is written in `<card>` and its menu in `<menu>` (no QWeb: no layout holds code), with `default_group_by`, `highlight_color`, `quick_create`, `<progressbar>`.
  `GroupExpand("<method>")` on a many2one gives the groups to show although they are empty (`read_group` with `"expand": true`).
- **`<activity>`**: what is planned as a table: `<activity><field name="project_id"/></activity>`, and `activity` in the action's `view_mode`.
- `create="0"`, `edit="0"`, `delete="0"` on a `<list>` or `<form>` take buttons away; they never give a right.
- A button with `type="action"` and `name="%(app.action)d"` opens another screen, with the record's `active_id` in its conditions and defaults.
- In a search view, filters next to each other are alternatives; a `<separator/>` starts a set that must hold as well.
- `precision="minute"` (second, minute, hour, day) or `options="{'show_seconds': False}"` says how exact a time is shown; `widget="float_time"` shows and takes hours as 7:30.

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

### The chatter: messages, changes and activities on a record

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
| read messages and activities, comment, write a note, follow | whoever may open the record |
| plan, change, tick off an activity | whoever may change the record |
| change or delete a comment or a note | the one who wrote it |
| be named with `@`, be given an activity | whoever may open the record; nobody else is offered |
| see the old and new value of a field kept for some roles | those roles |

Messages are written only by the methods `message_post(body, "comment" or "note", [user ids])`, `message_update`, `message_delete`, `message_subscribe` and
`message_unsubscribe`. A comment goes to the followers' inboxes, a note only to the people it names; who asks for it is told by email instead
([Email](FEATURES.md#email)). `tracking_disable` in the context, from code only, keeps all of it silent.

For other apps with the same need:

| | |
|---|---|
| `One2many("message_ids", "mail.message", "res_id").OwnTable()` | on an abstract model: each model that takes it gets a line model of its own, `<model>.<last word>`, whose rights are those of the record it belongs to |
| `_by_code = true` | the model is written by its methods under sudo alone, whatever the access rights say |
| `Relation("%_follower_rel", ...)` | `%` is the model's own table, so that each has its own relation table |
| `.Tracking()`, `.Assigns()`, `FieldsWith("tracking")` | marks on fields, and the fields with a mark that the user may see |
| `Records.AllowedFor(uid, EPerm::Read)` | those of the records another user may read |

## The web client

`client/` is a Vue 3 application that draws the installed apps from the menu, the window actions and the views the server sends. Nothing is written in
JavaScript per app.

```
cd client && npm ci && npm run build && cd ..
createdb mydb
build/strata serve build/apps -d mydb --install sale --client client/dist
```

A PostgreSQL database is required ([strata.conf](SERVER.md#the-settings-file-strataconf) says how to reach it): every save is in it before it is answered, and without one the
server does not start.

Then open `http://127.0.0.1:8700/` and log in: the first time as `admin` with the password `admin`, which the next screen has you replace. While working on the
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

### Live screens

What somebody else saves shows by itself on every open screen, within a few seconds. Nothing in a model, an app or a view says so. The answer to a
question comes with a sealed note of what it was made from; the client sends the notes of all that is on screen every 1 to 4 seconds (`POST /api/live`), and only
what changed is asked again, with that person's rights.

- A changed row changes in place and lights up. New rows wait behind "3 new" while the screen is being used. A form does not change by itself: it says who
  saved the record and offers the new version, and shows who else has it open. What a person changed themselves is never offered to them: the server
  says with an answer whether they had a hand in it (`mine`), and it simply shows.
- A view asks with `live.ask` (from `useSearch`, or `useLive` in `client/src/server/live.js`). A question asked once says why in a comment `// asked once: ...`; a test
  refuses any other.
- Saving waits for none of it. With 5,000 open screens and ten saves a second a change showed after 1.8 s (half) to 3.9 s (95 of 100); measure with
  `node tools/journeys/crowd.mjs <build folder> --db "postgres:..."`.
- The switch is "Live Screens" in the settings. What a window asks by itself is sent with `Asked-By-Itself: 1` and does not keep a login alive.
- Not heard: what another program, or another Strata server, writes into the database; a linked record that only a condition looks at, for totals.
