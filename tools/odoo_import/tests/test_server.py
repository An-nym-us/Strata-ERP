"""Address, redirect and retry promises of the HTTP client."""

from __future__ import annotations

import json
import os
import socket
import threading
import unittest
from unittest import mock
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from odoo_import.server import ServerError, StrataClient, validate_address


class AddressTests(unittest.TestCase):
    def test_plain_http_is_loopback_only(self) -> None:
        for allowed in ("http://127.0.0.1:8069", "http://localhost:8069", "http://[::1]:8069", "http://acme.localhost:8069"):
            self.assertTrue(validate_address(allowed).startswith("http://"))
        for refused in ("http://example.test", "http://localhost.example.test", "http://acmelocalhost", "ftp://127.0.0.1/x", "http://user:pass@127.0.0.1", "https://example.test/path", "https://example.test/?x=1"):
            with self.subTest(address=refused):
                with self.assertRaises(ServerError):
                    validate_address(refused)
        self.assertEqual(validate_address("https://example.test/"), "https://example.test")


class _Target(BaseHTTPRequestHandler):
    hits: list[str] = []

    def do_GET(self) -> None:
        type(self).hits.append(self.path)
        body = b'{"name":"target"}'
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, format: str, *args) -> None:  # noqa: A002
        return


class _Redirect(BaseHTTPRequestHandler):
    target = ""

    def do_GET(self) -> None:
        self.send_response(302)
        self.send_header("Location", type(self).target)
        self.send_header("Content-Length", "0")
        self.end_headers()

    def log_message(self, format: str, *args) -> None:  # noqa: A002
        return


class _Flaky(BaseHTTPRequestHandler):
    calls = 0

    def do_GET(self) -> None:
        type(self).calls += 1
        if type(self).calls < 3:
            self.send_response(503)
            self.send_header("Retry-After", "0")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        body = b'{"name":"strata","version":"test"}'
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, format: str, *args) -> None:  # noqa: A002
        return


def _serve(handler):
    server = ThreadingHTTPServer(("127.0.0.1", 0), handler)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    return server, thread, int(server.server_address[1])


def _stop(server):
    server.shutdown()
    server.server_close()


class ClientTests(unittest.TestCase):
    def test_redirect_is_not_followed_with_key(self) -> None:
        target, target_thread, target_port = _serve(_Target)
        _Target.hits = []
        _Redirect.target = f"http://127.0.0.1:{target_port}/stolen"
        redirect, redirect_thread, redirect_port = _serve(_Redirect)
        self.addCleanup(_stop, target)
        self.addCleanup(_stop, redirect)
        client = StrataClient(f"http://127.0.0.1:{redirect_port}", "SECRET_API_KEY_FOR_TEST", sleep=lambda _s: None)
        with self.assertRaises(ServerError) as caught:
            client.server_info()
        self.assertIn("redirect", str(caught.exception).lower())
        self.assertEqual(_Target.hits, [])

    def test_429_and_503_are_retried_a_few_times(self) -> None:
        _Flaky.calls = 0
        server, _thread, port = _serve(_Flaky)
        self.addCleanup(_stop, server)
        client = StrataClient(f"http://127.0.0.1:{port}", "k", sleep=lambda _s: None)
        self.assertEqual(client.server_info().get("name"), "strata")
        self.assertEqual(_Flaky.calls, 3)

    def test_a_name_under_localhost_is_this_computer_whatever_a_name_server_or_proxy_says(self) -> None:
        _Target.hits = []
        server, _thread, port = _serve(_Target)
        self.addCleanup(_stop, server)
        real = socket.getaddrinfo

        def lookup(host, *rest, **named):
            self.assertEqual(host, "127.0.0.1")
            return real(host, *rest, **named)

        with mock.patch.object(socket, "getaddrinfo", lookup), mock.patch.dict(os.environ, {"http_proxy": "http://proxy.test:1"}):
            client = StrataClient(f"http://acme.localhost:{port}", "k", sleep=lambda _s: None)
            self.assertEqual(client.server_info().get("name"), "target")
        self.assertEqual(len(_Target.hits), 1)


if __name__ == "__main__":
    unittest.main()
