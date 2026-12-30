"""Streaming reader for pg_dump plain SQL: CREATE TABLE, COPY text and foreign keys.

Only the small DDL statements are collected. COPY data is handed out row by row, and every other
SQL statement is counted and skipped without being executed.
"""

from __future__ import annotations

from dataclasses import dataclass, field
import re
from typing import Iterable

from .copy_text import CopyRowError, decode_copy_row


class DumpRefused(ValueError):
    """The dump uses a form this importer deliberately does not parse."""


@dataclass(frozen=True)
class ColumnDefinition:
    name: str
    sql_type: str


@dataclass(frozen=True)
class ForeignKey:
    table: str
    column: str
    target_table: str
    target_column: str


@dataclass
class ParseSummary:
    tables: int = 0
    copy_blocks: int = 0
    rows: int = 0
    skipped_statements: int = 0
    statement_kinds: dict[str, int] = field(default_factory=dict)
    errors: list[str] = field(default_factory=list)
    last_nonempty_line: str = ""
    had_copy_block: bool = False


_IDENTIFIER = r'(?:"(?:[^"]|"")*"|[A-Za-z_][A-Za-z0-9_$]*)'
_QUALIFIED = rf"({_IDENTIFIER}(?:\s*\.\s*{_IDENTIFIER})?)"
_CREATE_TABLE = re.compile(rf"^CREATE\s+(?:UNLOGGED\s+)?TABLE\s+(?:IF\s+NOT\s+EXISTS\s+)?{_QUALIFIED}\s*\(", re.IGNORECASE | re.DOTALL)
_INHERITS = re.compile(r"^\s*INHERITS\s*\((.*?)\)", re.IGNORECASE | re.DOTALL)
# pg_dump puts these two around a dump since 2025, for psql alone; they carry no data.
_PSQL_GUARD = re.compile(r"^\\(?:un)?restrict\s+[A-Za-z0-9]+\s*$")
_ALTER_FK = re.compile(
    rf"^ALTER\s+TABLE\s+(?:ONLY\s+)?{_QUALIFIED}\s+ADD\s+(?:CONSTRAINT\s+{_IDENTIFIER}\s+)?"
    rf"FOREIGN\s+KEY\s*\(([^)]*)\)\s*REFERENCES\s+{_QUALIFIED}\s*\(([^)]*)\)",
    re.IGNORECASE | re.DOTALL,
)


def unquote_identifier(text: str) -> str:
    """Turn one PostgreSQL identifier into its actual name."""
    text = text.strip()
    if len(text) >= 2 and text[0] == '"' and text[-1] == '"':
        return text[1:-1].replace('""', '"')
    return text.lower()


def qualified_name(text: str) -> str:
    """Strip a schema qualifier and unquote the table name."""
    parts = _split_qualified(text)
    return unquote_identifier(parts[-1]) if parts else ""


def _split_qualified(text: str) -> list[str]:
    parts: list[str] = []
    start = 0
    quoted = False
    index = 0
    while index < len(text):
        char = text[index]
        if char == '"':
            if quoted and index + 1 < len(text) and text[index + 1] == '"':
                index += 2
                continue
            quoted = not quoted
        elif char == "." and not quoted:
            parts.append(text[start:index].strip())
            start = index + 1
        index += 1
    parts.append(text[start:].strip())
    return [part for part in parts if part]


def _split_top_level(text: str) -> list[str]:
    parts: list[str] = []
    start = 0
    depth = 0
    quoted = False
    single = False
    index = 0
    while index < len(text):
        char = text[index]
        if quoted:
            if char == '"':
                if index + 1 < len(text) and text[index + 1] == '"':
                    index += 2
                    continue
                quoted = False
        elif single:
            if char == "'":
                if index + 1 < len(text) and text[index + 1] == "'":
                    index += 2
                    continue
                single = False
        elif char == '"':
            quoted = True
        elif char == "'":
            single = True
        elif char == "(":
            depth += 1
        elif char == ")":
            depth -= 1
        elif char == "," and depth == 0:
            parts.append(text[start:index].strip())
            start = index + 1
        index += 1
    parts.append(text[start:].strip())
    return [part for part in parts if part]


def _inside_create_parens(statement: str) -> str | None:
    match = _CREATE_TABLE.match(statement.strip())
    if not match:
        return None
    start = match.end()
    depth = 1
    quoted = False
    single = False
    index = start
    while index < len(statement):
        char = statement[index]
        if quoted:
            if char == '"':
                if index + 1 < len(statement) and statement[index + 1] == '"':
                    index += 2
                    continue
                quoted = False
        elif single:
            if char == "'":
                if index + 1 < len(statement) and statement[index + 1] == "'":
                    index += 2
                    continue
                single = False
        elif char == '"':
            quoted = True
        elif char == "'":
            single = True
        elif char == "(":
            depth += 1
        elif char == ")":
            depth -= 1
            if depth == 0:
                return statement[start:index]
        index += 1
    return None


def parse_create_table(statement: str) -> tuple[str, list[ColumnDefinition]] | None:
    """Return table name and ordinary columns from a CREATE TABLE statement."""
    text = statement.strip().rstrip(";").strip()
    match = _CREATE_TABLE.match(text)
    inside = _inside_create_parens(text)
    if not match or inside is None:
        return None
    table = qualified_name(match.group(1))
    columns: list[ColumnDefinition] = []
    constraint_starts = {"CONSTRAINT", "PRIMARY", "UNIQUE", "CHECK", "FOREIGN", "EXCLUDE", "LIKE"}
    for part in _split_top_level(inside):
        first_match = re.match(rf"\s*({_IDENTIFIER})", part)
        if not first_match:
            continue
        raw_name = first_match.group(1)
        if raw_name.upper() in constraint_starts and not raw_name.startswith('"'):
            continue
        name = unquote_identifier(raw_name)
        rest = part[first_match.end() :].strip()
        # The SQL type ends where a column constraint begins.
        stop = re.search(
            r"\s+(?:COLLATE|NOT\s+NULL|NULL|DEFAULT|PRIMARY\s+KEY|UNIQUE|CHECK|REFERENCES|GENERATED)\b",
            rest,
            re.IGNORECASE,
        )
        sql_type = (rest[: stop.start()] if stop else rest).strip().lower()
        columns.append(ColumnDefinition(name=name, sql_type=sql_type))
    return table, columns


def parse_parents(statement: str) -> list[str]:
    """The tables whose columns this one takes over (Odoo's actions all stand on ir_actions)."""
    text = statement.strip()
    inside = _inside_create_parens(text)
    match = _CREATE_TABLE.match(text)
    if match is None or inside is None:
        return []
    inherits = _INHERITS.match(text[match.end() + len(inside) + 1 :])
    return [qualified_name(part) for part in _split_top_level(inherits.group(1))] if inherits else []


def _with_parent_columns(
    statement: str, own: list[ColumnDefinition], created: dict[str, list[ColumnDefinition]]
) -> list[ColumnDefinition]:
    """A table's columns as PostgreSQL orders them: the parents' first, each name once."""
    columns: dict[str, ColumnDefinition] = {}
    for parent in parse_parents(statement):
        for column in created.get(parent, []):
            columns.setdefault(column.name, column)
    for column in own:
        columns.setdefault(column.name, column)
    return list(columns.values())


def _read_identifier_part(text: str, position: int) -> tuple[str, int]:
    while position < len(text) and text[position].isspace():
        position += 1
    if position >= len(text):
        return "", position
    if text[position] == '"':
        end = position + 1
        while end < len(text):
            if text[end] == '"':
                if end + 1 < len(text) and text[end + 1] == '"':
                    end += 2
                    continue
                return text[position : end + 1], end + 1
            end += 1
        return "", position
    end = position
    while end < len(text) and (text[end].isalnum() or text[end] in "_$"):
        end += 1
    return text[position:end], end


def _read_qualified_name(text: str, position: int) -> tuple[str, int]:
    first, cursor = _read_identifier_part(text, position)
    if not first:
        return "", position
    while cursor < len(text) and text[cursor].isspace():
        cursor += 1
    if cursor < len(text) and text[cursor] == ".":
        second, cursor = _read_identifier_part(text, cursor + 1)
        if not second:
            return "", position
        return first + "." + second, cursor
    return first, cursor


def _copy_columns(text: str, position: int) -> tuple[list[str] | None, int] | None:
    while position < len(text) and text[position].isspace():
        position += 1
    if position >= len(text) or text[position] != "(":
        return None, position
    start = position + 1
    quoted = False
    depth = 1
    index = start
    while index < len(text):
        char = text[index]
        if quoted:
            if char == '"':
                if index + 1 < len(text) and text[index + 1] == '"':
                    index += 2
                    continue
                quoted = False
        elif char == '"':
            quoted = True
        elif char == "(":
            depth += 1
        elif char == ")":
            depth -= 1
            if depth == 0:
                columns = [unquote_identifier(part) for part in _split_top_level(text[start:index])]
                return columns, index + 1
        index += 1
    return None, position


def parse_copy_header(statement: str) -> tuple[str, list[str] | None] | None:
    """Return the table and optional column list of a COPY FROM stdin statement."""
    text = statement.strip()
    prefix = re.match(r"^COPY\s+", text, re.IGNORECASE)
    if not prefix:
        return None
    raw_table, cursor = _read_qualified_name(text, prefix.end())
    if not raw_table:
        return None
    columns, cursor = _copy_columns(text, cursor) or (None, cursor)
    tail = text[cursor:].strip()
    if not re.match(r"^FROM\s+stdin\s*;?$", tail, re.IGNORECASE):
        return None
    return qualified_name(raw_table), columns


def parse_foreign_key(statement: str) -> ForeignKey | None:
    """Return one FOREIGN KEY constraint, if the ALTER TABLE statement carries one."""
    match = _ALTER_FK.match(statement.strip())
    if not match:
        return None
    source_columns = _split_top_level(match.group(2))
    target_columns = _split_top_level(match.group(4))
    if not source_columns or len(source_columns) != len(target_columns):
        return None
    # A composite link is checked one column at a time by this first version.
    return ForeignKey(
        table=qualified_name(match.group(1)),
        column=unquote_identifier(source_columns[0]),
        target_table=qualified_name(match.group(3)),
        target_column=unquote_identifier(target_columns[0]),
    )


class _StatementBuffer:
    """Collects SQL text until a top-level semicolon, ignoring comments and quoted semicolons."""

    def __init__(self) -> None:
        self.parts: list[str] = []
        self.state = "normal"
        self.dollar_tag = ""
        self.has_code = False
        self.size = 0

    def empty(self) -> bool:
        return not self.parts

    def reset(self) -> None:
        self.parts = []
        self.state = "normal"
        self.dollar_tag = ""
        self.has_code = False
        self.size = 0

    def feed(self, line: str) -> list[str]:
        self.size += len(line)
        if not self.parts and line.lstrip().upper().startswith("INSERT"):
            raise DumpRefused(
                "dump.sql stores rows as INSERT statements. Restore or export it as plain SQL "
                "with COPY blocks (Odoo Database Manager's zip backup); an INSERT dump is refused."
            )
        stripped = line.strip()
        if not self.parts and (not stripped or stripped.startswith("--")):
            return []
        completed: list[str] = []
        start = 0
        tail_end = len(line)
        index = 0
        while index < len(line):
            char = line[index]
            nxt = line[index + 1] if index + 1 < len(line) else ""
            if self.state == "line_comment":
                break
            if self.state == "block_comment":
                if char == "*" and nxt == "/":
                    self.state = "normal"
                    index += 2
                else:
                    index += 1
                continue
            if self.state == "single":
                if char == "\\":
                    index += 2
                    continue
                if char == "'":
                    if nxt == "'":
                        index += 2
                        continue
                    self.state = "normal"
                index += 1
                continue
            if self.state == "double":
                if char == '"':
                    if nxt == '"':
                        index += 2
                        continue
                    self.state = "normal"
                index += 1
                continue
            if self.state == "dollar":
                if line.startswith(self.dollar_tag, index):
                    index += len(self.dollar_tag)
                    self.state = "normal"
                else:
                    index += 1
                continue
            if char == "-" and nxt == "-":
                self.state = "line_comment"
                tail_end = index
                break
            if char == "/" and nxt == "*":
                self.state = "block_comment"
                index += 2
                continue
            if char == "'":
                self.state = "single"
                index += 1
                continue
            if char == '"':
                self.state = "double"
                index += 1
                continue
            if char == "$":
                tag_match = re.match(r"\$[A-Za-z_][A-Za-z0-9_]*\$|\$\$", line[index:])
                if tag_match:
                    self.dollar_tag = tag_match.group(0)
                    self.state = "dollar"
                    index += len(self.dollar_tag)
                    continue
            if char == ";":
                self.parts.append(line[start : index + 1])
                completed.append("\n".join(self.parts))
                self.reset()
                start = index + 1
            index += 1
        if self.state == "line_comment":
            self.state = "normal"
        if self.parts or start < tail_end:
            tail = line[start:tail_end]
            if tail.strip() or self.parts:
                self.parts.append(tail)
        return completed


@dataclass
class DumpCallbacks:
    """Methods called by the parser while streaming the dump."""

    on_create_table: object
    on_foreign_key: object
    on_copy_header: object
    on_copy_row: object
    on_copy_end: object
    on_skip_statement: object


def parse_dump(lines: Iterable[str], callbacks: DumpCallbacks) -> ParseSummary:
    """Stream lines of dump.sql through callbacks and return parse diagnostics."""
    summary = ParseSummary()
    buffer = _StatementBuffer()
    in_copy = False
    copy_table = ""
    copy_columns: list[str] = []
    copy_row = 0
    line_number = 0
    created_columns: dict[str, list[ColumnDefinition]] = {}

    def begin_statement(statement: str) -> None:
        nonlocal in_copy, copy_table, copy_columns, copy_row
        head = statement.lstrip().split(None, 1)[0].upper() if statement.lstrip() else ""
        if head == "INSERT":
            raise DumpRefused(
                "dump.sql stores rows as INSERT statements. Restore or export it as plain SQL "
                "with COPY blocks (Odoo Database Manager's zip backup); an INSERT dump is refused."
            )
        create = parse_create_table(statement)
        if create is not None:
            table, columns = create
            columns = _with_parent_columns(statement, columns, created_columns)
            created_columns[table] = columns
            summary.tables += 1
            callbacks.on_create_table(table, columns)
            return
        copy = parse_copy_header(statement)
        if copy is not None:
            copy_table, declared = copy
            copy_columns = declared or [column.name for column in created_columns.get(copy_table, [])]
            if not copy_columns:
                summary.errors.append(
                    f"COPY for table '{copy_table}' has no column list and no earlier CREATE TABLE"
                )
            in_copy = True
            copy_row = 0
            summary.copy_blocks += 1
            summary.had_copy_block = True
            callbacks.on_copy_header(copy_table, copy_columns or None)
            return
        foreign = parse_foreign_key(statement)
        if foreign is not None:
            callbacks.on_foreign_key(foreign)
            return
        summary.skipped_statements += 1
        summary.statement_kinds[head or "(empty)"] = summary.statement_kinds.get(head or "(empty)", 0) + 1
        callbacks.on_skip_statement(statement, head)

    for raw_line in lines:
        line_number += 1
        line = raw_line.rstrip("\n")
        if line.endswith("\r"):
            line = line[:-1]
        if not in_copy and buffer.empty() and _PSQL_GUARD.match(line):
            continue
        if line.strip().strip("-"):  # pg_dump draws an empty comment line below its last words
            summary.last_nonempty_line = line.strip()
        if in_copy:
            if line == r"\.":
                in_copy = False
                callbacks.on_copy_end(copy_table, copy_row)
                continue
            copy_row += 1
            summary.rows += 1
            if not copy_columns:
                summary.errors.append(f"line {line_number}: COPY row for table '{copy_table}' has no columns")
                callbacks.on_copy_row(copy_table, copy_row, None)
                continue
            try:
                row = decode_copy_row(line, len(copy_columns), copy_row)
            except CopyRowError as error:
                summary.errors.append(f"line {line_number}: {error}")
                callbacks.on_copy_row(copy_table, copy_row, None)
                continue
            except Exception as error:  # CopyTextError with line number
                summary.errors.append(f"line {line_number}: {error}")
                callbacks.on_copy_row(copy_table, copy_row, None)
                continue
            callbacks.on_copy_row(copy_table, copy_row, row)
            continue
        completed = buffer.feed(line)
        if buffer.size > 16 * 1024 * 1024:
            raise DumpRefused(
                "a single SQL statement other than a COPY block is larger than 16 MB; this importer "
                "reads plain-SQL Odoo dumps that keep row data in COPY blocks."
            )
        for statement in completed:
            begin_statement(statement)
        if in_copy:
            continue
    if in_copy:
        summary.errors.append(
            f"COPY block for table '{copy_table}' was not ended by a line containing only \\.; "
            "it is cut off"
        )
    if not buffer.empty():
        leftover = "\n".join(buffer.parts).strip()
        if leftover and not leftover.startswith("--"):
            summary.errors.append("dump.sql ends inside a SQL statement; it is cut off")
    if not summary.last_nonempty_line:
        summary.errors.append("dump.sql is empty")
    return summary
