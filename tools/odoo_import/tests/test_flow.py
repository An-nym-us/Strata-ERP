"""End-to-end, resume, safety-net, refusals and bounded-memory tests against a pretend server."""

from __future__ import annotations

import json
import os
import shutil
import sqlite3
import tempfile
import time
import tracemalloc
import unittest
import zipfile

from odoo_import.checks import run_check
from odoo_import.errors import OperationError
from odoo_import.plan import run_plan
from odoo_import.tests.fake_server import FakeStrata, FakeStrataServer, field
from odoo_import.tests.fixtures import ATTACHMENT_BYTES, ATTACHMENT_STORE, standard_backup, standard_tables
from odoo_import.tests.helpers import Table, create_backup
from odoo_import.upload import run_upload
from odoo_import.verify import run_verify


class FlowCase(unittest.TestCase):
    def setUp(self) -> None:
        self.root = tempfile.mkdtemp(prefix="odoo-flow-test-")
        self.backup = os.path.join(self.root, "backup.zip")
        self.work = os.path.join(self.root, "work")

    def tearDown(self) -> None:
        shutil.rmtree(self.root, ignore_errors=True)

    def check(self) -> int:
        return run_check(self.backup, self.work)

    def prepare(self, fake: FakeStrata | None = None) -> tuple[FakeStrata, FakeStrataServer]:
        fake = fake or FakeStrata()
        fake.seed_basics()
        server = FakeStrataServer(fake)
        server.__enter__()
        self.addCleanup(server.__exit__)
        return fake, server

    def plan(self, server: FakeStrataServer) -> int:
        return run_plan(self.work, server.address, api_key="test-key")

    def report(self) -> dict:
        with open(os.path.join(self.work, "report.json"), encoding="utf-8") as handle:
            return json.load(handle)


class EndToEndTests(FlowCase):
    def test_end_to_end_carries_contacts_products_files_and_links(self) -> None:
        standard_backup(self.backup)
        self.assertEqual(self.check(), 0)
        fake, server = self.prepare()
        self.assertEqual(self.plan(server), 0)
        self.assertEqual(run_upload(self.work, server.address, api_key="k", confirmation="yes"), 0)
        self.assertEqual(run_verify(self.work, server.address, api_key="k"), 0)
        partners = list(fake.records["res.partner"].values())
        self.assertEqual(len(partners), 2)
        ada = next(item for item in partners if item["name"] == "Ada Example")
        child = next(item for item in partners if item["name"] == "Child Example")
        self.assertEqual(child["parent_id"], ada["id"])
        self.assertEqual(child["kind"], "company")
        self.assertEqual(ada["company_ids"], [1])
        self.assertEqual(ada["tag_ids"], [1])
        self.assertEqual(ada["country_id"], 1)
        self.assertEqual(ada["state_id"], 1)
        self.assertTrue(ada["image_1920"] in fake.files)
        self.assertEqual(bytes(fake.files[ada["image_1920"]]["data"]), ATTACHMENT_BYTES)
        users = list(fake.records["res.users"].values())
        self.assertEqual(len(users), 1)
        self.assertFalse(users[0]["active"])
        self.assertNotIn("password", users[0])
        products = list(fake.records["product.product"].values())
        self.assertEqual(len(products), 1)
        product = products[0]
        self.assertEqual(product["name"], "Widget (Red, Large)")
        self.assertEqual(product["default_code"], "WID-RED-L")
        self.assertEqual(product["type"], "consu")
        self.assertEqual(product["list_price"], 12.5)
        self.assertEqual(product["weight"], 1.5)
        self.assertEqual(product["company_id"], 1)
        self.assertEqual(product["categ_id"], 1)
        self.assertEqual(product["uom_id"], 1)
        # Matched base USD row was reused (updated in place), while the missing EUR row was made.
        codes = sorted(item["name"] for item in fake.records["res.currency"].values())
        self.assertEqual(codes, ["CAD", "EUR", "USD"])
        self.assertEqual(len(fake.records["res.currency.rate"]), 1)
        report = self.report()
        self.assertEqual(report["verify"]["results"][0]["severity"] != "error", True)

    def test_product_template_image_and_multipiece_large_file_are_carried(self) -> None:
        import hashlib

        large = b"".join(hashlib.sha256(str(i).encode()).digest() for i in range(50000))  # ~1.6 MB, incompressible
        digest1 = hashlib.sha1(large).hexdigest()
        store = f"{digest1[:2]}/{digest1}"
        tables = standard_tables()
        attachment = next(table for table in tables if table.name == "ir_attachment")
        attachment.rows[0][1] = "large.bin"
        attachment.rows[0][5] = store
        attachment.rows[0][6] = digest1
        attachment.rows[0][7] = len(large)
        attachment.rows.append([
            2, "widget.png", "product.template", "image_1920", 1, store, digest1, len(large), "binary", "",
        ])
        create_backup(self.backup, tables, files={store: large})
        self.assertEqual(self.check(), 0)
        fake, server = self.prepare()
        self.assertEqual(self.plan(server), 0)
        report = self.report()
        targets = {(item["target_table"], item["target_field"], item["state"]) for item in report["files"]["attachment_targets"]}
        self.assertIn(("product_product", "image_1920", "pending"), targets)
        self.assertEqual(run_upload(self.work, server.address, api_key="k", confirmation="yes"), 0)
        ada = next(item for item in fake.records["res.partner"].values() if item["name"] == "Ada Example")
        product = next(iter(fake.records["product.product"].values()))
        self.assertEqual(bytes(fake.files[ada["image_1920"]]["data"]), large)
        self.assertEqual(bytes(fake.files[product["image_1920"]]["data"]), large)
        self.assertEqual(run_verify(self.work, server.address, api_key="k"), 0)

    def test_custom_many2one_carries_and_tables_are_ordered_by_dependency(self) -> None:
        tables = standard_tables() + [
            Table("ir_model", [("id", "integer"), ("model", "text"), ("name", "text"), ("state", "text")], [
                [1, "x_parent_model", "Parent", "base"], [2, "x_child_model", "Child", "base"],
            ]),
            Table("ir_model_fields", [
                ("id", "integer"), ("model", "text"), ("name", "text"), ("state", "text"), ("ttype", "text"), ("relation", "text"),
            ], [
                [1, "x_parent_model", "name", "base", "char", ""],
                [2, "x_child_model", "name", "base", "char", ""],
                [3, "x_child_model", "parent_id", "base", "many2one", "x_parent_model"],
            ]),
            Table("x_parent_model", [("id", "integer"), ("name", "text")], [[1, "Parent"]]),
            Table("x_child_model", [("id", "integer"), ("name", "text"), ("parent_id", "integer")], [[1, "Child", 1]]),
        ]
        create_backup(self.backup, tables, files={ATTACHMENT_STORE: ATTACHMENT_BYTES})
        self.check()
        fake = FakeStrata(
            extra_models={
                "x_parent_model": [field("name", "char", required=True)],
                "x_child_model": [
                    field("name", "char", required=True),
                    field("parent_id", "many2one", model="x_parent_model"),
                ],
            }
        )
        _, server = self.prepare(fake)
        self.plan(server)
        self.assertEqual(run_upload(self.work, server.address, api_key="k", confirmation="yes"), 0)
        parent = next(iter(fake.records["x_parent_model"].values()))
        child = next(iter(fake.records["x_child_model"].values()))
        self.assertEqual(child["parent_id"], parent["id"])
        self.assertEqual(run_verify(self.work, server.address, api_key="k"), 0)

    def test_upload_refuses_changed_backup_or_missing_check(self) -> None:
        missing_work = os.path.join(self.root, "missing-work")
        with self.assertRaises(OperationError):
            run_upload(missing_work, "http://127.0.0.1:1", api_key="k", confirmation="yes")
        standard_backup(self.backup)
        self.check()
        fake, server = self.prepare()
        self.plan(server)
        with open(self.backup, "ab") as handle:
            handle.write(b"changed after check")
        with self.assertRaises(OperationError) as caught:
            run_upload(self.work, server.address, api_key="k", confirmation="yes")
        self.assertIn("changed since check", str(caught.exception))
        self.assertEqual(len(fake.records["res.partner"]), 0)
        self.assertEqual(len(fake.records["res.currency"]), 2)

    def test_same_upload_again_creates_nothing_twice(self) -> None:
        standard_backup(self.backup)
        self.check()
        fake, server = self.prepare()
        self.plan(server)
        self.assertEqual(run_upload(self.work, server.address, api_key="k", confirmation="yes"), 0)
        before = {model: len(records) for model, records in fake.records.items()}
        self.assertEqual(run_upload(self.work, server.address, api_key="k", confirmation="yes"), 0)
        after = {model: len(records) for model, records in fake.records.items()}
        self.assertEqual(before, after)
        self.assertEqual(run_verify(self.work, server.address, api_key="k"), 0)

    def test_custom_table_and_custom_fields_carry_or_go_to_not_carried(self) -> None:
        tables = standard_tables()
        partner = next(table for table in tables if table.name == "res_partner")
        partner.columns.extend([("x_studio_note", "text"), ("x_studio_unknown", "text")])
        for row in partner.rows:
            row.extend(["carried note", "not carried note"])
        tables.append(Table("x_custom_widget", [
            ("id", "integer"), ("name", "text"), ("note", "text"), ("mystery", "text"),
        ], [[1, "W", "widget note", "secret custom value"]]))
        tables.append(Table("ir_model_fields", [
            ("id", "integer"), ("model", "text"), ("name", "text"), ("state", "text"), ("ttype", "text"),
        ], [[1, "res.partner", "x_studio_note", "manual", "char"], [2, "res.partner", "x_studio_unknown", "manual", "char"]]))
        create_backup(self.backup, tables, files={ATTACHMENT_STORE: ATTACHMENT_BYTES})
        self.assertEqual(self.check(), 1)  # unknown data warning, but no blocking error
        fake = FakeStrata(
            extra_fields={"res.partner": [field("x_studio_note", "char")]},
            extra_models={"x_custom_widget": [field("name", "char", required=True), field("note", "text")]},
        )
        _, server = self.prepare(fake)
        self.assertEqual(self.plan(server), 0)
        self.assertEqual(run_upload(self.work, server.address, api_key="k", confirmation="yes"), 0)
        self.assertEqual(run_verify(self.work, server.address, api_key="k"), 0)
        ada = next(item for item in fake.records["res.partner"].values() if item["name"] == "Ada Example")
        self.assertEqual(ada["x_studio_note"], "carried note")
        self.assertNotIn("x_studio_unknown", ada)
        widgets = list(fake.records["x_custom_widget"].values())
        self.assertEqual(len(widgets), 1)
        self.assertEqual(widgets[0]["name"], "W")
        self.assertEqual(widgets[0]["note"], "widget note")
        self.assertNotIn("mystery", widgets[0])
        widget_safety = os.path.join(self.work, "not_carried", "x_custom_widget.jsonl")
        self.assertTrue(os.path.isfile(widget_safety))
        records = [json.loads(line) for line in open(widget_safety, encoding="utf-8")]
        self.assertTrue(any(record["values"].get("mystery") == "secret custom value" for record in records))
        partner_safety = os.path.join(self.work, "not_carried", "res_partner.jsonl")
        self.assertTrue(os.path.isfile(partner_safety))
        leaked = [json.loads(line) for line in open(partner_safety, encoding="utf-8")]
        self.assertTrue(any(record["values"].get("x_studio_unknown") == "not carried note" for record in leaked))

    def test_missing_standard_column_and_unknown_choice_leave_the_value_out(self) -> None:
        tables = standard_tables()
        partner = next(table for table in tables if table.name == "res_partner")
        partner.columns = [column for column in partner.columns if column[0] != "email"]
        email_index = [name for name, _type in next(t for t in standard_tables() if t.name == "res_partner").columns].index("email")
        for row in partner.rows:
            del row[email_index]
        new_type_index = [name for name, _type in partner.columns].index("type")
        partner.rows[1][new_type_index] = "alien"
        create_backup(self.backup, tables, files={ATTACHMENT_STORE: ATTACHMENT_BYTES})
        code = self.check()
        report = self.report()
        self.assertTrue(any("res_partner.email" in item["message"] for item in report["issues"]["items"] if item["kind"] == "missing_column"))
        self.assertTrue(any(item["kind"] == "unknown_choice" and "alien" in item["message"] for item in report["issues"]["items"]))
        self.assertEqual(code, 1)
        fake, server = self.prepare()
        self.plan(server)
        connection = sqlite3.connect(os.path.join(self.work, "staging.sqlite3"))
        plan_errors = connection.execute("SELECT value FROM meta WHERE key='plan_errors'").fetchone()[0]
        connection.close()
        self.assertEqual(int(plan_errors), 0)
        self.assertEqual(run_upload(self.work, server.address, api_key="k", confirmation="yes"), 0)
        partners = {item["name"]: item for item in fake.records["res.partner"].values()}
        self.assertEqual(sorted(partners), ["Ada Example", "Child Example"])
        self.assertIsNone(partners["Ada Example"].get("email"))
        self.assertEqual(partners["Child Example"]["type"], "contact")  # the server's own choice for one it does not know
        safety = os.path.join(self.work, "not_carried", "res_partner.jsonl")
        lines = [json.loads(line) for line in open(safety, encoding="utf-8")]
        self.assertTrue(any(line["values"].get("type") == "alien" for line in lines))
        self.assertEqual(run_verify(self.work, server.address, api_key="k"), 0)


class ResumeAndRefusalTests(FlowCase):
    def test_stopped_after_each_batch_resumes_without_duplicates(self) -> None:
        standard_backup(self.backup)
        self.check()
        fake, server = self.prepare()
        self.plan(server)
        rounds = 0
        while True:
            connection = sqlite3.connect(os.path.join(self.work, "staging.sqlite3"))
            pending = connection.execute("SELECT COUNT(*) FROM upload_rows WHERE state='pending'").fetchone()[0]
            connection.close()
            if not pending:
                break
            with self.assertRaises(OperationError):
                run_upload(
                    self.work, server.address, api_key="k", confirmation="yes",
                    stop_after_batches=1, batch_size=1,
                )
            rounds += 1
            self.assertLess(rounds, 100)
        self.assertGreater(rounds, 1)
        # The stop can fall after the last row and before relations/files; one more run finishes them.
        self.assertEqual(run_upload(self.work, server.address, api_key="k", confirmation="yes"), 0)
        self.assertEqual(run_verify(self.work, server.address, api_key="k"), 0)
        self.assertEqual(len(fake.records["res.partner"]), 2)
        self.assertEqual(len(fake.records["product.product"]), 1)
        self.assertEqual(len(fake.records["res.users"]), 1)

    def test_connection_drops_after_save_and_retry_does_not_duplicate(self) -> None:
        standard_backup(self.backup)
        self.check()
        fake = FakeStrata(drop_after_save_once=True)
        _, server = self.prepare(fake)
        self.plan(server)
        self.assertEqual(run_upload(self.work, server.address, api_key="k", confirmation="yes"), 0)
        self.assertTrue(fake.drop_after_save_happened)
        self.assertEqual(len(fake.records["res.partner"]), 2)
        self.assertEqual(len(fake.records["product.product"]), 1)
        self.assertEqual(len(fake.records["res.currency"]), 3)
        self.assertEqual(run_verify(self.work, server.address, api_key="k"), 0)

    def test_one_refused_row_is_split_out_and_reported(self) -> None:
        tables = standard_tables()
        partner = next(table for table in tables if table.name == "res_partner")
        email_index = [name for name, _type in partner.columns].index("email")
        partner.rows[1][email_index] = "bad@example.test"
        create_backup(self.backup, tables, files={ATTACHMENT_STORE: ATTACHMENT_BYTES})
        self.check()
        fake = FakeStrata(refuse_marker=("email", "bad@example.test"))
        _, server = self.prepare(fake)
        self.plan(server)
        code = run_upload(self.work, server.address, api_key="k", confirmation="yes", batch_size=50)
        self.assertEqual(code, 1)
        report = self.report()
        self.assertTrue(any(row["table_name"] == "res_partner" and "refused" in row["error"] for row in report["upload"]["failed"]))
        names = sorted(item["name"] for item in fake.records["res.partner"].values())
        self.assertEqual(names, ["Ada Example"])
        self.assertEqual(run_verify(self.work, server.address, api_key="k"), 1)
        verify_report = self.report()
        self.assertTrue(any(item["kind"] == "row_not_sent" for item in verify_report["verify"]["results"]))

    def test_wrong_id_count_once_is_retried_without_duplicate(self) -> None:
        standard_backup(self.backup)
        self.check()
        fake = FakeStrata(wrong_id_count_once=True)
        _, server = self.prepare(fake)
        self.plan(server)
        # A single row is the hardest case: the server saved it but answered with no id.
        code = run_upload(self.work, server.address, api_key="k", confirmation="yes", batch_size=1)
        self.assertEqual(code, 0)
        self.assertEqual(run_verify(self.work, server.address, api_key="k"), 0)
        self.assertEqual(len(fake.records["res.partner"]), 2)


class VerifyFailureTests(FlowCase):
    def _uploaded(self, fake: FakeStrata | None = None) -> tuple[FakeStrata, FakeStrataServer]:
        standard_backup(self.backup)
        self.check()
        fake, server = self.prepare(fake)
        self.plan(server)
        self.assertEqual(run_upload(self.work, server.address, api_key="k", confirmation="yes"), 0)
        return fake, server

    def test_changed_value_on_readback_fails_verify(self) -> None:
        fake, server = self._uploaded()
        ada_id = next(key for key, value in fake.records["res.partner"].items() if value["name"] == "Ada Example")
        fake.records["res.partner"][ada_id]["name"] = "Changed on the server"
        self.assertEqual(run_verify(self.work, server.address, api_key="k"), 1)
        report = self.report()
        self.assertTrue(any(item["kind"] == "value_differs" for item in report["verify"]["results"]))
        self.assertTrue(any(item["severity"] == "error" for item in report["verify"]["results"]))

    def test_missing_record_on_readback_fails_verify(self) -> None:
        fake, server = self._uploaded()
        partner_id = next(iter(fake.records["res.partner"]))
        del fake.records["res.partner"][partner_id]
        self.assertEqual(run_verify(self.work, server.address, api_key="k"), 1)
        report = self.report()
        kinds = {item["kind"] for item in report["verify"]["results"]}
        self.assertIn("missing_record", kinds)

    def test_changed_file_content_on_readback_fails_verify(self) -> None:
        fake, server = self._uploaded()
        file_id = next(iter(fake.files))
        fake.files[file_id]["data"] = bytearray(b"tampered")
        self.assertEqual(run_verify(self.work, server.address, api_key="k"), 1)
        report = self.report()
        self.assertTrue(any(item["kind"] == "file_content_differs" for item in report["verify"]["results"]))


class MemoryTests(FlowCase):
    def test_two_hundred_thousand_rows_are_read_with_bounded_python_memory(self) -> None:
        path = os.path.join(self.root, "large.zip")
        with zipfile.ZipFile(path, "w", compression=zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("manifest.json", json.dumps({"version": "18.0"}))
            with archive.open("dump.sql", "w") as handle:
                handle.write(b'CREATE TABLE public."res_partner" ("id" integer, "name" text, "type" text, "email" text);\n')
                handle.write(b'COPY public."res_partner" ("id", "name", "type", "email") FROM stdin;\n')
                for identifier in range(1, 200_001):
                    handle.write(f"{identifier}\tPerson {identifier}\tcontact\tp{identifier}@example.test\n".encode())
                handle.write(b"\\.\n-- PostgreSQL database dump complete\n")
        tracemalloc.start()
        start = tracemalloc.get_traced_memory()[0]
        code = run_check(path, self.work)
        current, peak = tracemalloc.get_traced_memory()
        tracemalloc.stop()
        self.assertIsNotNone(code)
        self.assertLess(peak - start, 24 * 1024 * 1024)
        connection = sqlite3.connect(os.path.join(self.work, "staging.sqlite3"))
        count = connection.execute("SELECT COUNT(*) FROM staged_rows WHERE table_name='res_partner'").fetchone()[0]
        connection.close()
        self.assertEqual(count, 200_000)


if __name__ == "__main__":
    unittest.main()
