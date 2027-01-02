"""The only door to Strata: its web API over checked TLS, with no redirects and bounded retries."""

from __future__ import annotations

import email.utils
import http.client
import json
import socket
import ssl
import time
from typing import Callable, Iterator
from urllib.error import HTTPError, URLError
from urllib.parse import quote, urlsplit
from urllib.request import HTTPHandler, HTTPRedirectHandler, HTTPSHandler, ProxyHandler, Request, build_opener, getproxies


class ServerError(RuntimeError):
    """A request to Strata did not succeed."""

    def __init__(self, message: str, status: int | None = None, payload: object | None = None) -> None:
        super().__init__(message)
        self.message = message
        self.status = status
        self.payload = payload


class NetworkError(ServerError):
    """The connection failed before a complete answer was read."""


class BatchTooLarge(ServerError):
    """The JSON request would be too large for Strata's 32 MB body limit."""


class _NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        raise ServerError(
            f"Strata answered with redirect HTTP {code}; redirects are never followed with the API key",
            status=code,
        )


def _is_named_here(host: str) -> bool:
    """Whether the host is a name under localhost, as a Strata of several databases gives each of its databases here."""
    return host.endswith(".localhost")


class _ConnectionHere(http.client.HTTPConnection):
    """A connection for plain HTTP; a name under localhost is always this computer, whatever a name server says of it."""

    def connect(self) -> None:
        if _is_named_here(self.host):
            self.host, asked = "127.0.0.1", self.host
            try:
                super().connect()
            finally:
                self.host = asked
        else:
            super().connect()


class _HandlerHere(HTTPHandler):
    def http_open(self, req: Request):  # noqa: ANN201 - as urllib's own
        return self.do_open(_ConnectionHere, req)


def validate_address(address: str) -> str:
    """Return the normalized base URL, refusing plain HTTP except for this computer."""
    text = (address or "").strip()
    parts = urlsplit(text)
    if parts.scheme not in ("http", "https"):
        raise ServerError("the server address must begin with https:// (or http:// for this computer only)")
    if not parts.hostname:
        raise ServerError("the server address has no host name")
    if parts.username or parts.password:
        raise ServerError("put no user name or password in the server address; the API key is asked for separately")
    if parts.query or parts.fragment:
        raise ServerError("the server address must not contain a query or fragment")
    if parts.path not in ("", "/"):
        raise ServerError("the server address must be the server's root, without a path")
    host = parts.hostname.lower()
    try:
        port = parts.port
    except ValueError as error:
        raise ServerError(f"the server address has an invalid port: {error}") from error
    if parts.scheme == "http" and host not in ("127.0.0.1", "localhost", "::1") and not _is_named_here(host):
        raise ServerError(
            "plain http is refused for another computer; use https. http is allowed only for "
            "127.0.0.1, ::1, localhost and names ending in .localhost on this computer"
        )
    if ":" in host and not host.startswith("["):
        host_display = f"[{host}]"
    else:
        host_display = host
    if port is not None:
        host_display += f":{port}"
    return f"{parts.scheme}://{host_display}"


def _retry_after_seconds(value: str | None, attempt: int) -> float:
    if value:
        value = value.strip()
        try:
            return max(0.0, min(float(value), 30.0))
        except ValueError:
            parsed = email.utils.parsedate_to_datetime(value) if value else None
            if parsed is not None:
                return max(0.0, min(parsed.timestamp() - time.time(), 30.0))
    return float(min(2**attempt, 8))


class StrataClient:
    """Small JSON/raw HTTP client. The key exists only in this object and request headers."""

    def __init__(
        self,
        address: str,
        api_key: str,
        *,
        timeout: float = 30.0,
        sleep: Callable[[float], None] = time.sleep,
        max_retries: int = 4,
    ) -> None:
        self.base = validate_address(address)
        if not api_key:
            raise ServerError("no Strata API key was given")
        self._api_key = api_key
        self.timeout = timeout
        self._sleep = sleep
        self.max_retries = max_retries
        context = ssl.create_default_context()
        # plain http is for this computer alone, so it never goes by way of a proxy, which would read the key
        proxies = {scheme: proxy for scheme, proxy in getproxies().items() if scheme not in ("http", "all")}
        self._opener = build_opener(_NoRedirect(), ProxyHandler(proxies), _HandlerHere(), HTTPSHandler(context=context))

    def _headers(self, content_type: str | None = None) -> dict[str, str]:
        headers = {"Authorization": "Bearer " + self._api_key, "Accept": "application/json"}
        if content_type:
            headers["Content-Type"] = content_type
        return headers

    def _send(self, request: Request, *, idempotent: bool) -> bytes:
        for attempt in range(self.max_retries + 1):
            try:
                with self._opener.open(request, timeout=self.timeout) as response:
                    return response.read()
            except HTTPError as error:
                body = error.read(1024 * 1024)
                error.close()
                payload: object | None = None
                try:
                    payload = json.loads(body.decode("utf-8", errors="replace"))
                except ValueError:
                    payload = None
                if isinstance(payload, dict) and isinstance(payload.get("error"), dict):
                    said = str(payload["error"].get("message") or "")
                else:
                    said = body.decode("utf-8", errors="replace").strip()
                if error.code in (429, 503) and attempt < self.max_retries:
                    wait = _retry_after_seconds(error.headers.get("Retry-After"), attempt)
                    self._sleep(wait)
                    continue
                message = said or f"HTTP {error.code} {error.reason}"
                raise ServerError(f"Strata refused the request ({error.code}): {message}", error.code, payload) from None
            except ServerError:
                raise
            except (URLError, TimeoutError, socket.timeout, ConnectionError, http.client.HTTPException, OSError) as error:
                if idempotent and attempt < self.max_retries:
                    self._sleep(float(min(2**attempt, 8)))
                    continue
                reason = getattr(error, "reason", None) or str(error)
                raise NetworkError(f"the connection to Strata failed: {reason}") from None
        raise NetworkError("the connection to Strata failed after retries")

    def request_json(
        self,
        method: str,
        path: str,
        payload: object | None = None,
        *,
        idempotent: bool = True,
    ) -> object:
        data = None
        headers = self._headers("application/json" if payload is not None else None)
        if payload is not None:
            text = json.dumps(payload, ensure_ascii=False, separators=(",", ":"))
            encoded = text.encode("utf-8")
            if len(encoded) > 30 * 1024 * 1024:
                raise BatchTooLarge("the JSON request is near Strata's 32 MB body limit and is split")
            data = encoded
        request = Request(self.base + path, data=data, headers=headers, method=method)
        raw = self._send(request, idempotent=idempotent)
        if not raw:
            return {}
        try:
            return json.loads(raw.decode("utf-8", errors="strict"))
        except (UnicodeDecodeError, ValueError) as error:
            raise ServerError(f"Strata answered with something that is not JSON: {error}") from error

    def server_info(self) -> dict:
        result = self.request_json("GET", "/api")
        return result if isinstance(result, dict) else {}

    def session(self) -> dict:
        """Who the key belongs to, and the companies they work in."""
        result = self.request_json("GET", "/api/session")
        return result if isinstance(result, dict) else {}

    def models(self) -> list[dict]:
        result = self.request_json("GET", "/api/models")
        if not isinstance(result, list):
            raise ServerError("GET /api/models did not answer with a list")
        return [item for item in result if isinstance(item, dict)]

    def model(self, name: str) -> dict:
        result = self.request_json("GET", "/api/models/" + quote(name, safe=""))
        if not isinstance(result, dict):
            raise ServerError(f"GET /api/models/{name} did not answer with an object")
        return result

    def search(
        self,
        model: str,
        domain: list,
        fields: list[str] | None = None,
        *,
        limit: int = 0,
        order: str = "",
        active_test: bool | None = None,
    ) -> list[dict]:
        payload: dict[str, object] = {"domain": domain, "limit": limit}
        if fields is not None:
            payload["fields"] = fields
        if order:
            payload["order"] = order
        if active_test is False:
            payload["active_test"] = False
        result = self.request_json("POST", f"/api/models/{quote(model, safe='')}/search", payload)
        if not isinstance(result, dict):
            raise ServerError("search answer is not an object")
        records = result.get("records")
        if isinstance(records, list):
            return [item for item in records if isinstance(item, dict)]
        ids = result.get("ids", [])
        return [{"id": item} for item in ids if isinstance(item, int)]

    def read(self, model: str, ids: list[int], fields: list[str]) -> list[dict]:
        # Links to archived records (people who left, for one) are left out unless they are asked for.
        result = self.request_json(
            "POST", f"/api/models/{quote(model, safe='')}/read",
            {"ids": ids, "fields": fields, "context": {"active_test": False}},
        )
        if not isinstance(result, dict) or not isinstance(result.get("records"), list):
            raise ServerError("read answer has no records list")
        return [item for item in result["records"] if isinstance(item, dict)]

    def write(self, model: str, ids: list[int], values: dict) -> object:
        return self.request_json(
            "POST", f"/api/models/{quote(model, safe='')}/write", {"ids": ids, "values": values}
        )

    def import_rows(
        self, model: str, fields: list[str], rows: list[list[str]], mode: str
    ) -> dict:
        payload = {
            "fields": fields,
            "rows": rows,
            "mode": mode,
            "dates": "iso",
            "decimal": ".",
            "tracking": False,
        }
        result = self.request_json(
            "POST", f"/api/models/{quote(model, safe='')}/import", payload, idempotent=True
        )
        if not isinstance(result, dict):
            raise ServerError("import answer is not an object")
        return result

    def start_file(self, name: str, size: int) -> dict:
        result = self.request_json(
            "POST", "/api/files", {"name": name, "size": size}, idempotent=False
        )
        if not isinstance(result, dict) or not isinstance(result.get("id"), int):
            raise ServerError("starting a file upload gave no file id")
        return result

    def file_info(self, file_id: int) -> dict:
        result = self.request_json("GET", f"/api/files/{file_id}")
        if not isinstance(result, dict):
            raise ServerError("file information is not an object")
        return result

    def send_file_piece(self, file_id: int, place: int, piece: bytes) -> dict:
        headers = self._headers("application/octet-stream")
        headers["Content-Length"] = str(len(piece))
        request = Request(
            self.base + f"/api/files/{file_id}/{place}", data=piece, headers=headers, method="POST"
        )
        raw = self._send(request, idempotent=False)
        try:
            result = json.loads(raw.decode("utf-8", errors="strict"))
        except (UnicodeDecodeError, ValueError) as error:
            raise ServerError("a file-piece answer was not JSON") from error
        if not isinstance(result, dict):
            raise ServerError("a file-piece answer was not an object")
        return result

    def iter_file_content(self, file_id: int, chunk_size: int = 1024 * 1024) -> Iterator[bytes]:
        request = Request(
            self.base + f"/api/files/{file_id}/content",
            headers=self._headers(),
            method="GET",
        )
        for attempt in range(self.max_retries + 1):
            try:
                with self._opener.open(request, timeout=max(self.timeout, 60.0)) as response:
                    while True:
                        piece = response.read(chunk_size)
                        if not piece:
                            break
                        yield piece
                    return
            except HTTPError as error:
                body = error.read(1024 * 1024)
                error.close()
                if error.code in (429, 503) and attempt < self.max_retries:
                    self._sleep(_retry_after_seconds(error.headers.get("Retry-After"), attempt))
                    continue
                said = body.decode("utf-8", errors="replace").strip()
                raise ServerError(
                    f"reading a file back failed ({error.code}): {said or error.reason}", error.code
                ) from None
            except (URLError, TimeoutError, socket.timeout, ConnectionError, http.client.HTTPException, OSError) as error:
                reason = getattr(error, "reason", None) or str(error)
                raise NetworkError(f"the connection to Strata failed while reading a file: {reason}") from None
