"""Find what the server has already: the records its apps brought, its warehouses and the logins of its people.

What is found is linked to and never changed. A new warehouse makes its places, operation types and routes by itself:
Odoo's are noted here as the twins of those, and paired with them once the warehouse is there (upload.py).
"""

from __future__ import annotations

import json
from typing import TYPE_CHECKING

from .mapping import TABLES
from .rules import TableRule
from .server import ServerError
from .staging import add_issue
from .values import parse_link_id

if TYPE_CHECKING:
    from .plan import PlanContext

NO_NAMES = (
    "this API key's user may not read which records came with the server's apps, so Odoo's own could not be told from "
    "new ones and would be made twice. Use the key of an administrator."
)


def server_id_of(value: object) -> int | None:
    """The number in a link the server sent."""
    number = value.get("id") if isinstance(value, dict) else value
    return number if isinstance(number, int) and not isinstance(number, bool) else None


def _staged(ctx: PlanContext, table: str) -> list[tuple[int, dict]]:
    return [
        (odoo_id, json.loads(data))
        for odoo_id, data in ctx.connection.execute(
            "SELECT odoo_id,data_json FROM staged_rows WHERE table_name=? AND odoo_id IS NOT NULL ORDER BY odoo_id", (table,)
        )
    ]


def _note_match(ctx: PlanContext, table: str, odoo_id: int, server_id: int) -> None:
    ctx.connection.execute(
        "INSERT OR IGNORE INTO matched_records(table_name,odoo_id,target_model,server_id) VALUES(?,?,?,?)",
        (table, odoo_id, TABLES[table].target_model, server_id),
    )


def _matched(ctx: PlanContext, table: str, raw: object) -> int | None:
    row = ctx.connection.execute(
        "SELECT server_id FROM matched_records WHERE table_name=? AND odoo_id=?", (table, parse_link_id(raw))
    ).fetchone()
    return int(row[0]) if row else None


def read_shipped_names(ctx: PlanContext, rules: list[TableRule]) -> list[dict] | None:
    """The names the server's apps gave their records of these models; None where the key may not read them."""
    if "ir.model.data" not in ctx.model_names:
        return None
    try:
        return ctx.client.search(
            "ir.model.data", [["model", "in", sorted({"res.users", "stock.warehouse", *(str(rule.target_model) for rule in rules)})]], ["module", "name", "model", "res_id"]
        )
    except ServerError as error:
        if error.status not in (403, 404):
            raise
        return None


def _made_by_import(ctx: PlanContext, model: str) -> set[int]:
    """The records an earlier run made: they are filled in again, not taken for the server's own."""
    return {
        item["res_id"] for item in ctx.shipped_names or []
        if item.get("module") == "odoo_import" and item.get("model") == model and isinstance(item.get("res_id"), int)
    }


def match_shipped(ctx: PlanContext, rules: list[TableRule], names: list[dict]) -> None:
    """Pair the records that came with the apps on both sides by their names, whichever app has each here."""
    known: dict[tuple[str, str], list[tuple[str, int]]] = {}
    for item in names:
        if isinstance(item.get("res_id"), int):
            known.setdefault((str(item.get("model")), str(item.get("name"))), []).append((str(item.get("module")), item["res_id"]))
    tables = {rule.table.replace("_", "."): rule for rule in rules}
    for _number, row in _staged(ctx, "ir_model_data"):
        rule = tables.get(str(row.get("model") or ""))
        odoo_id = parse_link_id(row.get("res_id"))
        if rule is None or not odoo_id or odoo_id < 0:
            continue
        found = known.get((str(rule.target_model), str(row.get("name"))), [])
        same_app = [server_id for module, server_id in found if module == row.get("module")]
        chosen = same_app or [server_id for module, server_id in found if module != "odoo_import"]
        if len(chosen) == 1:
            _note_match(ctx, rule.table, odoo_id, chosen[0])


def match_logins(ctx: PlanContext) -> None:
    """Somebody who has a login on the server already is that person, whatever else the backup says of them."""
    own = _made_by_import(ctx, "res.users")
    there = {
        str(user["login"]).casefold(): user["id"]
        for user in ctx.client.search("res.users", [], ["id", "login"], active_test=False)
        if isinstance(user.get("id"), int) and user.get("login") and user["id"] not in own
    }
    skipped = {value for _column, value, _why in TABLES["res_users"].skip_rows}
    found = 0
    for odoo_id, row in _staged(ctx, "res_users"):
        login = str(row.get("login") or "")
        if login and login not in skipped and login.casefold() in there:
            _note_match(ctx, "res_users", odoo_id, there[login.casefold()])
            found += 1
    if found:
        add_issue(ctx.connection, "notice", "logins_there",
                  f"{found} people have a login on the server already: what is theirs goes to that login, which is not changed.", "res_users")


def match_warehouses(ctx: PlanContext) -> None:
    """A warehouse of the same company with the same name or short name is the same one."""
    own = _made_by_import(ctx, "stock.warehouse")
    there = [
        one for one in ctx.client.search("stock.warehouse", [], ["id", "name", "code", "company_id"], active_test=False)
        if one.get("id") not in own
    ]
    for odoo_id, row in _staged(ctx, "stock_warehouse"):
        company = _matched(ctx, "res_company", row.get("company_id"))
        for field in ("name", "code"):
            same = [
                one["id"] for one in there
                if company is not None and server_id_of(one.get("company_id")) == company
                and str(one.get(field) or "").casefold() == str(row.get(field) or "").casefold()
            ]
            if len(same) == 1:
                _note_match(ctx, "stock_warehouse", odoo_id, same[0])
                add_issue(ctx.connection, "notice", "warehouse_there",
                          f"stock_warehouse#{odoo_id} is on the server already: its places and operations are linked to as they are there.",
                          "stock_warehouse", odoo_id)
                break


def match_company_places(ctx: PlanContext) -> None:
    """The places every company has for what is lost, scrapped or made are the ones the server made for it."""
    own = _made_by_import(ctx, "stock.location")
    there = {
        (server_id_of(one.get("company_id")), str(one.get("usage")), str(one.get("name") or "").casefold()): one["id"]
        for one in ctx.client.search(
            "stock.location", [["usage", "in", ["inventory", "production"]]], ["id", "name", "usage", "company_id"], active_test=False
        )
        if one.get("id") not in own
    }
    # Where nothing is made for one company alone, all of them make their goods in the same place.
    making = [server_id for (company, usage, _name), server_id in there.items() if company is None and usage == "production"]
    for odoo_id, row in _staged(ctx, "stock_location"):
        company = _matched(ctx, "res_company", row.get("company_id"))
        found = there.get((company, str(row.get("usage")), str(row.get("name") or "").casefold()))
        if row.get("usage") == "production" and found is None and len(making) == 1:
            found = making[0]
        if company is not None and found is not None:
            _note_match(ctx, "stock_location", odoo_id, found)


def note_twins(ctx: PlanContext, rule: TableRule) -> None:
    """Which records of the backup are the ones a record of this table makes for itself."""
    for owner_id, row in _staged(ctx, rule.table):
        for column, table in rule.twins:
            odoo_id = parse_link_id(row.get(column))
            if odoo_id and odoo_id > 0:
                ctx.connection.execute(
                    "INSERT OR IGNORE INTO twins(table_name,odoo_id,owner_table,owner_id,column_name) VALUES(?,?,?,?,?)",
                    (table, odoo_id, rule.table, owner_id, column),
                )


def tell_of_closed_projects(ctx: PlanContext) -> None:
    """Who follows a record is not carried, and only the followers of such a project may see it."""
    closed = sum(row.get("privacy_visibility") in ("followers", "invited_users") for _odoo_id, row in _staged(ctx, "project_project"))
    if closed:
        add_issue(ctx.connection, "notice", "closed_projects",
                  f"{closed} project(s) are open to invited people only: invite them again on the server.", "project_project")


def match_closed(ctx: PlanContext, rule: TableRule) -> None:
    """What an earlier run brought and only the people named on it may see (a task without a project) stays as it is."""
    owners = {item.source for item in rule.fields if item.belongs}
    alone = {f"{rule.table}_{odoo_id}": odoo_id for odoo_id, row in _staged(ctx, rule.table) if not any(row.get(name) for name in owners)}
    model = str(rule.target_model)
    if not owners or not alone or "ir.model.data" not in ctx.model_names or ctx.shipped_names is None:
        return
    names = ctx.client.search("ir.model.data", [["module", "in", ["odoo_import"]], ["model", "in", [model]]], ["name", "res_id"])
    there = {item["res_id"]: alone[item["name"]] for item in names if item.get("name") in alone and isinstance(item.get("res_id"), int)}
    seen = {item["id"] for item in ctx.client.search(model, [["id", "in", sorted(there)]], ["id"], active_test=False)} if there else set()
    closed = sorted(set(there) - seen)
    for server_id in closed:
        _note_match(ctx, rule.table, there[server_id], server_id)
    if closed:
        add_issue(ctx.connection, "notice", "closed_to_key",
                  f"{len(closed)} row(s) of '{rule.table}' came along in an earlier run and stay as they are: only the people named on them may see them.",
                  rule.table)


def match_business(ctx: PlanContext) -> None:
    """All of the above for the tables that go along."""
    carried = {
        table: TABLES[table]
        for (table,) in ctx.connection.execute("SELECT table_name FROM plan_tables WHERE status='carried'").fetchall()
        if table in TABLES
    }
    shipped = [rule for rule in carried.values() if rule.shipped]
    match_shipped(ctx, shipped, ctx.shipped_names or [])
    for table, match in (
        ("res_users", match_logins), ("stock_warehouse", match_warehouses), ("stock_location", match_company_places),
        ("project_project", tell_of_closed_projects),
    ):
        if table in carried:
            match(ctx)
    for rule in carried.values():
        note_twins(ctx, rule)
        match_closed(ctx, rule)
    ctx.connection.commit()
