"""The order the tables are uploaded in: what a link names comes before the record that has the link."""

from __future__ import annotations

import sqlite3

from .mapping import TABLES
from .staging import add_issue

Waits = dict[str, dict[str, bool]]  # table -> the tables it waits for, and whether every link to them may be written later


def _waits(connection: sqlite3.Connection, carried: set[str]) -> Waits:
    waits: Waits = {name: {} for name in carried}
    for table, column, target_table, required in connection.execute(
        "SELECT table_name,source_column,target_table,required FROM plan_fields WHERE selected=1 AND target_table!=''"
    ):
        if table in carried and target_table in carried and table != target_table:
            rule = TABLES.get(table)
            needed = bool(required) or any(item.source == column and (item.required or item.belongs) for item in (rule.fields if rule else ()))
            waits[table][target_table] = waits[table].get(target_table, True) and not needed
    for name in carried & TABLES.keys():
        for _column, twin in TABLES[name].twins:  # what a record makes for itself is there once it is
            if twin in carried:
                waits[twin][name] = False
    return waits


def _in_a_circle(name: str, waits: Waits) -> bool:
    seen: set[str] = set()
    ahead = list(waits[name])
    while ahead:
        table = ahead.pop()
        if table == name:
            return True
        if table in waits and table not in seen:
            seen.add(table)
            ahead.extend(waits[table])
    return False


def order_plan_tables(connection: sqlite3.Connection) -> None:
    """Number the carried tables; where links go in a circle, those that may be empty are written last (plan_links.py)."""
    rank = {name: (int(order), name) for name, order in connection.execute(
        "SELECT table_name,order_no FROM plan_tables WHERE status='carried'")}
    waits = _waits(connection, set(rank))
    ordered: list[str] = []
    while waits:
        left = sorted(waits, key=rank.__getitem__)
        following = next((name for name in left if not waits[name]), None)
        if following is None:
            following = next((name for name in left if all(waits[name].values()) and _in_a_circle(name, waits)), None)
            if following is None:
                add_issue(connection, "warning", "table_dependency_cycle",
                          "these tables need one another; some of their rows may be left out: " + ", ".join(left))
                ordered.extend(left)
                break
            for target in waits[following]:
                connection.execute(
                    "UPDATE plan_fields SET selected=0,transform='late' WHERE table_name=? AND target_table=?", (following, target))
        ordered.append(following)
        del waits[following]
        for others in waits.values():
            others.pop(following, None)
    for position, table in enumerate(ordered, 1):
        connection.execute("UPDATE plan_tables SET order_no=? WHERE table_name=?", (position * 10, table))
    connection.commit()
