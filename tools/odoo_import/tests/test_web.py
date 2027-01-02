"""Local web page security refusals, token, Host/Origin checks, GET purity and job flow."""

from __future__ import annotations

import http.client
import json
import os
import shutil
import tempfile
import threading
import time
import unittest
from urllib.parse import urlencode

from odoo_import.tests.fixtures import standard_backup
from odoo_import.web import make_web_server


class WebTests(unittest.TestCase):
    def setUp(self) -> None:
        self.root = tempfile.mkdtemp(prefix="odoo-web-test-")
        self.work = os.path.join(self.root, "work")
        self.backup = os.path.join(self.root, "backup.zip")
        standard_backup(self.backup)
        self.httpd, self.state = make_web_server(token="fixed-test-token")
        self.port = int(self.httpd.server_address[1])
        self.thread = threading.Thread(target=self.httpd.serve_forever, daemon=True)
        self.thread.start()
        self.addCleanup(self._stop)
        self.addCleanup(shutil.rmtree, self.root, True)

    def _stop(self) -> None:
        self.httpd.shutdown()
        self.httpd.server_close()
        self.thread.join(timeout=5)

    def _request(
        self,
        method: str,
        path: str,
        *,
        host: str | None = None,
        origin: str | None = None,
        body: bytes | None = None,
        headers: dict[str, str] | None = None,
    ) -> tuple[int, dict[str, str], bytes]:
        connection = http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
        try:
            all_headers = {"Host": host if host is not None else f"127.0.0.1:{self.port}"}
            if origin is not None:
                all_headers["Origin"] = origin
            if body is not None:
                all_headers["Content-Type"] = "application/x-www-form-urlencoded"
            all_headers.update(headers or {})
            connection.request(method, path, body=body, headers=all_headers)
            response = connection.getresponse()
            data = response.read()
            return response.status, {key.lower(): value for key, value in response.getheaders()}, data
        finally:
            connection.close()

    def test_token_is_required_for_get_and_post(self) -> None:
        status, _headers, _body = self._request("GET", "/")
        self.assertEqual(status, 403)
        status, _headers, _body = self._request("GET", "/?token=wrong")
        self.assertEqual(status, 403)
        status, _headers, _body = self._request("GET", "/?token=fixed-test-token")
        self.assertEqual(status, 200)
        status, _headers, _body = self._request("POST", "/run", body=b"command=check")
        self.assertEqual(status, 403)

    def test_wrong_host_and_origin_are_refused(self) -> None:
        path = "/?token=fixed-test-token"
        status, _headers, _body = self._request("GET", path, host=f"evil.example:{self.port}")
        self.assertEqual(status, 403)
        status, _headers, _body = self._request("GET", path, host=f"127.0.0.1:{self.port + 1}")
        self.assertEqual(status, 403)
        status, headers, _body = self._request("GET", path, host=f"localhost:{self.port}")
        self.assertEqual(status, 200)
        # a browser sends the form with "Origin: null", which is refused, from a page that says "no-referrer"
        self.assertEqual(headers["referrer-policy"], "same-origin")
        status, _headers, body = self._request("GET", path, host=f"127.0.0.1:{self.port}")
        self.assertIn(b"<form", body)
        post = urlencode({"command": "check", "backup": self.backup, "work": self.work}).encode()
        status, _headers, _body = self._request(
            "POST", "/run?token=fixed-test-token", body=post,
            origin=f"http://evil.example:{self.port}",
        )
        self.assertEqual(status, 403)
        status, _headers, _body = self._request("POST", "/run?token=fixed-test-token", body=post, origin="null")
        self.assertEqual(status, 403)
        status, _headers, _body = self._request(
            "POST", "/run?token=fixed-test-token", body=post,
            origin=f"http://127.0.0.1:{self.port}",
        )
        self.assertIn(status, (303, 409))

    def test_get_page_does_not_create_work_or_report(self) -> None:
        status, _headers, body = self._request("GET", "/?token=fixed-test-token")
        self.assertEqual(status, 200)
        self.assertIsNone(self.state.job)
        self.assertFalse(os.path.exists(self.work))
        self.assertIn(b"name=\"key\"", body)
        self.assertIn(b"type=\"password\"", body)
        self.assertNotIn(b"<script", body)

    def test_the_form_keeps_what_was_typed_but_never_the_key(self) -> None:
        sent = {"command": "plan", "backup": f'"{self.backup}"', "work": f'"{self.work}"', "server": "http://127.0.0.1:1",
                "company": "A <b>", "key": "SECRET-KEY", "confirm": "YES"}
        status, _headers, _body = self._request("POST", "/run?token=fixed-test-token", body=urlencode(sent).encode())
        self.assertEqual(status, 303)
        self.assertEqual(self.state.job.work, self.work)  # without the quotes Windows puts around a copied path
        _status, _headers, body = self._request("GET", "/?token=fixed-test-token")
        page = body.decode("utf-8")
        self.assertIn(f'value="{self.backup}"', page)
        self.assertIn(f'value="{self.work}"', page)
        self.assertIn('value="A &lt;b&gt;"', page)
        self.assertNotIn("SECRET-KEY", page)
        self.assertNotIn('value="YES"', page)

    def test_check_button_runs_a_job_with_progress_and_report(self) -> None:
        post = urlencode({"command": "check", "backup": self.backup, "work": self.work}).encode()
        status, headers, _body = self._request("POST", "/run?token=fixed-test-token", body=post)
        self.assertEqual(status, 303)
        self.assertIn("/job?token=fixed-test-token", headers.get("location", ""))
        deadline = time.monotonic() + 60
        job_html = ""
        while time.monotonic() < deadline:
            status, _headers, body = self._request("GET", "/job?token=fixed-test-token")
            job_html = body.decode("utf-8")
            if "Status:</strong> done" in job_html or "finished with issues" in job_html:
                break
            time.sleep(0.05)
        self.assertIn("Check — progress", job_html)
        self.assertIn("report.html", job_html)
        status, headers, report = self._request("GET", "/report?kind=html&token=fixed-test-token")
        self.assertEqual(status, 200)
        self.assertIn("text/html", headers.get("content-type", ""))
        self.assertIn(b"Odoo 18 import", report)
        self.assertNotIn(b"<script", report)
        status, _headers, raw = self._request("GET", "/report?kind=json&token=fixed-test-token")
        self.assertEqual(status, 200)
        parsed = json.loads(raw)
        self.assertEqual(parsed["command"], "check")

    def test_upload_without_typed_yes_does_not_save(self) -> None:
        from odoo_import.tests.fake_server import FakeStrata, FakeStrataServer
        from odoo_import.checks import run_check
        from odoo_import.plan import run_plan

        fake = FakeStrata()
        fake.seed_basics()
        with FakeStrataServer(fake) as server:
            run_check(self.backup, self.work)
            run_plan(self.work, server.address, api_key="k")
            post = urlencode({
                "command": "upload", "backup": self.backup, "work": self.work,
                "server": server.address, "key": "k", "confirm": "",
            }).encode()
            status, _headers, _body = self._request("POST", "/run?token=fixed-test-token", body=post)
            self.assertEqual(status, 303)
            deadline = time.monotonic() + 60
            while time.monotonic() < deadline:
                _status, _headers, body = self._request("GET", "/job?token=fixed-test-token")
                if b"finished with issues" in body or b"Status:</strong> done" in body:
                    break
                time.sleep(0.05)
            self.assertEqual(len(fake.records["res.partner"]), 0)
            self.assertEqual(len(fake.records["product.product"]), 0)


if __name__ == "__main__":
    unittest.main()
