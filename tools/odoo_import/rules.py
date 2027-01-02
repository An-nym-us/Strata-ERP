"""What one rule of the map says: a field, a table and the columns nobody may see."""

from __future__ import annotations

from dataclasses import dataclass


@dataclass(frozen=True)
class FieldSpec:
    type: str
    required: bool = False
    size: int | None = None
    digits: int | None = None
    choices: tuple[str, ...] | None = None


@dataclass(frozen=True)
class FieldRule:
    source: str
    target: str
    kind: str = "direct"  # direct, integer, decimal, boolean, date, datetime, selection, many2one, many2many, special
    target_table: str | None = None
    required: bool = False
    choices: tuple[str, ...] | None = None
    special: str = ""
    translated: bool = False
    values: tuple[tuple[str, str], ...] = ()  # what Odoo calls a choice, and what Strata calls it
    late: bool = False  # a link written once every record is there: two records may point at each other
    made: bool = False  # worked out from other columns (adapt.py): the backup need not have one of this name
    belongs: bool = False  # what it names has to come along: without it the record would mean something else
    follows: bool = False  # the server works it out anew from the record's links: another value there is no mistake
    keep_empty: bool = False  # empty says something of its own ("of every company"), where the server would fill in a default


@dataclass(frozen=True)
class TableRule:
    table: str
    target_model: str | None
    mode: str  # carried, matched_only, left_out, computed
    reason: str = ""
    order: int = 100
    fields: tuple[FieldRule, ...] = ()
    expected_columns: tuple[str, ...] = ()
    hierarchy_column: str | None = None
    match_column: str | None = None
    match_target_field: str | None = None
    special: str = ""
    # Columns that stay behind although Strata has a field of their name, each with the reason.
    leave: tuple[tuple[str, str], ...] = ()
    # Rows that stay behind: a column, its value ("*": any), the reason.
    skip_rows: tuple[tuple[str, str, str], ...] = ()
    # Records that come with the app are the same on both sides: found by the name the app gave them (module.name).
    shipped: bool = False
    # The column naming the record these are a part of. One the server had, or made by itself, has its own parts.
    part_of: str = ""
    # Records the server makes by itself with one of this table: the column that names each, and its table.
    twins: tuple[tuple[str, str], ...] = ()


@dataclass(frozen=True)
class RelationRule:
    """A table of nothing but links: which column names whose record, and the field of the first that lists the second."""

    table: str
    source_table: str
    source_columns: tuple[str, ...]  # the names it has had; the first that is there counts
    target_table: str
    target_columns: tuple[str, ...]
    field: str


def fields_of(*rules: FieldRule) -> tuple[FieldRule, ...]:
    return tuple(rules)


def field_rule(source: str, target: str, kind: str = "direct", **kwargs: object) -> FieldRule:
    return FieldRule(source=source, target=target, kind=kind, **kwargs)
