"""A tiny local-only web page with one starting token, no scripts and no stored API key."""

from __future__ import annotations

import html
import os
import secrets
import threading
import time
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from typing import Callable
from urllib.parse import parse_qs, urlsplit

from .commands import perform_check, perform_plan, perform_upload, perform_verify
from .errors import OperationError
from .server import ServerError


class Job:
    """In-memory progress of one action. It never retains the API key."""

    def __init__(self, command: str, work: str, server: str) -> None:
        self.command = command
        self.work = work
        self.server = server
        self.state = "running"
        self.exit_code: int | None = None
        self.message = ""
        self.logs: list[str] = []
        self.started = time.monotonic()
        self.finished: float | None = None
        self.lock = threading.Lock()

    def progress(self, message: str) -> None:
        with self.lock:
            self.logs.append(str(message))
            self.message = str(message)


class WebState:
    def __init__(self, token: str) -> None:
        self.token = token
        self.job: Job | None = None
        self.report_dir: str = ""
        self.typed: dict[str, str] = {}  # what the form was sent with last, without the key and the YES
        self.lock = threading.Lock()


def _esc(value: object) -> str:
    return html.escape("" if value is None else str(value), quote=True)


def _page(title: str, body: str) -> bytes:
    return (
        "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        f"<title>{_esc(title)}</title><style>"
        "body{font:16px system-ui,sans-serif;max-width:780px;margin:2rem auto;padding:0 1rem;color:#17202a;background:#f8fafc}"
        "h1{color:#1f4e79}label{display:block;margin:.8rem 0 .25rem;font-weight:600}"
        "input{width:100%;box-sizing:border-box;padding:.5rem;border:1px solid #aab4c0;border-radius:4px;font:inherit}"
        "button{margin:.9rem .5rem .9rem 0;padding:.65rem 1.3rem;border:0;border-radius:5px;background:#1f4e79;color:white;font:inherit;cursor:pointer}"
        "button:hover{background:#163a5a}.hint{color:#52606d;font-size:.9rem}"
        ".progress{height:1.2rem;background:#e2e8f0;border-radius:6px;overflow:hidden}.progress span{display:block;height:100%;width:45%;background:#2e8b57;animation:none}"
        ".log{background:#0f172a;color:#e2e8f0;padding:1rem;border-radius:5px;white-space:pre-wrap;font:13px ui-monospace,monospace}"
        ".error{color:#991b1b}.panel{background:white;border:1px solid #d5dde7;border-radius:8px;padding:1.2rem 1.5rem;margin-top:1rem}"
        "a{color:#1f4e79}section{margin-top:1rem}</style></head><body>"
        + body
        + "</body></html>"
    ).encode("utf-8")


def _form(state: WebState) -> bytes:
    action = "/run?token=" + state.token

    def typed(name: str) -> str:
        return ' value="' + _esc(state.typed.get(name, "")) + '"'

    body = (
        "<h1>Odoo 18 → Strata import</h1>"
        "<p class=\"hint\">Everything stays on this computer. The backup is only read; the SQL in it is never executed. "
        "The API key lives in this server's memory for the action and is never written to disk or shown again.</p>"
        "<div class=\"panel\"><form method=\"post\" action=\"" + _esc(action) + "\" autocomplete=\"off\">"
        "<label for=\"backup\">Backup zip (from Odoo's database manager or Odoo.sh)</label>"
        "<input id=\"backup\" name=\"backup\" type=\"text\" placeholder=\"path to backup.zip\" required" + typed("backup") + ">"
        "<label for=\"work\">Work folder (staging and reports)</label>"
        "<input id=\"work\" name=\"work\" type=\"text\" placeholder=\"path to a folder for this import\" required" + typed("work") + ">"
        "<label for=\"server\">Strata server address</label>"
        "<input id=\"server\" name=\"server\" type=\"url\" placeholder=\"https://strata.example or http://127.0.0.1:8069\"" + typed("server") + ">"
        "<label for=\"key\">Strata API key (password box; kept in memory only)</label>"
        "<input id=\"key\" name=\"key\" type=\"password\" autocomplete=\"new-password\" value=\"\">"
        "<label for=\"company\">Target Strata company (optional; matched by exact name)</label>"
        "<input id=\"company\" name=\"company\" type=\"text\" placeholder=\"leave empty to match by Odoo company name\"" + typed("company") + ">"
        "<label for=\"confirm\">Upload confirmation: type YES (names the server before the first save)</label>"
        "<input id=\"confirm\" name=\"confirm\" type=\"text\" placeholder=\"YES\">"
        "<div><button name=\"command\" value=\"check\" type=\"submit\">Check</button>"
        "<button name=\"command\" value=\"plan\" type=\"submit\">Plan</button>"
        "<button name=\"command\" value=\"upload\" type=\"submit\">Upload</button>"
        "<button name=\"command\" value=\"verify\" type=\"submit\">Verify</button></div>"
        "</form></div>"
        "<p class=\"hint\">Check needs only the backup and work folder. Plan and Upload also need the server and key. "
        "Upload runs a fresh plan, sends test batches, asks for the typed YES shown above, then saves in batches. "
        "After Upload, Verify is still to be done.</p>"
    )
    return _page("Odoo 18 import", body)


def _job_page(state: WebState) -> bytes:
    job = state.job
    if job is None:
        body = "<h1>No action yet</h1><p>Nothing has been started.</p><p><a href=\"/?token=" + _esc(state.token) + "\">Back to the form</a></p>"
        return _page("No action", body)
    with job.lock:
        state_name, message, logs, exit_code = job.state, job.message, list(job.logs), job.exit_code
    log_text = "\n".join(logs[-100:])
    status = f"{state_name}"
    if exit_code is not None:
        status += f" — exit code {exit_code}"
    report_links = ""
    if state_name != "running" and state.report_dir:
        report_links = (
            "<p><a href=\"/report?kind=html&amp;token=" + _esc(state.token) + "\" target=\"_blank\" rel=\"noopener\">Open report.html</a>"
            " &middot; <a href=\"/report?kind=json&amp;token=" + _esc(state.token) + "\">report.json</a></p>"
        )
    body = (
        "<h1>" + _esc(job.command.title()) + " — progress</h1>"
        f"<p><strong>Server:</strong> {_esc(job.server or '(not needed)')} &middot; <strong>Status:</strong> {_esc(status)}</p>"
        "<div class=\"progress\"><span></span></div>"
        f"<p class=\"hint\">{_esc(message)}</p>"
        f"<div class=\"log\">{_esc(log_text)}</div>"
        f"{report_links}"
        + (
            (f"<p class=\"error\">{_esc(job.message)}</p>")
            if state_name == "error"
            else ""
        )
        + (
            "<p class=\"hint\">This page refreshes while the action runs. "
            f"<a href=\"/job?token={_esc(state.token)}\">Refresh now</a>.</p>"
            if state_name == "running"
            else ""
        )
        + f"<p><a href=\"/?token={_esc(state.token)}\">Back to the form</a></p>"
    )
    page = _page(job.command.title() + " progress", body)
    if state_name == "running":
        page = page.replace(b"</head>", f"<meta http-equiv=\"refresh\" content=\"1;url=/job?token={_esc(state.token)}\"></head>".encode("utf-8"))
    return page


def _error_page(status: int, message: str) -> bytes:
    return _page(f"Refused ({status})", f"<h1>Refused ({status})</h1><p>{_esc(message)}</p>")


class Handler(BaseHTTPRequestHandler):
    server_version = "OdooImportLocal/0.1"

    def log_message(self, format: str, *args) -> None:  # noqa: A002 - override stdlib signature
        return

    @property
    def state(self) -> WebState:
        return self.server.web_state  # type: ignore[attr-defined]

    def _port(self) -> int:
        return int(self.server.server_address[1])

    def _has_valid_headers(self) -> tuple[bool, str]:
        port = self._port()
        host = (self.headers.get("Host") or "").strip().lower()
        allowed_hosts = {f"127.0.0.1:{port}", f"localhost:{port}"}
        if host not in allowed_hosts:
            return False, "Host must be 127.0.0.1 or localhost with this server's port"
        origin = self.headers.get("Origin")
        if origin is not None:
            allowed_origins = {f"http://127.0.0.1:{port}", f"http://localhost:{port}"}
            if origin.strip().lower() not in allowed_origins:
                return False, "Origin is not this local page"
        return True, ""

    def _has_token(self, query: dict[str, list[str]]) -> bool:
        values = query.get("token") or []
        return len(values) == 1 and secrets.compare_digest(values[0], self.state.token)

    def _send(self, status: int, body: bytes, content_type: str) -> None:
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Referrer-Policy", "same-origin")  # with "no-referrer" a browser says "Origin: null" when the form is sent
        self.send_header(
            "Content-Security-Policy",
            "default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; base-uri 'none'; frame-ancestors 'none'",
        )
        self.end_headers()
        self.wfile.write(body)

    def _refuse(self, status: int, message: str) -> None:
        self._send(status, _error_page(status, message), "text/html; charset=utf-8")

    def _check_request(self, query: dict[str, list[str]]) -> bool:
        valid, reason = self._has_valid_headers()
        if not valid:
            self._refuse(403, reason)
            return False
        if not self._has_token(query):
            self._refuse(403, "the random starting token is missing or wrong")
            return False
        return True

    def do_GET(self) -> None:
        parsed = urlsplit(self.path)
        query = parse_qs(parsed.query, keep_blank_values=True)
        if not self._check_request(query):
            return
        if parsed.path == "/":
            self._send(200, _form(self.state), "text/html; charset=utf-8")
            return
        if parsed.path == "/job":
            self._send(200, _job_page(self.state), "text/html; charset=utf-8")
            return
        if parsed.path == "/report":
            kind = (query.get("kind") or [""])[0]
            if kind not in ("html", "json"):
                self._refuse(400, "report kind must be html or json")
                return
            report_dir = self.state.report_dir
            if not report_dir:
                self._refuse(404, "there is no report yet")
                return
            name = "report.html" if kind == "html" else "report.json"
            path = os.path.join(report_dir, name)
            try:
                with open(path, "rb") as handle:
                    body = handle.read()
            except OSError:
                self._refuse(404, "the report file is not there yet")
                return
            self._send(200, body, "text/html; charset=utf-8" if kind == "html" else "application/json; charset=utf-8")
            return
        self._refuse(404, "nothing lives at that address")

    def _drain_refused_body(self) -> None:
        """Read a small refused POST body so Windows does not reset the connection before the 403."""
        try:
            length = int(self.headers.get("Content-Length") or "0")
        except ValueError:
            length = 0
        if 0 < length <= 1024 * 1024:
            try:
                self.rfile.read(length)
            except OSError:
                pass
        elif length > 1024 * 1024:
            self.close_connection = True

    def do_POST(self) -> None:
        parsed = urlsplit(self.path)
        query = parse_qs(parsed.query, keep_blank_values=True)
        valid, reason = self._has_valid_headers()
        if not valid or not self._has_token(query):
            self._drain_refused_body()
            self._refuse(403, reason or "the random starting token is missing or wrong")
            return
        if parsed.path != "/run":
            self._refuse(404, "only the form posts to /run")
            return
        try:
            length = int(self.headers.get("Content-Length") or "0")
        except ValueError:
            length = -1
        if length <= 0 or length > 1024 * 1024:
            self._refuse(400, "the form body is missing or too large")
            return
        raw = self.rfile.read(length)
        try:
            form = parse_qs(raw.decode("utf-8", errors="strict"), keep_blank_values=True)
        except (UnicodeDecodeError, ValueError):
            self._refuse(400, "the form is not UTF-8")
            return
        data = {key: (values[0] if values else "") for key, values in form.items()}
        command = data.get("command", "")
        if command not in ("check", "plan", "upload", "verify"):
            self._refuse(400, "command must be check, plan, upload or verify")
            return
        work = data.get("work", "").strip().strip('"')  # Windows copies a path with quotes around it
        backup = data.get("backup", "").strip().strip('"')
        server = data.get("server", "").strip()
        key = data.get("key", "")
        company = data.get("company", "").strip()
        confirmation = data.get("confirm", "")
        if not work:
            self._refuse(400, "the work folder is required")
            return
        if command == "check" and not backup:
            self._refuse(400, "the backup path is required for check")
            return
        if command in ("plan", "upload", "verify") and not server:
            self._refuse(400, "the server address is required")
            return
        if command in ("plan", "upload") and not key:
            self._refuse(400, "the API key is required for this action")
            return
        with self.state.lock:
            if self.state.job is not None and self.state.job.state == "running":
                self._refuse(409, "another action is still running; wait for it to finish")
                return
            job = Job(command, work, server)
            self.state.job = job
            before = self.state.typed.get("backup", "")
            self.state.typed = {"backup": backup or before, "work": work, "server": server, "company": company}
        thread = threading.Thread(
            target=_run_job,
            args=(self.state, job, command, backup, work, server, key, company, confirmation),
            daemon=True,
        )
        thread.start()
        self.send_response(303)
        self.send_header("Location", "/job?token=" + self.state.token)
        self.send_header("Content-Length", "0")
        self.send_header("Cache-Control", "no-store")
        self.end_headers()


def _run_job(
    state: WebState,
    job: Job,
    command: str,
    backup: str,
    work: str,
    server: str,
    key: str,
    company: str,
    confirmation: str,
) -> None:
    def progress(message: str) -> None:
        job.progress(message)

    code = 1
    message = ""
    try:
        if command == "check":
            code = perform_check(backup, work, progress)
        elif command == "plan":
            code = perform_plan(work, server, api_key=key, company=company, progress=progress)
        elif command == "upload":
            code = perform_upload(
                work, server, api_key=key, company=company, confirmation=confirmation, progress=progress
            )
        elif command == "verify":
            code = perform_verify(work, server, api_key=key, progress=progress)
    except (OperationError, ServerError) as error:
        message = str(error)
        code = 1
    except Exception as error:  # keep the local page alive, but show a short safe sentence
        message = f"{type(error).__name__}: {error}"
        code = 1
    with job.lock:
        job.exit_code = code
        job.state = "done" if code == 0 else "finished with issues"
        job.finished = time.monotonic()
        if message:
            job.message = message
            job.logs.append(message)
        state.report_dir = work if os.path.isdir(work) else state.report_dir


def make_web_server(
    host: str = "127.0.0.1",
    port: int = 0,
    token: str | None = None,
    opener: Callable | None = None,
) -> tuple[ThreadingHTTPServer, WebState]:
    """Create the threaded local server; binding on a port other than loopback is refused."""
    if host not in ("127.0.0.1",):
        raise ValueError("the local page may only listen on 127.0.0.1")
    server = ThreadingHTTPServer((host, port), Handler)
    web_state = WebState(token or secrets.token_urlsafe(32))
    server.web_state = web_state  # type: ignore[attr-defined]
    server.opener = opener  # type: ignore[attr-defined]
    return server, web_state


def serve_web(open_browser: bool = True) -> int:
    """Serve on a free loopback port and print/open the token-bearing address."""
    server, state = make_web_server()
    actual_port = int(server.server_address[1])
    url = f"http://127.0.0.1:{actual_port}/?token={state.token}"
    print(f"Odoo importer local page: {url}", flush=True)
    print("Listening on 127.0.0.1 only. Press Ctrl+C to stop.", flush=True)
    if open_browser:
        try:
            webbrowser.open(url)
        except Exception:
            pass
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nStopped.", flush=True)
    finally:
        server.server_close()
    return 0
