"""A small stateful pretend Strata server on 127.0.0.1 for importer tests."""

from __future__ import annotations

from copy import deepcopy
import json
import socket
import threading
import time
from collections.abc import Callable
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import unquote, urlsplit


def field(name: str, kind: str, **kwargs: object) -> dict:
    item: dict[str, object] = {"name": name, "type": kind, "label": name, "required": False, "readonly": False}
    item.update(kwargs)
    return item


def default_models() -> dict[str, list[dict]]:
    selection = lambda values: [{"value": value, "label": value} for value in values]
    return {
        "res.currency": [
            field("id", "integer", readonly=True),
            field("name", "char", required=True, size=3),
            field("full_name", "char"),
            field("symbol", "char", required=True),
            field("rounding", "float", digits=6, default=0.01),
            field("active", "boolean", default=True),
            field("position", "selection", selection=selection(["after", "before"]), default="after"),
            field("currency_unit_label", "char"),
            field("currency_subunit_label", "char"),
        ],
        "res.currency.rate": [
            field("id", "integer", readonly=True),
            field("name", "date", required=True),
            field("rate", "float", required=True),
            field("currency_id", "many2one", model="res.currency", required=True),
            field("company_id", "many2one", model="res.company"),
        ],
        "res.partner.tag": [
            field("id", "integer", readonly=True),
            field("name", "char", required=True),
            field("partner_ids", "many2many", model="res.partner"),
        ],
        "res.partner": [
            field("id", "integer", readonly=True),
            field("name", "char"),
            field("type", "selection", selection=selection(["contact", "invoice", "delivery", "other"]), default="contact"),
            field("email", "char"),
            field("phone", "char"),
            field("street", "char"),
            field("street2", "char"),
            field("zip", "char"),
            field("city", "char"),
            field("vat", "char"),
            field("lang", "char"),
            field("state_id", "many2one", model="res.country.state"),
            field("country_id", "many2one", model="res.country"),
            field("active", "boolean", default=True),
            field("company_ids", "many2many", model="res.company"),
            field("tag_ids", "many2many", model="res.partner.tag"),
            field("parent_id", "many2one", model="res.partner"),
            field("kind", "selection", selection=selection(["person", "company"]), default="person"),
            field("image_1920", "many2one", model="ir.attachment", file="image"),
            field("attachment_ids", "many2many", model="ir.attachment", file="files"),
        ],
        "res.users": [
            field("id", "integer", readonly=True),
            field("partner_id", "many2one", model="res.partner", required=True),
            field("login", "char", required=True),
            field("active", "boolean", default=True),
            field("share", "boolean", default=False),
            field("company_id", "many2one", model="res.company", required=True),
            field("company_ids", "many2many", model="res.company"),
        ],
        "uom.category": [
            field("id", "integer", readonly=True),
            field("name", "char", required=True),
            field("kind", "selection", selection=selection(["count", "mass", "length", "volume", "area", "time", "other"]), default="other"),
        ],
        "uom.uom": [
            field("id", "integer", readonly=True),
            field("name", "char", required=True),
            field("active", "boolean", default=True),
            field("category_id", "many2one", model="uom.category", required=True),
            field("factor", "float", required=True),
            field("rounding", "float", default=0.01),
        ],
        "product.category": [
            field("id", "integer", readonly=True),
            field("name", "char", required=True),
            field("parent_id", "many2one", model="product.category"),
            field("complete_name", "char", readonly=True),
        ],
        "product.product": [
            field("id", "integer", readonly=True),
            field("name", "char", required=True),
            field("default_code", "char"),
            field("type", "selection", selection=selection(["consu", "service", "combo"]), required=True),
            field("categ_id", "many2one", model="product.category", required=True),
            field("uom_id", "many2one", model="uom.uom", required=True),
            field("list_price", "monetary", default=1.0),
            field("active", "boolean", default=True),
            field("sale_ok", "boolean", default=True),
            field("purchase_ok", "boolean", default=True),
            field("description", "text"),
            field("description_sale", "text"),
            field("description_purchase", "text"),
            field("company_id", "many2one", model="res.company"),
            field("weight", "float", default=0.0),
            field("volume", "float", default=0.0),
            field("image_1920", "many2one", model="ir.attachment", file="image"),
            field("attachment_ids", "many2many", model="ir.attachment", file="files"),
        ],
        "res.country": [
            field("id", "integer", readonly=True),
            field("name", "char", required=True),
            field("code", "char", required=True, size=2),
        ],
        "res.country.state": [
            field("id", "integer", readonly=True),
            field("name", "char", required=True),
            field("code", "char", required=True),
            field("country_id", "many2one", model="res.country", required=True),
        ],
        "res.company": [
            field("id", "integer", readonly=True),
            field("name", "char", required=True),
        ],
        "res.lang": [
            field("id", "integer", readonly=True),
            field("name", "char"),
            field("code", "char", required=True),
        ],
    }


class FakeStrata:
    def __init__(
        self,
        *,
        extra_models: dict[str, list[dict]] | None = None,
        extra_fields: dict[str, list[dict]] | None = None,
        with_lang: bool = False,
        refuse_marker: tuple[str, str] | None = None,
        drop_after_save_once: bool = False,
        wrong_id_count_once: bool = False,
    ) -> None:
        self.models = default_models()
        if not with_lang:
            self.models.pop("res.lang", None)
        for model, fields in (extra_models or {}).items():
            self.models[model] = [field("id", "integer", readonly=True), *fields]
        for model, fields in (extra_fields or {}).items():
            self.models.setdefault(model, []).extend(fields)
        self.records: dict[str, dict[int, dict]] = {model: {} for model in self.models}
        self.ext_ids: dict[tuple[str, str], int] = {}
        self.next_ids: dict[str, int] = {model: 1 for model in self.models}
        self.files: dict[int, dict] = {}
        self.next_file_id = 1
        self.import_calls: list[dict] = []
        self.refuse_marker = refuse_marker
        self.drop_after_save_once = drop_after_save_once
        self.wrong_id_count_once = wrong_id_count_once
        self.tamper_field: tuple[str, str, str] | None = None
        self.fail_read_model: str | None = None
        self.drop_after_save_happened = False
        self.closed: set[tuple[str, int]] = set()  # records the key's user may not read
        self.made_along: dict[str, Callable[[FakeStrata, dict], None]] = {}  # what the server makes by itself with a new record
        self.not_worked_in: set[int] = set()  # companies the key's user does not work in

    def add_record(self, model: str, values: dict, external_id: str | None = None) -> int:
        identifier = self.next_ids[model]
        self.next_ids[model] += 1
        record = {"id": identifier}
        for field in self.models[model]:
            if field["name"] == "id":
                continue
            record[field["name"]] = deepcopy(field.get("default"))
        record.update(values)
        self.records[model][identifier] = record
        if external_id:
            self.ext_ids[(model, external_id)] = identifier
        if model in self.made_along:
            self.made_along[model](self, record)
        return identifier

    def seed_basics(self) -> None:
        us = self.add_record("res.country", {"name": "United States", "code": "US"}, "base.us")
        self.add_record("res.country", {"name": "Canada", "code": "CA"}, "base.ca")
        self.add_record("res.country.state", {"name": "California", "code": "CA", "country_id": us})
        self.add_record("res.company", {"name": "Demo Co"}, "base.main_company")
        self.add_record("res.currency", {"name": "USD", "symbol": "$", "rounding": 0.01, "active": True}, "base.USD")
        self.add_record("res.currency", {"name": "CAD", "symbol": "$", "rounding": 0.01, "active": True}, "base.CAD")

    def detail(self, model: str) -> dict:
        fields = self.models.get(model)
        if fields is None:
            raise KeyError(model)
        return {
            "model": model,
            "description": model,
            "may": {"create": True, "write": True, "unlink": True},
            "fields": deepcopy(fields),
            "methods": [],
        }

    def _field(self, model: str, name: str) -> dict | None:
        return next((item for item in self.models.get(model, []) if item["name"] == name), None)

    def _display(self, model: str, identifier: int) -> str:
        record = self.records.get(model, {}).get(identifier)
        if record is None:
            return ""
        return str(record.get("name") or record.get("login") or f"#{identifier}")

    def _file_json(self, file_id: int) -> dict | None:
        item = self.files.get(file_id)
        if item is None:
            return None
        return {"id": file_id, "name": item["name"], "kind": "application/octet-stream", "size": item["size"], "small": False}

    def _output(self, model: str, record: dict, fields: list[str]) -> dict:
        out: dict[str, object] = {"id": record["id"]}
        for name in fields:
            if name == "id":
                continue
            info = self._field(model, name)
            if info is None:
                continue
            value = record.get(name)
            kind = info["type"]
            if info.get("file") == "files":
                out[name] = [self._file_json(item) for item in (value or []) if self._file_json(item)]
            elif info.get("file"):
                out[name] = self._file_json(value) if isinstance(value, int) else None
            elif kind == "many2one":
                out[name] = {"id": value, "name": self._display(info.get("model", ""), value)} if isinstance(value, int) else None
            elif kind == "many2many":
                out[name] = list(value or [])
            else:
                out[name] = value
        return out

    def leave_archived_links_out(self, model: str, records: list[dict]) -> None:
        """As the server does for whoever does not ask for archived records too."""
        for info in self.models[model]:
            linked = self.records.get(str(info.get("model")), {})
            for record in records if info["type"] == "many2many" and not info.get("file") else []:
                if info["name"] in record:
                    record[info["name"]] = [item for item in record[info["name"]] if linked.get(item, {}).get("active") is not False]

    def _resolve_field(self, model: str, path: str, value: object) -> tuple[str, object]:
        if path in ("id", ".id"):
            return path, value
        if "/" in path:
            name, by = path.rsplit("/", 1)
            info = self._field(model, name)
            if info is None:
                raise ValueError(f"unknown field {name}")
            target_model = info.get("model")
            target_records = self.records.get(str(target_model), {})
            if value in (None, ""):
                return name, ""
            if by == "id":
                if info["type"] == "many2many":
                    ids = []
                    for part in str(value).split(","):
                        part = part.strip()
                        if not part:
                            continue
                        found = self.ext_ids.get((str(target_model), part))
                        if found not in target_records:
                            raise ValueError(f"there is no external id {part} for {target_model}")
                        ids.append(found)
                    return name, ids
                found = self.ext_ids.get((str(target_model), str(value)))
                if found not in target_records:
                    raise ValueError(f"there is no external id {value} for {target_model}")
                return name, found
            if by == ".id":
                if info["type"] == "many2many":
                    ids = []
                    for part in str(value).split(","):
                        part = part.strip()
                        if part:
                            parsed = int(part)
                            if parsed not in target_records:
                                raise ValueError(f"there is no {target_model}#{parsed}")
                            ids.append(parsed)
                    return name, ids
                parsed = int(str(value))
                if parsed not in target_records:
                    raise ValueError(f"there is no {target_model}#{parsed}")
                return name, parsed
            raise ValueError(f"unsupported link path {path}")
        info = self._field(model, path)
        if info is None:
            raise ValueError(f"unknown field {path}")
        return path, value

    def _convert(self, info: dict, value: object, existing: dict | None) -> object:
        kind = info["type"]
        if value is None or value == "":
            if existing is not None:
                return False if kind == "boolean" else ([] if kind == "many2many" else None)
            if "default" in info:
                return deepcopy(info["default"])
            return False if kind == "boolean" else ([] if kind == "many2many" else None)
        if kind == "many2one":
            return int(value) if value not in (None, "") else None
        if kind == "boolean":
            if isinstance(value, bool):
                return value
            return str(value).lower() in ("true", "t", "1", "yes")
        if kind == "integer":
            return int(value)
        if kind in ("float", "monetary"):
            return float(value)
        if kind == "many2many":
            return list(value) if isinstance(value, list) else value
        if kind == "json":
            return value if not isinstance(value, str) else json.loads(value)
        if kind == "selection":
            choices = [item["value"] for item in info.get("selection", [])]
            if choices and value not in choices:
                raise ValueError(f"{value} is not one of the choices for {info['name']}")
            return value
        return str(value)

    def do_import(self, model: str, payload: dict) -> tuple[int, dict]:
        mode = payload.get("mode")
        if mode not in ("test", "save", "good"):
            return 400, {"error": {"message": "mode must be test, save or good", "name": "UserError"}}
        fields = payload.get("fields")
        rows = payload.get("rows")
        if not isinstance(fields, list) or not isinstance(rows, list):
            return 400, {"error": {"message": "fields and rows are lists", "name": "UserError"}}
        problems: list[dict] = []
        failed: list[int] = []
        updates: list[tuple[int, dict] | None] = []
        creates: list[tuple[str, dict] | None] = []
        seen_ext: set[str] = set()
        force_fail_marker = False
        for row_index, row in enumerate(rows):
            if not isinstance(row, list) or len(row) != len(fields):
                problems.append({"row": row_index, "column": -1, "message": "row has the wrong number of values"})
                failed.append(row_index)
                updates.append(None)
                creates.append(None)
                continue
            row_problem: str | None = None
            update_id: int | None = None
            external = ""
            values: dict[str, object] = {}
            try:
                for field_path, raw in zip(fields, row):
                    if field_path in ("id", ".id"):
                        if raw in (None, ""):
                            continue
                        if field_path == "id":
                            external = str(raw)
                            if (model, external) not in self.ext_ids:
                                if external in seen_ext:
                                    raise ValueError(f"the external id {external} stands twice in this file")
                                seen_ext.add(external)
                            else:
                                update_id = self.ext_ids[(model, external)]
                        else:
                            parsed = int(str(raw))
                            if parsed not in self.records[model]:
                                raise ValueError(f"there is no {model}#{parsed}")
                            update_id = parsed
                        continue
                    name, value = self._resolve_field(model, field_path, raw)
                    info = self._field(model, name)
                    if info is None or info.get("readonly"):
                        raise ValueError(f"field {name} is not writable")
                    values[name] = self._convert(info, value, self.records[model].get(update_id) if update_id else None)
                if self.refuse_marker is not None:
                    marker_field, marker_value = self.refuse_marker
                    if str(values.get(marker_field)) == marker_value:
                        row_problem = "this row is refused by the pretend server"
                        force_fail_marker = True
            except (ValueError, TypeError, json.JSONDecodeError) as error:
                row_problem = str(error)
            if row_problem:
                problems.append({"row": row_index, "column": -1, "message": row_problem})
                failed.append(row_index)
                updates.append(None)
                creates.append(None)
                continue
            if update_id is not None:
                updates.append((update_id, values))
                creates.append(None)
            else:
                updates.append(None)
                creates.append((external, values))
        if failed and mode == "save":
            response = {"saved": False, "created": 0, "updated": 0, "ids": [], "failed": failed, "problems": problems}
            self.import_calls.append({"model": model, "mode": mode, "fields": fields, "rows": rows, "response": response})
            return 200, response
        if mode == "test":
            response = {"saved": False, "created": 0, "updated": 0, "ids": [], "failed": failed, "problems": problems}
            self.import_calls.append({"model": model, "mode": mode, "fields": fields, "rows": rows, "response": response})
            return 200, response
        if mode == "save" and failed:
            response = {"saved": False, "created": 0, "updated": 0, "ids": [], "failed": failed, "problems": problems}
            self.import_calls.append({"model": model, "mode": mode, "fields": fields, "rows": rows, "response": response})
            return 200, response
        ids: list[int] = []
        for update, create in zip(updates, creates):
            if update is not None:
                update_id, values = update
                self.records[model][update_id].update(values)
                ids.append(update_id)
            elif create is not None:
                external, values = create
                identifier = self.add_record(model, values, external or None)
                ids.append(identifier)
        if self.wrong_id_count_once and ids:
            self.wrong_id_count_once = False
            ids = ids[:-1]
        if self.tamper_field is not None:
            tamper_model, tamper_name, tamper_value = self.tamper_field
            if tamper_model == model:
                for identifier in ids:
                    self.records[model][identifier][tamper_name] = tamper_value
                self.tamper_field = None
        response = {"saved": True, "created": len([item for item in creates if item]), "updated": len([item for item in updates if item]), "ids": ids, "failed": [], "problems": []}
        self.import_calls.append({"model": model, "mode": mode, "fields": fields, "rows": rows, "response": response})
        if self.drop_after_save_once and not self.drop_after_save_happened:
            self.drop_after_save_happened = True
            self._drop_pending = True
        return 200, response

    def _should_drop(self) -> bool:
        value = getattr(self, "_drop_pending", False)
        self._drop_pending = False
        return value


class FakeHandler(BaseHTTPRequestHandler):
    def log_message(self, format: str, *args) -> None:  # noqa: A002
        return

    @property
    def fake(self) -> FakeStrata:
        return self.server.fake  # type: ignore[attr-defined]

    def _read_body(self) -> bytes:
        length = int(self.headers.get("Content-Length") or "0")
        return self.rfile.read(length) if length else b""

    def _json(self, status: int, payload: object) -> None:
        raw = json.dumps(payload).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)

    def _error(self, status: int, message: str) -> None:
        self._json(status, {"error": {"message": message, "name": "UserError"}})

    def _authorized(self) -> bool:
        if not (self.headers.get("Authorization") or "").startswith("Bearer "):
            self._error(401, "an API key is needed")
            return False
        return True

    def do_GET(self) -> None:
        if not self._authorized():
            return
        parts = [unquote(item) for item in urlsplit(self.path).path.split("/") if item]
        fake = self.fake
        if parts == ["api"]:
            self._json(200, {"name": "strata", "version": "fake", "default_limit": 100})
            return
        if parts == ["api", "session"]:
            self._json(200, {"login": "importer", "allowed_company_ids": sorted(set(fake.records["res.company"]) - fake.not_worked_in)})
            return
        if parts == ["api", "models"]:
            self._json(200, [{"model": model, "description": model} for model in sorted(fake.models)])
            return
        if len(parts) == 3 and parts[:2] == ["api", "models"]:
            try:
                self._json(200, fake.detail(parts[2]))
            except KeyError:
                self._error(404, "no such model")
            return
        if len(parts) >= 3 and parts[:2] == ["api", "files"]:
            try:
                file_id = int(parts[2])
            except ValueError:
                self._error(404, "no such file")
                return
            item = fake.files.get(file_id)
            if item is None:
                self._error(404, "there is no such file")
                return
            if len(parts) == 3:
                out = fake._file_json(file_id)
                out.update({"received": len(item["data"]), "ready": item["ready"]})
                self._json(200, out)
                return
            if len(parts) == 4 and parts[3] == "content":
                if not item["ready"]:
                    self._error(404, "the file is not ready")
                    return
                raw = bytes(item["data"])
                self.send_response(200)
                self.send_header("Content-Type", "application/octet-stream")
                self.send_header("Content-Length", str(len(raw)))
                self.end_headers()
                self.wfile.write(raw)
                return
        self._error(404, "nothing lives here")

    def do_POST(self) -> None:
        if not self._authorized():
            return
        fake = self.fake
        parts = [unquote(item) for item in urlsplit(self.path).path.split("/") if item]
        raw_body = self._read_body()
        try:
            payload = json.loads(raw_body.decode("utf-8")) if raw_body and not (len(parts) >= 4 and parts[:2] == ["api", "files"] and parts[3].isdigit()) else {}
        except ValueError:
            self._error(400, "JSON expected")
            return
        if len(parts) >= 2 and parts[:2] == ["api", "files"]:
            if len(parts) == 2 and parts == ["api", "files"]:
                name = payload.get("name")
                size = payload.get("size")
                if not isinstance(name, str) or not name or not isinstance(size, int) or size < 0 or size > 2 * 1024**3:
                    self._error(400, "name and a valid size are needed")
                    return
                file_id = fake.next_file_id
                fake.next_file_id += 1
                fake.files[file_id] = {"id": file_id, "name": name, "size": size, "piece": 1024 * 1024, "data": bytearray(), "ready": size == 0}
                out = fake._file_json(file_id)
                out.update({"received": 0, "ready": size == 0, "piece": 1024 * 1024})
                self._json(200, out)
                return
            try:
                file_id = int(parts[2])
            except ValueError:
                self._error(404, "no such file")
                return
            item = fake.files.get(file_id)
            if item is None:
                self._error(404, "no such file")
                return
            if len(parts) == 4 and parts[3].isdigit():
                place = int(parts[3])
                body = raw_body
                if not body or len(body) > item["piece"] or place != len(item["data"]) or place + len(body) > item["size"]:
                    self._error(409 if place != len(item["data"]) else 400, "wrong piece or place")
                    return
                if len(body) < 256 * 1024 and place + len(body) < item["size"]:
                    self._error(400, "a non-final piece is too short")
                    return
                item["data"].extend(body)
                item["ready"] = len(item["data"]) == item["size"]
                out = fake._file_json(file_id)
                out.update({"received": len(item["data"]), "ready": item["ready"]})
                self._json(200, out)
                return
        if len(parts) >= 4 and parts[:2] == ["api", "models"]:
            model, action = parts[2], parts[3]
            if model not in fake.models:
                self._error(404, "no such model")
                return
            if action == "search":
                requested = payload.get("fields") or ["id"]
                records = []
                for record in fake.records[model].values():
                    if (model, record["id"]) not in fake.closed and all(record.get(field) in value for field, operator, value in payload.get("domain") or [] if operator == "in"):
                        records.append(fake._output(model, record, requested))
                self._json(200, {"ids": [item["id"] for item in records], "more": False, "records": records})
                return
            if action == "read":
                ids = payload.get("ids") or []
                requested = payload.get("fields") or ["id"]
                records = []
                if any((model, identifier) in fake.closed for identifier in ids):
                    self._error(403, "they do not exist, or you may not read them")
                    return
                if fake.fail_read_model != model:
                    for identifier in ids:
                        record = fake.records[model].get(identifier)
                        if record is not None:
                            records.append(fake._output(model, record, requested))
                if (payload.get("context") or {}).get("active_test") is not False:
                    fake.leave_archived_links_out(model, records)
                self._json(200, {"records": records})
                return
            if action == "write":
                ids = payload.get("ids") or []
                values = payload.get("values") or {}
                try:
                    for identifier in ids:
                        record = fake.records[model].get(identifier)
                        if record is None:
                            raise ValueError(f"there is no {model}#{identifier}")
                        for name, value in values.items():
                            info = fake._field(model, name)
                            if info is None or info.get("readonly"):
                                raise ValueError(f"field {name} is not writable")
                            if info["type"] == "many2many" and isinstance(value, dict) and ("add" in value or "remove" in value):
                                current = list(record.get(name) or [])
                                for add in value.get("add", []):
                                    if add not in current:
                                        current.append(add)
                                for remove in value.get("remove", []):
                                    if remove in current:
                                        current.remove(remove)
                                record[name] = current
                            else:
                                record[name] = fake._convert(info, value, record)
                except (ValueError, TypeError) as error:
                    self._error(400, str(error))
                    return
                self._json(200, {"ok": True})
                return
            if action == "import":
                status, result = fake.do_import(model, payload)
                if status == 200 and payload.get("mode") == "save" and fake._should_drop():
                    try:
                        self.connection.shutdown(socket.SHUT_RDWR)
                    except OSError:
                        pass
                    self.connection.close()
                    self.close_connection = True
                    return
                self._json(status, result)
                return
        self._error(404, "nothing lives here")


class FakeStrataServer:
    """Threaded pretend server with a context-manager life cycle."""

    def __init__(self, fake: FakeStrata | None = None) -> None:
        self.fake = fake or FakeStrata()
        self.httpd = ThreadingHTTPServer(("127.0.0.1", 0), FakeHandler)
        self.httpd.fake = self.fake  # type: ignore[attr-defined]
        self.port = int(self.httpd.server_address[1])
        self.address = f"http://127.0.0.1:{self.port}"
        self.thread = threading.Thread(target=self.httpd.serve_forever, daemon=True)

    def __enter__(self) -> "FakeStrataServer":
        self.thread.start()
        return self

    def __exit__(self, *args: object) -> None:
        self.httpd.shutdown()
        self.httpd.server_close()
        self.thread.join(timeout=5)
