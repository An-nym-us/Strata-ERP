"""Backups downloaded from Odoo.sh: no manifest, a packed dump, everything under folders of the server."""

from __future__ import annotations

import gzip
import os
import unittest
import zipfile

from odoo_import.backup import BackupError, find_places, open_backup, unpacked_chunks
from odoo_import.tests.fixtures import ATTACHMENT_BYTES, ATTACHMENT_STORE, standard_backup, standard_tables
from odoo_import.tests.helpers import Table, create_odoo_sh_backup
from odoo_import.tests.test_checks import CheckCase, messages


def modules(version: str | None = "18.0.1.3") -> Table:
    columns = [("id", "integer"), ("name", "text"), ("state", "text"), ("latest_version", "text")]
    return Table("ir_module_module", columns, [[1, "web", "installed", "18.0.1.0"], [2, "base", "installed", version]])


class OdooShTests(CheckCase):
    def sh(self, tables: list[Table] | None = None, name: str = "sh.zip", **kwargs) -> str:
        path = os.path.join(self.root, name)
        given = tables if tables is not None else [modules(), *standard_tables()]
        return create_odoo_sh_backup(path, given, **kwargs)

    def test_it_is_read_as_the_same_backup_of_the_database_manager(self) -> None:
        logs = {"home/odoo/logs/odoo.log": b"line\n", "home/odoo/data/sessions/ab/SECRET-SESSION": b"SECRET-CONTENT"}
        code, report = self.run_case(self.sh(files={ATTACHMENT_STORE: ATTACHMENT_BYTES}, extra_entries=logs))
        self.assertTrue(report["backup"]["check_accepted"], messages(report))
        self.assertEqual(report["backup"]["version"], "18.0.1.3")
        self.assertEqual([one["status"] for one in report["files"]["attachments"]], ["ok"])
        self.assertEqual(messages(report, "missing_file") + messages(report, "no_files"), [])
        others = messages(report, "extra_archive_entry")
        self.assertEqual(len(others), 1)
        self.assertIn("2 other files", others[0])
        plain = os.path.join(self.root, "plain.zip")
        standard_backup(plain)
        _code, theirs = self.run_case(plain, os.path.join(self.root, "work-plain"))
        rows = {one["table"]: one["rows_read"] for one in report["tables"] if one["table"] != "ir_module_module"}
        self.assertEqual(rows, {one["table"]: one["rows_read"] for one in theirs["tables"]})

    def test_the_dump_is_found_wherever_it_lies(self) -> None:
        for index, name in enumerate(("dump.sql", "dump.sql.gz", "acme/dump.sql", "acme_daily.sql.gz")):
            with self.subTest(name=name):
                backup = self.sh(name=f"at{index}.zip", dump_name=name, files={ATTACHMENT_STORE: ATTACHMENT_BYTES})
                _code, report = self.run_case(backup, os.path.join(self.root, f"work{index}"))
                self.assertTrue(report["backup"]["check_accepted"], messages(report))

    def test_files_that_are_missing_stay_behind_and_are_named(self) -> None:
        _code, report = self.run_case(self.sh())
        self.assertTrue(report["backup"]["check_accepted"])
        self.assertEqual(len(messages(report, "no_files")), 1)
        self.assertEqual(messages(report, "missing_file"), [])
        self.assertEqual([one["status"] for one in report["files"]["attachments"]], ["missing"])
        other = b"another file"
        import hashlib

        digest = hashlib.sha1(other).hexdigest()
        some = self.sh(name="some.zip", files={f"{digest[:2]}/{digest}": other})
        _code, report = self.run_case(some, os.path.join(self.root, "work-some"))
        self.assertTrue(report["backup"]["check_accepted"])
        self.assertEqual(len(messages(report, "missing_file")), 1)

    def test_a_changed_file_is_still_refused(self) -> None:
        _code, report = self.run_case(self.sh(files={ATTACHMENT_STORE: ATTACHMENT_BYTES + b"X"}))
        self.assertFalse(report["backup"]["check_accepted"])

    def test_another_version_or_none_is_refused(self) -> None:
        for index, (tables, said) in enumerate((
            ([modules("17.0.1.3"), *standard_tables()], "17.0"),
            ([modules(None), *standard_tables()], "does not say"),
            (standard_tables(), "does not say"),
        )):
            with self.subTest(said=said, index=index):
                backup = self.sh(tables, name=f"v{index}.zip", files={ATTACHMENT_STORE: ATTACHMENT_BYTES})
                code, report = self.run_case(backup, os.path.join(self.root, f"work-v{index}"))
                self.assertNotEqual(code, 0)
                self.assertFalse(report["backup"]["check_accepted"])
                self.assertIn(said, " ".join(messages(report)))

    def test_a_zip_that_is_no_backup_and_one_of_two_databases_are_refused(self) -> None:
        for names, said in ((["notes.txt"], "neither"), (["a/dump.sql", "b/dump.sql.gz"], "several")):
            with self.assertRaises(BackupError) as caught:
                find_places(names)
            self.assertIn(said, str(caught.exception))
        for unsafe in ("../evil", "C:drive/file"):
            backup = self.sh(name="unsafe.zip", extra_entries={unsafe: b"x"})
            with self.assertRaises(BackupError):
                open_backup(backup)

    def test_places_of_files(self) -> None:
        sha = "ab" + "c" * 38
        for lies in (f"filestore/ab/{sha}", f"filestore/acme/ab/{sha}", f"home/odoo/data/filestore/acme-main-1/ab/{sha}"):
            self.assertEqual(find_places(["dump.sql", lies])[lies], f"filestore/ab/{sha}")
        places = find_places(["dump.sql", "filestore/acme/ab/", "my-filestore/ab/x", "x/filestore/acme/checklist/ab/" + sha])
        self.assertEqual(sorted(places.values()), ["dump.sql", f"filestore/checklist/ab/{sha}"])

    def test_a_packed_dump_that_is_cut_off_damaged_or_absurd_is_refused(self) -> None:
        text = os.urandom(3 * 1024 * 1024)
        packed = gzip.compress(text)
        self.assertEqual(b"".join(unpacked_chunks(iter([packed[:1000], packed[1000:]]), len(packed))), text)
        self.assertEqual(b"".join(unpacked_chunks(iter([packed + packed]), 2 * len(packed))), text + text)
        for broken in (packed[:-9], b"not packed at all"):
            with self.assertRaises(BackupError):
                b"".join(unpacked_chunks(iter([broken]), len(broken)))
        absurd = gzip.compress(b"\0" * (65 * 1024 * 1024))
        with self.assertRaises(BackupError) as caught:
            for _piece in unpacked_chunks(iter([absurd]), len(absurd)):
                pass
        self.assertIn("compression ratio", str(caught.exception))
        path = os.path.join(self.root, "cut.zip")
        with zipfile.ZipFile(path, "w") as archive:
            archive.writestr("dump.sql.gz", packed[:-9])
        code, report = self.run_case(path)
        self.assertNotEqual(code, 0)
        self.assertFalse(report["backup"]["check_accepted"])


if __name__ == "__main__":
    unittest.main()
