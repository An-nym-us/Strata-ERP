"""What a backup made by a real Odoo and a real pg_dump holds, and made-up ones easily lack."""

from __future__ import annotations

import json
import os
import shutil
import sqlite3
import tempfile
import unittest

from odoo_import.checks import run_check
from odoo_import.commands import perform_plan, perform_upload, perform_verify
from odoo_import.mapping import is_secret_column

from .fake_server import FakeStrata, FakeStrataServer
from .fixtures import ATTACHMENT_BYTES, ATTACHMENT_STORE, standard_tables
from .helpers import Table, create_backup, dump_for


class RealShapeCase(unittest.TestCase):
    def setUp(self) -> None:
        self.folder = tempfile.mkdtemp(prefix="odoo-import-")
        self.addCleanup(shutil.rmtree, self.folder, True)
        self.backup = os.path.join(self.folder, "backup.zip")
        self.work = os.path.join(self.folder, "work")

    def ask(self, sql: str, *values: object) -> list[tuple]:
        connection = sqlite3.connect(os.path.join(self.work, "staging.sqlite3"))
        try:
            return connection.execute(sql, values).fetchall()
        finally:
            connection.close()

    def errors(self) -> list[tuple]:
        return self.ask("SELECT kind,message FROM issues WHERE severity='error'")


class DumpShapeTests(RealShapeCase):
    def test_guard_lines_and_empty_comment_at_the_end_are_no_cut_off_dump(self) -> None:
        lines = ["\\restrict aB3dE", *dump_for(standard_tables()), "--", "", "\\unrestrict aB3dE"]
        create_backup(self.backup, dump_lines=lines, files={ATTACHMENT_STORE: ATTACHMENT_BYTES})
        run_check(self.backup, self.work)
        self.assertEqual(self.errors(), [])

    def test_a_cut_off_dump_is_still_found_behind_guard_lines(self) -> None:
        lines = ["\\restrict aB3dE", *dump_for(standard_tables(), footer=False), "\\unrestrict aB3dE"]
        create_backup(self.backup, dump_lines=lines, files={ATTACHMENT_STORE: ATTACHMENT_BYTES})
        run_check(self.backup, self.work)
        self.assertIn("dump_cut_off", [kind for kind, _message in self.errors()])

    def test_a_table_takes_over_its_parents_columns(self) -> None:
        lines = [
            "CREATE TABLE public.ir_actions (", "    id integer NOT NULL,", "    name jsonb NOT NULL", ");",
            "CREATE TABLE public.ir_act_client (", "    tag character varying NOT NULL", ")",
            "INHERITS (public.ir_actions);",
            "COPY public.ir_act_client (id, name, tag) FROM stdin;", '7\t{"en_US": "Home"}\thome', "\\.",
            "-- PostgreSQL database dump complete",
        ]
        create_backup(self.backup, dump_lines=lines)
        run_check(self.backup, self.work)
        self.assertEqual(self.errors(), [])
        self.assertEqual(self.ask("SELECT odoo_id FROM staged_rows WHERE table_name='ir_act_client'"), [(7,)])
        columns = self.ask("SELECT column_name FROM dump_columns WHERE table_name='ir_act_client' ORDER BY position")
        self.assertEqual(columns, [("id",), ("name",), ("tag",)])

    def test_marks_of_the_clean_up_are_no_files(self) -> None:
        files = {ATTACHMENT_STORE: ATTACHMENT_BYTES, "checklist/" + ATTACHMENT_STORE: b""}
        create_backup(self.backup, standard_tables(), files=files)
        run_check(self.backup, self.work)
        self.assertEqual(self.errors(), [])
        self.assertEqual(self.ask("SELECT COUNT(*) FROM archive_files"), [(1,)])

    def test_only_a_link_to_the_same_table_can_go_round(self) -> None:
        models = Table("ir_model", [("id", "integer"), ("model", "text")], [[5, "a.b"]])
        inherits = Table("ir_model_inherit", [("id", "integer"), ("parent_id", "integer")], [[5, 5]])
        key = ("ALTER TABLE ONLY public.ir_model_inherit ADD CONSTRAINT one FOREIGN KEY (parent_id) "
               "REFERENCES public.ir_model(id);")
        create_backup(self.backup, [models, inherits], extra_sql=key)
        run_check(self.backup, self.work)
        self.assertEqual(self.ask("SELECT message FROM issues WHERE kind='parent_loop'"), [])

    def test_keys_of_devices_and_servers_are_secrets(self) -> None:
        for table, column in (
            ("auth_totp_device", "key"), ("auth_passkey_key", "public_key"), ("mail_ice_server", "credential"),
            ("mail_push_device", "keys"), ("res_config_settings", "sfu_server_key"), ("ir_mail_server", "smtp_pass"),
            ("hr_employee", "pin"), ("payment_provider", "stripe_publishable"),
        ):
            self.assertTrue(is_secret_column(table, column), f"{table}.{column}")
        for table, column in (("ir_ui_view", "key"), ("res_partner", "credit_limit"), ("sale_order", "name")):
            self.assertFalse(is_secret_column(table, column), f"{table}.{column}")


class CompanyAndCurrencyTests(RealShapeCase):
    def upload(self, tables: list[Table], fake: FakeStrata) -> FakeStrataServer:
        create_backup(self.backup, tables, files={ATTACHMENT_STORE: ATTACHMENT_BYTES})
        run_check(self.backup, self.work)
        server = FakeStrataServer(fake)
        server.__enter__()
        self.addCleanup(server.__exit__)
        perform_plan(self.work, server.address, api_key="k")
        perform_upload(self.work, server.address, api_key="k", confirmation="YES")
        return server

    def test_what_belongs_to_an_unknown_company_stays_behind(self) -> None:
        tables = standard_tables()
        by_name = {table.name: table for table in tables}
        by_name["res_company"].rows.append([2, "Not On The Server"])
        contact = list(by_name["res_partner"].rows[0])
        contact[0], contact[1], contact[14] = 3, '{"en_US":"Hidden Example"}', 2
        by_name["res_partner"].rows.append(contact)
        template = list(by_name["product_template"].rows[0])
        template[0], template[1], template[13] = 2, '{"en_US":"Hidden Widget"}', 2
        by_name["product_template"].rows.append(template)
        by_name["product_product"].rows.append([2, 2, "HIDDEN", "", "t", None, ""])
        fake = FakeStrata()
        fake.seed_basics()
        self.upload(tables, fake)
        kept = json.dumps(fake.records, default=str)
        self.assertNotIn("Hidden Example", kept)
        self.assertNotIn("Hidden Widget", kept)
        left = dict(self.ask("SELECT table_name,reason FROM left_out_rows WHERE odoo_id IN (2,3)"))
        self.assertIn("every company could see", left["res_partner"])
        self.assertIn("every company", left["product_product"])

    def test_a_dozen_stays_a_dozen(self) -> None:
        tables = standard_tables()
        units = next(table for table in tables if table.name == "uom_uom")
        units.rows.append([2, "Dozens", "t", 1, "0.08333333333333333", "0.01"])
        units.rows.append([3, "Grams", "t", 1, "1000.0", "0.01"])
        units.rows.append([4, "Nothing", "t", 1, "0", "0.01"])
        fake = FakeStrata()
        fake.seed_basics()
        self.upload(tables, fake)
        kept = {unit["name"]: unit["factor"] for unit in fake.records["uom.uom"].values()}
        self.assertEqual(kept, {"Units": 1.0, "Dozens": 12.0, "Grams": 0.001})

    def test_files_go_where_they_stood_and_smaller_pictures_stay_behind(self) -> None:
        tables = standard_tables()
        files = next(table for table in tables if table.name == "ir_attachment")
        first = files.rows[0]
        files.rows.append([2, "small.png", "res.partner", "image_128", 1, *first[5:]])
        files.rows.append([3, "manual.pdf", "product.template", "", 1, *first[5:]])
        fake = FakeStrata()
        fake.seed_basics()
        self.upload(tables, fake)
        places = self.ask("SELECT attachment_id,target_model,target_field,state FROM attachment_targets ORDER BY attachment_id")
        self.assertEqual(places[0], (1, "res.partner", "image_1920", "uploaded"))
        self.assertEqual(places[1], (2, "", "", "left_out"))
        self.assertEqual(places[2][:1] + places[2][2:3], (3, "attachment_ids" if places[2][3] == "uploaded" else ""))

    def test_a_value_for_each_company_is_kept_aside_and_the_contact_goes_along(self) -> None:
        tables = standard_tables()
        contacts = next(table for table in tables if table.name == "res_partner")
        contacts.columns.append(("property_term", "jsonb"))
        contacts.rows[0].append('{"1": 4}')
        contacts.rows[1].append(None)
        tables.append(Table("ir_model_fields", [
            ("id", "integer"), ("model", "text"), ("name", "text"), ("ttype", "text"), ("relation", "text"),
            ("state", "text"), ("company_dependent", "boolean"),
        ], [[1, "res.partner", "property_term", "many2one", "res.partner", "base", "t"]]))
        fake = FakeStrata(extra_fields={"res.partner": [
            {"name": "property_term", "type": "many2one", "model": "res.partner", "string": "Term"}]})
        fake.seed_basics()
        self.upload(tables, fake)
        self.assertEqual(self.ask("SELECT state FROM upload_rows WHERE table_name='res_partner'"), [("sent",), ("sent",)])
        with open(os.path.join(self.work, "not_carried", "res_partner.jsonl"), encoding="utf-8") as handle:
            self.assertIn('"property_term":"{\\"1\\": 4}"', handle.read())

    def test_a_currency_the_server_has_is_linked_and_never_changed(self) -> None:
        tables = standard_tables()
        next(table for table in tables if table.name == "res_currency").rows[0][4] = "0.5"
        fake = FakeStrata()
        fake.seed_basics()
        before = json.dumps(fake.records["res.currency"], default=str, sort_keys=True)
        known = set(fake.records["res.currency"])
        server = self.upload(tables, fake)
        after = {key: value for key, value in fake.records["res.currency"].items() if key in known}
        self.assertEqual(json.dumps(after, default=str, sort_keys=True), before)
        self.assertEqual(perform_verify(self.work, server.address, api_key="k"), 0)


if __name__ == "__main__":
    unittest.main()
