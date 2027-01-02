# Buttons in views

What a `<button>` of a view does and where it may stand. The rest of what views say is in [README.md](../README.md), under "Views, actions and menus".

| `type` | `name` | What a press does |
|---|---|---|
| `object` | a method of the model | calls it on the records |
| `action` | `%(app.action)d`, the number of a window | opens the window, with the record as `active_id` |
| `action` | `ir.actions.server,12` or `ir.actions.server,app.action` | runs that server action on the records |

`confirm="..."` asks first. `icon` names one of the pictures of the smart buttons, and `help` is the tip; a button that is a picture alone should have one, as
that is its name for a screen reader.

## A button that runs a server action

After the comma stands the action's number or its external name, as in the `action` of a menu entry:

```xml
<button type="action" name="ir.actions.server,sale.action_remind" string="Remind"/>
```

- It may stand in a form (its `<header>`, its button box, its body), in the `<header>` of a list, among the columns of a list, in the same two places of the lines
  inside a form, and on the card of a board or in its menu.
- **When the view is saved** the action has to be there, and be one for the model of the place the button stands in: for lines that is the model of the lines. Otherwise
  the view is refused. An action that is deleted later takes its button along, and the view goes on working.
- **Who gets the button**: whoever may run the action, by its roles, as in the menu "Actions". An action that only sets fields is offered to nobody who may not see one of them.
  Nobody is told of a button they do not get.
- **The action runs with the rights of whoever presses**, as from the menu "Actions", and is asked everything again then. The button gives no right.

## Which records a button is for

| Where it stands | The records |
|---|---|
| A form | The record. What was typed is saved first, and a new record too |
| The `<header>` of a list | Those picked. One that runs a server action is there before any is, and cannot be pressed yet |
| The `<header>` of lines in a form | The lines ticked |
| Among the columns, and on a card | That record alone |

Afterwards what is open is read again, or what the method or the action answered is opened.

## Buttons among the columns of a list

```xml
<list>
  <field name="name"/>
  <button type="object" name="begin" icon="tasks" help="Begin" invisible="state != 'draft'"/>
  <button type="action" name="ir.actions.server,app.action_remind" string="Remind"/>
</list>
```

- Buttons beside each other share one narrow cell without a heading. Pressing one does not open the row. On a phone they stand under what the card says.
- `invisible` is asked of each row; in lines the values of the record around them are `parent`, as in `parent.state == 'done'`. The fields it names are read, shown or not.
- A line that is not saved yet is saved first, with its record. If that is refused nothing runs.
- Where the lines are only read, buttons that call a method or run a server action are not there.

`invisible` on a button in a `<header>` is obeyed too. Over a list no record is there to ask, only `uid` and `context`: a condition that names more hides nothing. Over lines it names the record's
values as `parent`, like `parent.state == 'done'`.

## How many records a window shows

A button in the button box whose action is a window may say `counts="1"`:

```xml
<div name="button_box">
  <button type="action" name="%(app.action_late_tasks)d" counts="1" string="Late Tasks"/>
</div>
```

- It shows how many records the window has for this record, by the window's own `domain` with `active_id`, `active_ids` and `uid` filled in. Filters the window starts with
  (`search_default_...`) are not counted, as anybody may take them off.
- Only records the reader may see are counted, up to 10,000, then it says "10,000+".
- All the numbers of a form come with one request, those of its other smart buttons too: a hundred at the most. Any more show their words alone.
- There is no number where the reader may not open the window, and none where the `domain` is more than plain values and those three names, such as a calculation or a day like `today -7d`.
  The button itself works all the same.
