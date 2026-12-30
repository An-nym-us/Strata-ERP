"""Checks-first tests: every broken backup names what is wrong."""

from __future__ import annotations

import io
import json
import os
import shutil
import sqlite3
import stat
import sys
import tempfile
import unittest
import zipfile
from contextlib import redirect_stderr, redirect_stdout

from odoo_import.backup import BackupError, _unsafe_name, open_backup
from odoo_import.checks import run_check
from odoo_import.tests.fixtures import ATTACHMENT_BYTES, ATTACHMENT_SHA1, ATTACHMENT_STORE, standard_backup, standard_tables
from odoo_import.tests.helpers import Table, create_backup, dump_for, filestore_file, quote_ident


def report_of(work: str) -> dict:
    with open(os.path.join(work, "report.json"), encoding="utf-8") as handle:
        return json.load(handle)


def messages(report: dict, kind: str | None = None) -> list[str]:
    return [
        item["message"]
        for item in report["issues"]["items"]
        if kind is None or item["kind"] == kind
    ]


class CheckCase(unittest.TestCase):
    def setUp(self) -> None:
        self.root = tempfile.mkdtemp(prefix="odoo-check-test-")
        self.work = os.path.join(self.root, "work")

    def tearDown(self) -> None:
        shutil.rmtree(self.root, ignore_errors=True)

    def backup(self, tables: list[Table] | None = None, **kwargs) -> str:
        path = os.path.join(self.root, "backup.zip")
        create_backup(path, tables if tables is not None else [], **kwargs)
        return path

    def run_case(self, backup: str, work: str | None = None) -> tuple[int, dict]:
        code = run_check(backup, work or self.work)
        return code, report_of(work or self.work)


class CopyAndSqlTests(CheckCase):
    def test_every_copy_escape_is_decoded(self) -> None:
        raw = r"back\\slash\ttab\nnew\rret\bback\fform\vvert\101oct\x42hex"
        lines = [
            "-- PostgreSQL database dump",
            f'CREATE TABLE public."x_escape" ("id" integer, "value" text);',
            f'COPY public."x_escape" ("id", "value") FROM stdin;',
            "1\t" + raw,
            r"2	\N",
            r"\.",
            "-- PostgreSQL database dump complete",
        ]
        backup = os.path.join(self.root, "backup.zip")
        create_backup(backup, dump_lines=lines)
        code = run_check(backup, self.work)
        connection = sqlite3.connect(os.path.join(self.work, "staging.sqlite3"))
        rows = [json.loads(row[0]) for row in connection.execute(
            "SELECT data_json FROM staged_rows WHERE table_name='x_escape' ORDER BY row_no"
        )]
        connection.close()
        self.assertEqual(rows[0]["value"], "back\\slash\ttab\nnew\rret\bback\fform\vvertAoctBhex")
        self.assertIsNone(rows[1]["value"])

    def test_hostile_table_and_column_names_are_values(self) -> None:
        name = 'bad"table'
        column = 'strange"column'
        backup = self.backup([Table(name, [("id", "integer"), (column, "text")], [[1, "ok"]])])
        code, report = self.run_case(backup)
        self.assertEqual(report["issues"]["errors"], 0)
        connection = sqlite3.connect(os.path.join(self.work, "staging.sqlite3"))
        stored = json.loads(connection.execute(
            "SELECT data_json FROM staged_rows WHERE table_name=? AND odoo_id=1", (name,)
        ).fetchone()[0])
        connection.close()
        self.assertEqual(stored[column], "ok")
        self.assertTrue(os.path.isfile(os.path.join(self.work, "not_carried", "not_carried.jsonl")) is False)
        # The report escapes a hostile table name rather than writing raw HTML.
        with open(os.path.join(self.work, "report.html"), encoding="utf-8") as handle:
            page = handle.read()
        self.assertIn("bad&quot;table", page)

    def test_row_with_value_too_many_is_named(self) -> None:
        lines = [
            'CREATE TABLE public."res_partner" ("id" integer, "name" text);',
            'COPY public."res_partner" ("id", "name") FROM stdin;',
            "1\tOne\ttwo",
            r"\.",
            "-- PostgreSQL database dump complete",
        ]
        backup = os.path.join(self.root, "backup.zip")
        create_backup(backup, dump_lines=lines)
        code, report = self.run_case(backup)
        self.assertNotEqual(code, 0)
        self.assertFalse(report["backup"]["check_accepted"])
        self.assertTrue(any("has 3 values" in text and "2 columns" in text for text in messages(report, "dump_error")))

    def test_wrong_utf8_is_refused(self) -> None:
        backup = os.path.join(self.root, "backup.zip")
        with zipfile.ZipFile(backup, "w") as archive:
            archive.writestr("manifest.json", json.dumps({"version": "18.0"}))
            archive.writestr("dump.sql", b"\xff\xfe not utf8")
        code, report = self.run_case(backup)
        self.assertNotEqual(code, 0)
        self.assertTrue(any("UTF-8" in text for text in messages(report)))
        self.assertFalse(report["backup"]["check_accepted"])

    def test_cut_off_dump_and_missing_copy_end(self) -> None:
        backup = self.backup([Table("res_partner", [("id", "integer"), ("name", "text")], [[1, "A"]])], footer=False)
        code, report = self.run_case(backup)
        self.assertNotEqual(code, 0)
        self.assertTrue(any("cut off" in text for text in messages(report, "dump_cut_off")))
        lines = [
            'CREATE TABLE public."res_partner" ("id" integer, "name" text);',
            'COPY public."res_partner" ("id", "name") FROM stdin;',
            "1\tA",
            "-- PostgreSQL database dump complete",
        ]
        backup2 = os.path.join(self.root, "backup2.zip")
        create_backup(backup2, dump_lines=lines)
        code2, report2 = self.run_case(backup2, os.path.join(self.root, "work2"))
        self.assertNotEqual(code2, 0)
        self.assertTrue(any("not ended" in text or "cut off" in text for text in messages(report2, "dump_error")))

    def test_other_versions_and_custom_format_are_refused(self) -> None:
        for version in ("17.0", "19.0"):
            backup = self.backup(manifest={"version": version})
            code, report = self.run_case(backup, os.path.join(self.root, "work-" + version))
            self.assertNotEqual(code, 0)
            self.assertIn(version, " ".join(messages(report)))
            self.assertIn("18.0", " ".join(messages(report)))
        pgdmp = os.path.join(self.root, "pgdmp.zip")
        with zipfile.ZipFile(pgdmp, "w") as archive:
            archive.writestr("manifest.json", json.dumps({"version": "18.0"}))
            archive.writestr("dump.sql", b"PGDMP" + b"\x00" * 20)
        code, report = self.run_case(pgdmp, os.path.join(self.root, "work-pgdmp"))
        self.assertNotEqual(code, 0)
        self.assertTrue(any("PGDMP" in text for text in messages(report)))

    def test_insert_dump_is_refused_with_a_sentence(self) -> None:
        backup = self.backup(extra_sql='INSERT INTO public."res_partner" VALUES (1);')
        code, report = self.run_case(backup)
        self.assertNotEqual(code, 0)
        joined = " ".join(messages(report))
        self.assertIn("INSERT", joined)
        self.assertIn("COPY", joined)

    def test_unknown_table_with_no_copy_and_extra_sql_are_counted(self) -> None:
        backup = self.backup(extra_sql="SELECT 1; -- harmless skipped statement")
        code, report = self.run_case(backup)
        self.assertEqual(code, 0)
        self.assertGreaterEqual(report["backup"]["skipped_statements"], 1)


class ZipTests(CheckCase):
    def _raw_zip(self, entries: list[tuple[zipfile.ZipInfo | str, bytes]], path: str) -> str:
        with zipfile.ZipFile(path, "w") as archive:
            for name, data in entries:
                archive.writestr(name, data, compress_type=zipfile.ZIP_DEFLATED)
        return path

    def _base(self) -> list[tuple[zipfile.ZipInfo | str, bytes]]:
        return [
            ("manifest.json", json.dumps({"version": "18.0"}).encode()),
            ("dump.sql", b"-- PostgreSQL database dump complete\n"),
        ]

    def test_traversal_backslash_absolute_drive_and_duplicates_are_refused(self) -> None:
        self.assertEqual(_unsafe_name("a\\b"), "backslash in path")
        cases = [
            [("../evil", b"x")],
            [("/absolute", b"x")],
            [("C:drive/file", b"x")],
            [("dump.sql", b"duplicate")],
        ]
        for index, extra in enumerate(cases):
            backup = self._raw_zip([*self._base(), *extra], os.path.join(self.root, f"bad{index}.zip"))
            with self.subTest(extra=extra[0]):
                with self.assertRaises(BackupError) as caught:
                    open_backup(backup)
                self.assertTrue(str(caught.exception))
                if extra[0][0] != "dump.sql":
                    self.assertIn("unsafe archive entry", str(caught.exception))
                else:
                    self.assertIn("appears twice", str(caught.exception))

    def test_symlink_entry_is_refused(self) -> None:
        info = zipfile.ZipInfo("filestore/link")
        info.create_system = 3
        info.external_attr = (stat.S_IFLNK | 0o777) << 16
        backup = self._raw_zip([*self._base(), (info, b"target")], os.path.join(self.root, "link.zip"))
        with self.assertRaises(BackupError) as caught:
            open_backup(backup)
        self.assertIn("link", str(caught.exception))

    def test_zip_bomb_ratio_is_refused(self) -> None:
        backup = self._raw_zip(
            [("manifest.json", b'{"version":"18.0"}'), ("dump.sql", b"0" * (5 * 1024 * 1024))],
            os.path.join(self.root, "bomb.zip"),
        )
        with self.assertRaises(BackupError) as caught:
            open_backup(backup)
        self.assertIn("compression ratio", str(caught.exception))

    def test_corrupt_zip_checksum_is_refused(self) -> None:
        backup = self._raw_zip(
            [("manifest.json", b'{"version":"18.0"}'), ("dump.sql", b"-- PostgreSQL database dump complete\n")],
            os.path.join(self.root, "crc.zip"),
        )
        raw = bytearray(open(backup, "rb").read())
        # Flip a byte in the compressed dump payload, leaving the central CRC declared as before.
        central = raw.rfind(b"PK\x01\x02")
        header_offset = int.from_bytes(raw[central + 42 : central + 46], "little")
        local_name_len = int.from_bytes(raw[header_offset + 26 : header_offset + 28], "little")
        data_at = header_offset + 30 + local_name_len
        raw[data_at] ^= 0xFF
        with open(backup, "wb") as handle:
            handle.write(raw)
        code, report = self.run_case(backup)
        self.assertNotEqual(code, 0)
        joined = " ".join(messages(report))
        self.assertTrue("zip checksum" in joined or "CRC" in joined or "archive" in joined)


class FileCheckTests(CheckCase):
    def test_missing_file_is_named(self) -> None:
        backup = self.backup(standard_tables(), files={})
        code, report = self.run_case(backup)
        self.assertNotEqual(code, 0)
        self.assertTrue(any("missing" in text and "filestore" in text for text in messages(report, "missing_file")))
        self.assertFalse(report["backup"]["check_accepted"])

    def test_changed_file_is_named(self) -> None:
        backup = self.backup(standard_tables(), files={ATTACHMENT_STORE: ATTACHMENT_BYTES[:-1] + b"X"})
        code, report = self.run_case(backup)
        self.assertNotEqual(code, 0)
        joined = " ".join(messages(report))
        self.assertIn("not named after the SHA-1", joined)
        self.assertTrue(any(item["kind"] in ("file_checksum_mismatch", "file_size_mismatch") for item in report["issues"]["items"]))

    def test_unnamed_file_is_listed(self) -> None:
        extra = b"orphan bytes"
        store, _sha1, content = filestore_file(extra)
        files = {ATTACHMENT_STORE: ATTACHMENT_BYTES, store: content}
        backup = self.backup(standard_tables(), files=files)
        code, report = self.run_case(backup)
        self.assertNotEqual(code, 0)
        unnamed = [text for text in messages(report, "unnamed_file") if store in text]
        self.assertTrue(unnamed)
        self.assertTrue(any(item["relative_name"] == store and item["status"] == "unnamed" for item in report["files"]["archive_files"]))

    def test_attachment_checksum_and_size_mismatch(self) -> None:
        tables = standard_tables()
        attachment = next(table for table in tables if table.name == "ir_attachment")
        attachment.rows[0][6] = "0" * 40
        attachment.rows[0][7] = len(ATTACHMENT_BYTES) + 1
        backup = self.backup(tables, files={ATTACHMENT_STORE: ATTACHMENT_BYTES})
        code, report = self.run_case(backup)
        self.assertNotEqual(code, 0)
        kinds = {item["kind"] for item in report["issues"]["items"]}
        self.assertIn("file_checksum_mismatch", kinds)
        self.assertIn("file_size_mismatch", kinds)


class LinkAndValueTests(CheckCase):
    def test_broken_link_and_parent_loop_are_found(self) -> None:
        columns = [("id", "integer"), ("name", "text"), ("type", "text"), ("parent_id", "integer")]
        tables = [Table("res_partner", columns, [
            [1, "A", "contact", 2],
            [2, "B", "contact", 1],
            [3, "C", "contact", 999],
        ])]
        backup = self.backup(tables)
        code, report = self.run_case(backup)
        self.assertTrue(any("loop" in text and "1" in text and "2" in text for text in messages(report, "parent_loop")))
        broken = [(item["source_id"], item["column_name"], item["target_id"]) for item in report["links"]["broken"]]
        self.assertIn((3, "parent_id", 999), broken)
        self.assertTrue(any("missing res_partner#999" in text for text in messages(report, "broken_link")))

    def test_value_checks_name_each_problem(self) -> None:
        tables = [
            Table("res_currency", [
                ("id", "integer"), ("name", "text"), ("symbol", "text"), ("rounding", "numeric"),
            ], [[1, "TOOLONG", "$", "0.1234567"], [2, "USD", "$", "1.23456789"]]),
            Table("res_partner", [
                ("id", "integer"), ("name", "text"), ("type", "text"), ("email", "text"),
            ], [[1, "A", "alien", "a\x00b"]]),
            Table("res_currency_rate", [
                ("id", "integer"), ("name", "date"), ("rate", "numeric"), ("currency_id", "integer"),
            ], [[1, "2026-13-40", "1", 1]]),
        ]
        backup = self.backup(tables)
        code, report = self.run_case(backup)
        kinds = {item["kind"] for item in report["issues"]["items"]}
        for expected in ("value_too_long", "number_would_change", "unknown_choice", "zero_byte", "invalid_date"):
            self.assertIn(expected, kinds)
        joined = " ".join(item["message"] for item in report["issues"]["items"])
        self.assertIn("res_currency#1: column 'name'", joined)
        self.assertIn("res_partner#1: column 'type'", joined)

    def test_unknown_column_warns_and_unknown_table_is_written_out(self) -> None:
        tables = [
            Table("res_partner", [("id", "integer"), ("name", "text"), ("mystery", "text")], [[1, "A", "hidden value"]]),
            Table("x_custom_widget", [("id", "integer"), ("name", "text"), ("note", "text")], [[1, "W", "widget note"]]),
        ]
        backup = self.backup(tables)
        code, report = self.run_case(backup)
        self.assertNotEqual(code, 0)
        self.assertTrue(any("res_partner.mystery" in text for text in messages(report, "unknown_values")))
        self.assertTrue(any("x_custom_widget" in text for text in messages(report, "unknown_values")))
        page = open(os.path.join(self.work, "report.html"), encoding="utf-8").read()
        self.assertIn("UNKNOWN DATA WITH VALUES", page)
        safety = os.path.join(self.work, "not_carried", "x_custom_widget.jsonl")
        self.assertTrue(os.path.isfile(safety))
        line = json.loads(open(safety, encoding="utf-8").readline())
        self.assertEqual(line["values"]["note"], "widget note")

    def test_every_table_and_column_has_exactly_one_of_the_four_groups(self) -> None:
        allowed = {"carried", "computed", "left_out", "unknown"}
        backup = self.backup([
            Table("res_partner", [("id", "integer"), ("name", "text"), ("mystery", "text")], [[1, "A", "x"]]),
            Table("x_thing", [("id", "integer"), ("name", "text")], [[1, "T"]]),
            Table("ir_config_parameter", [("id", "integer"), ("key", "text"), ("value", "text")], [[1, "k", "v"]]),
        ])
        self.run_case(backup)
        report = report_of(self.work)
        self.assertTrue(report["tables"])
        for table in report["tables"]:
            self.assertIn(table["group"], allowed, table["table"])
            self.assertTrue(table["columns"])
            for column in table["columns"]:
                self.assertIn(column["group_name"], allowed, f"{table['table']}.{column['column_name']}")

    def test_left_out_table_is_saved_without_secret_columns(self) -> None:
        tables = [Table("mail_message", [("id", "integer"), ("subject", "text"), ("access_token", "text")], [
            [1, "hello", "secret-token-value"],
        ])]
        backup = self.backup(tables)
        code, report = self.run_case(backup)
        self.assertEqual(code, 0)  # deliberate left-out standard table is not "wrong"
        safety = os.path.join(self.work, "not_carried", "mail_message.jsonl")
        self.assertTrue(os.path.isfile(safety))
        text = open(safety, encoding="utf-8").read()
        self.assertIn("hello", text)
        self.assertNotIn("secret-token-value", text)

    def test_missing_standard_column_is_reported(self) -> None:
        backup = self.backup([Table("res_partner", [("id", "integer"), ("name", "text")], [[1, "A"]])])
        code, report = self.run_case(backup)
        missing = [text for text in messages(report, "missing_column") if "res_partner.email" in text]
        self.assertTrue(missing)
        self.assertEqual(report["issues"]["errors"], 0)

    def test_apps_and_manual_columns_are_classified_from_metadata(self) -> None:
        tables = standard_tables() + [
            Table("ir_module_module", [("name", "text"), ("state", "text"), ("version", "text"), ("author", "text"), ("license", "text")], [
                ["base", "installed", "18.0", "Odoo SA", "LGPL-3"],
                ["custom_mod", "installed", "1.0", "Someone Else", "LGPL-3"],
                ["enterprise_mod", "installed", "1.0", "Odoo SA", "OEEL-1"],
            ]),
            Table("ir_model", [("id", "integer"), ("model", "text"), ("name", "text"), ("state", "text")], [
                [1, "res.partner", "Contact", "base"],
                [2, "x_custom_widget", "Widget", "base"],
                [3, "x_studio_model", "Hand model", "manual"],
                [4, "x_ent_model", "Enterprise model", "base"],
            ]),
            Table("ir_model_data", [("module", "text"), ("name", "text"), ("model", "text"), ("res_id", "integer")], [
                ["base", "partner", "ir.model", 1],
                ["custom_mod", "widget", "ir.model", 2],
                ["enterprise_mod", "ent", "ir.model", 4],
                ["custom_mod", "partner_extra", "ir.model.fields", 4],
            ]),
            Table("ir_model_fields", [
                ("id", "integer"), ("model", "text"), ("name", "text"), ("state", "text"), ("ttype", "text"), ("relation", "text"),
            ], [
                [1, "x_custom_widget", "name", "base", "char", ""],
                [2, "x_custom_widget", "x_extra", "base", "char", ""],
                [3, "res.partner", "x_studio_note", "manual", "char", ""],
                [4, "res.partner", "x_extra", "base", "char", ""],
            ]),
            Table("x_custom_widget", [("id", "integer"), ("name", "text"), ("x_extra", "text")], [[1, "W", "extra"]]),
            Table("x_studio_model", [("id", "integer"), ("name", "text")], [[1, "H"]]),
            Table("x_ent_model", [("id", "integer"), ("name", "text")], [[1, "E"]]),
            Table("z_unknown", [("id", "integer"), ("value", "text")], [[1, "U"]]),
        ]
        # res_partner gets two custom columns through metadata; add them to its table too.
        partner = next(table for table in tables if table.name == "res_partner")
        partner.columns.extend([("x_studio_note", "text"), ("x_extra", "text")])
        for row in partner.rows:
            row.extend(["hand note", "module extra"])
        # Replace the duplicate res_partner created in standard_tables by the extended one.
        seen = []
        for table in tables:
            if table.name != "res_partner":
                seen.append(table)
        seen.insert([i for i, t in enumerate(seen) if t.name == "ir_module_module"][0], partner)
        backup = self.backup(seen, files={ATTACHMENT_STORE: ATTACHMENT_BYTES})
        code, report = self.run_case(backup)
        self.assertEqual(report["issues"]["errors"], 0)
        by_table = {item["table"]: item for item in report["tables"]}
        self.assertEqual(by_table["res_partner"]["app_group"], "odoo")
        self.assertEqual(by_table["x_custom_widget"]["app_group"], "custom")
        self.assertIn("probably", by_table["x_custom_widget"]["app"])
        self.assertEqual(by_table["x_ent_model"]["app_group"], "enterprise")
        self.assertEqual(by_table["x_studio_model"]["app_group"], "manual")
        self.assertEqual(by_table["z_unknown"]["app_group"], "unknown")
        columns = {col["column_name"]: col for col in by_table["res_partner"]["columns"]}
        self.assertEqual(columns["x_studio_note"]["app_group"], "manual")
        self.assertEqual(columns["x_extra"]["app_group"], "custom")


class SecretTests(CheckCase):
    def test_secret_values_are_nowhere(self) -> None:
        markers = ["SECRET_CONFIG_MARKER", "SECRET_PASSWORD_MARKER", "SECRET_API_KEY_MARKER", "SECRET_MAIL_MARKER"]
        tables = [
            Table("ir_config_parameter", [("id", "integer"), ("key", "text"), ("value", "text")], [[1, "token", markers[0]]]),
            Table("res_users", [("id", "integer"), ("login", "text"), ("password", "text")], [[1, "ada", markers[1]]]),
            Table("res_users_apikeys", [("id", "integer"), ("name", "text"), ("key", "text")], [[1, "script", markers[2]]]),
            Table("mail_server", [("id", "integer"), ("smtp_host", "text"), ("password", "text")], [[1, "mail.example", markers[3]]]),
        ]
        backup = self.backup(tables)
        output = io.StringIO()
        with redirect_stdout(output), redirect_stderr(output):
            code = run_check(backup, self.work, lambda message: print(message))
        self.assertNotEqual(code, 0)
        for folder, _dirs, names in os.walk(self.root):
            for name in names:
                data = open(os.path.join(folder, name), "rb").read()
                for marker in markers:
                    self.assertNotIn(marker.encode(), data, f"{marker} leaked into {name}")
        self.assertNotIn(markers[1], output.getvalue())
        self.assertFalse(os.path.exists(os.path.join(self.work, "not_carried", "ir_config_parameter.jsonl")))
        connection = sqlite3.connect(os.path.join(self.work, "staging.sqlite3"))
        rows = [json.loads(row[0]) for row in connection.execute(
            "SELECT data_json FROM staged_rows WHERE table_name='res_users'"
        )]
        connection.close()
        self.assertEqual(rows, [{"id": "1", "login": "ada"}])

    def test_html_is_escaped_in_report(self) -> None:
        image_name = '<script>alert("x")</script>.png'
        tables = standard_tables()
        attachment = next(table for table in tables if table.name == "ir_attachment")
        attachment.rows[0][1] = image_name
        backup = self.backup(tables, files={ATTACHMENT_STORE: ATTACHMENT_BYTES})
        code, report = self.run_case(backup)
        page = open(os.path.join(self.work, "report.html"), encoding="utf-8").read()
        self.assertNotIn("<script>", page)
        self.assertIn("&lt;script&gt;", page)
        self.assertEqual(report["issues"]["errors"], 0)

    def test_html_in_a_contact_name_is_escaped_in_the_report(self) -> None:
        hostile_name = '<img src=x onerror="alert(1)"> Private Person'
        tables = [Table("res_partner", [("id", "integer"), ("name", "text")], [[1, hostile_name]])]
        backup = self.backup(tables)
        self.run_case(backup)
        page = open(os.path.join(self.work, "report.html"), encoding="utf-8").read()
        self.assertNotIn("<img src=x", page)
        self.assertIn("&lt;img src=x onerror=", page)
        report = report_of(self.work)
        self.assertIn(hostile_name, report["tables"][0]["samples"])


if __name__ == "__main__":
    unittest.main()
