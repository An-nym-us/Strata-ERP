"""Small synthetic Odoo-style backup builder used by the test suite."""

from __future__ import annotations

from dataclasses import dataclass, field
import gzip
import hashlib
import json
import os
from typing import Iterable
import zipfile


@dataclass
class Table:
    name: str
    columns: list[tuple[str, str]]
    rows: list[list[object]] = field(default_factory=list)


def quote_ident(name: str) -> str:
    return '"' + name.replace('"', '""') + '"'


def copy_cell(value: object) -> str:
    if value is None:
        return r"\N"
    text = str(value)
    out: list[str] = []
    for char in text:
        if char == "\\":
            out.append(r"\\")
        elif char == "\t":
            out.append(r"\t")
        elif char == "\n":
            out.append(r"\n")
        elif char == "\r":
            out.append(r"\r")
        elif char == "\b":
            out.append(r"\b")
        elif char == "\f":
            out.append(r"\f")
        elif char == "\v":
            out.append(r"\v")
        else:
            out.append(char)
    return "".join(out)


def dump_for(tables: Iterable[Table], *, extra_sql: str = "", footer: bool = True) -> list[str]:
    lines = ["-- PostgreSQL database dump", ""]
    for table in tables:
        cols = ", ".join(f"{quote_ident(name)} {sql}" for name, sql in table.columns)
        lines.append(f"CREATE TABLE public.{quote_ident(table.name)} ({cols});")
        lines.append(f"COPY public.{quote_ident(table.name)} ({', '.join(quote_ident(c) for c, _ in table.columns)}) FROM stdin;")
        for row in table.rows:
            lines.append("\t".join(copy_cell(value) for value in row))
        lines.append(r"\.")
        lines.append("")
    if extra_sql:
        lines.append(extra_sql)
    if footer:
        lines.append("-- PostgreSQL database dump complete")
    return lines


def create_backup(
    path: str,
    tables: Iterable[Table] | None = None,
    *,
    manifest: object | None = None,
    files: dict[str, bytes] | None = None,
    extra_entries: dict[str, bytes] | None = None,
    extra_sql: str = "",
    dump_lines: list[str] | None = None,
    footer: bool = True,
) -> str:
    tables = list(tables or [])
    files = files or {}
    with zipfile.ZipFile(path, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        if manifest is None:
            manifest = {"db_name": "test", "version": "18.0"}
        manifest_bytes = manifest if isinstance(manifest, bytes) else json.dumps(manifest).encode("utf-8")
        archive.writestr("manifest.json", manifest_bytes)
        lines = dump_lines if dump_lines is not None else dump_for(tables, extra_sql=extra_sql, footer=footer)
        with archive.open("dump.sql", "w") as handle:
            for line in lines:
                handle.write((line + "\n").encode("utf-8"))
        for relative, content in files.items():
            archive.writestr("filestore/" + relative.lstrip("/"), content)
        for name, content in (extra_entries or {}).items():
            archive.writestr(name, content)
    return path


def create_odoo_sh_backup(
    path: str,
    tables: Iterable[Table],
    *,
    dump_name: str = "home/odoo/backup.daily/acme/dump.sql.gz",
    files: dict[str, bytes] | None = None,
    extra_entries: dict[str, bytes] | None = None,
) -> str:
    """A backup without a manifest: the dump packed once more, everything under folders of the server."""
    dump = "\n".join([*dump_for(tables), ""]).encode("utf-8")
    with zipfile.ZipFile(path, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        archive.writestr(dump_name, gzip.compress(dump) if dump_name.endswith(".gz") else dump)
        for relative, content in (files or {}).items():
            archive.writestr("home/odoo/data/filestore/acme/" + relative, content)
        for name, content in (extra_entries or {}).items():
            archive.writestr(name, content)
    return path


def filestore_file(content: bytes) -> tuple[str, str, bytes]:
    """Return (store_fname, checksum, bytes) for an attachment file under its SHA-1 name."""
    digest = hashlib.sha1(content).hexdigest()
    return f"{digest[:2]}/{digest}", digest, content


def rows_dicts(table: Table) -> list[dict[str, object]]:
    names = [name for name, _ in table.columns]
    return [dict(zip(names, row)) for row in table.rows]


def staging_rows(work: str, table: str) -> list[dict[str, object]]:
    import sqlite3

    connection = sqlite3.connect(os.path.join(work, "staging.sqlite3"))
    try:
        return [
            row[0]
            for row in connection.execute(
                "SELECT data_json FROM staged_rows WHERE table_name=? ORDER BY row_no", (table,)
            )
        ]
    finally:
        connection.close()
