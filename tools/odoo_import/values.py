"""Interpret dump values and predict what Strata's typed fields would refuse, cut or change."""

from __future__ import annotations

from dataclasses import dataclass
import datetime as _datetime
from decimal import Context, Decimal, InvalidOperation, ROUND_HALF_UP
import json
import math
import re

from .mapping import FieldSpec

_INTEGER = re.compile(r"^[+-]?\d+$")
_DATE = re.compile(r"^\d{4}-\d{2}-\d{2}$")
_DATETIME = re.compile(r"^\d{4}-\d{2}-\d{2}[ T]\d{2}:\d{2}:\d{2}(?:\.\d{1,6})?(?:Z|[+-]\d{2}:\d{2})?$")
_MOST_WHOLE = 9007199254740992


def sql_data_type(sql_type: str) -> str:
    """Collapse a PostgreSQL column type to the handful of behaviours the importer needs."""
    lower = sql_type.lower().strip()
    if any(word in lower for word in ("bigint", "smallint", "integer", "int2", "int4", "int8", "serial")):
        return "integer"
    if "double" in lower or "real" in lower or "numeric" in lower or "decimal" in lower or lower.startswith("float"):
        return "number"
    if lower.startswith("money"):
        return "money"
    if "timestamp" in lower or lower.startswith("timestamptz"):
        return "datetime"
    if lower == "date":
        return "date"
    if lower.startswith("bool"):
        return "boolean"
    if lower in ("json", "jsonb"):
        return "json"
    if lower == "bytea":
        return "bytea"
    return "text"


def decode_translated(value: object, force: bool = False) -> tuple[str | None, int, str]:
    """Return the English text, the count of other translations, and an error kind if unusable."""
    if value is None:
        return None, 0, ""
    if not isinstance(value, str):
        return None, 0, "translated_not_json"
    stripped = value.strip()
    looks_like_json = stripped.startswith("{")
    if not looks_like_json:
        return value, 0, ""
    try:
        parsed = json.loads(stripped)
    except (ValueError, TypeError):
        return None, 0, "translated_not_json" if force else ""
    if not isinstance(parsed, dict) or not all(isinstance(item, str) for item in parsed.values()):
        return None, 0, "translated_not_json" if force else ""
    keys = sorted(parsed)
    english_key = None
    for candidate in ("en_US", "en_GB", "en"):
        if candidate in parsed:
            english_key = candidate
            break
    if english_key is None:
        for candidate in keys:
            if candidate.lower().startswith("en"):
                english_key = candidate
                break
    if english_key is None:
        return None, len(keys), "translated_no_english"
    other = sum(1 for key in keys if key != english_key and parsed.get(key, "") != "")
    return parsed[english_key], other, ""


def parse_decimal(text: str) -> Decimal | None:
    try:
        value = Decimal(text.strip())
    except (InvalidOperation, AttributeError):
        return None
    if not value.is_finite():
        return None
    return value


def number_would_change(value: Decimal, digits: int | None) -> bool:
    """Whether a double or a fixed-decimal field would change this decimal."""
    try:
        as_float = float(value)
    except (OverflowError, ValueError):
        return True
    if not math.isfinite(as_float):
        return True
    try:
        if Decimal(str(as_float)) != value:
            return True
    except (InvalidOperation, ValueError):
        return True
    if digits is not None and digits >= 0:
        try:
            rounded = value.quantize(Decimal(1).scaleb(-digits), rounding=ROUND_HALF_UP)
        except InvalidOperation:
            return True
        if rounded != value:
            return True
    return False


@dataclass(frozen=True)
class PreparedValue:
    cell: str
    error_kind: str = ""
    message: str = ""

    @property
    def ok(self) -> bool:
        return not self.error_kind


def _text_cell(value: str, spec: FieldSpec, field_name: str) -> PreparedValue:
    if "\x00" in value:
        return PreparedValue("", "zero_byte", f"field '{field_name}' contains a zero byte, which Strata refuses")
    if spec.size is not None and len(value.encode("utf-8")) > spec.size:
        return PreparedValue(
            "", "value_too_long", f"field '{field_name}' allows {spec.size} bytes at most; this value is longer"
        )
    return PreparedValue(value)


def _number_cell(value: str, spec: FieldSpec, field_name: str) -> PreparedValue:
    parsed = parse_decimal(value)
    if parsed is None:
        return PreparedValue("", "invalid_number", f"field '{field_name}' expects a finite number")
    if number_would_change(parsed, spec.digits):
        if spec.digits is not None and spec.digits >= 0:
            return PreparedValue(
                "",
                "number_would_change",
                f"field '{field_name}' keeps {spec.digits} decimals and would round or change this number",
            )
        return PreparedValue(
            "", "number_would_change", f"field '{field_name}' stores a double and would change this number"
        )
    return PreparedValue(str(parsed))


def _boolean_cell(value: str) -> PreparedValue:
    lowered = value.strip().lower()
    if lowered in ("t", "true", "1", "yes", "on"):
        return PreparedValue("true")
    if lowered in ("f", "false", "0", "no", "off"):
        return PreparedValue("false")
    return PreparedValue("", "invalid_boolean", "a yes/no field has neither a true nor a false value")


def prepare_value(
    raw: object,
    spec: FieldSpec,
    field_name: str,
    *,
    source_type: str = "text",
    translated: bool = False,
) -> PreparedValue:
    """Convert a staged source value to the text cell Strata's import API accepts."""
    if raw is None:
        return PreparedValue("")
    if not isinstance(raw, str):
        raw = str(raw)
    if raw == "":
        return PreparedValue("")
    target_type = spec.type
    if translated or (source_type == "json" and target_type in ("char", "text", "html")):
        text, _other, error = decode_translated(raw, force=source_type == "json" or translated)
        if error:
            messages = {
                "translated_not_json": f"field '{field_name}' is not a JSON translation object",
                "translated_no_english": f"field '{field_name}' has no English translation; other languages are listed as left out",
            }
            return PreparedValue("", "translation_invalid", messages.get(error, f"field '{field_name}' translation is unusable"))
        raw = "" if text is None else text
        if raw == "":
            return PreparedValue("")
    if target_type in ("char", "text", "html"):
        return _text_cell(raw, spec, field_name)
    if target_type == "selection":
        if spec.choices is not None and raw not in spec.choices:
            shown = raw if len(raw) <= 80 else raw[:77] + "..."
            return PreparedValue("", "unknown_choice", f"field '{field_name}' has no choice '{shown}'")
        return PreparedValue(raw)
    if target_type == "boolean":
        return _boolean_cell(raw)
    if target_type == "integer":
        if not _INTEGER.match(raw.strip()):
            return PreparedValue("", "invalid_integer", f"field '{field_name}' expects a whole number")
        number = int(raw.strip())
        if abs(number) > _MOST_WHOLE:
            return PreparedValue(
                "", "integer_out_of_range", f"field '{field_name}' stores this whole number in a double, which would change it"
            )
        return PreparedValue(str(number))
    if target_type in ("float", "monetary"):
        return _number_cell(raw, spec, field_name)
    if target_type == "date":
        if not _DATE.match(raw) or len(raw) != 10:
            return PreparedValue("", "invalid_date", f"field '{field_name}' expects a date like 2026-12-31")
        try:
            _datetime.date.fromisoformat(raw)
        except ValueError:
            return PreparedValue("", "invalid_date", f"field '{field_name}' is not a real date")
        return PreparedValue(raw)
    if target_type == "datetime":
        if not _DATETIME.match(raw):
            return PreparedValue("", "invalid_datetime", f"field '{field_name}' expects a date and time")
        try:
            _datetime.datetime.fromisoformat(raw.replace("Z", "+00:00"))
        except ValueError:
            return PreparedValue("", "invalid_datetime", f"field '{field_name}' is not a real date and time")
        return PreparedValue(raw.replace("T", " "))
    if target_type == "json":
        try:
            json.loads(raw)
        except (ValueError, TypeError):
            return PreparedValue("", "invalid_json", f"field '{field_name}' is not valid JSON")
        return PreparedValue(raw)
    return PreparedValue(raw)


def inverse_cell(raw: object, field_name: str) -> PreparedValue:
    """One divided by the value, to twelve digits: 0.08333333333333333, which stands for a twelfth, gives 12."""
    value = parse_decimal(raw) if isinstance(raw, str) else None
    if value is None or value <= 0:
        return PreparedValue("", "invalid_number", f"field '{field_name}' expects a number above zero")
    turned = Context(prec=12, rounding=ROUND_HALF_UP).divide(Decimal(1), value).normalize()
    return PreparedValue(format(turned, "f"))


def parse_link_id(raw: object) -> int | None:
    """Read a positive record id from a COPY cell, or None when empty."""
    if raw is None:
        return None
    text = str(raw).strip()
    if not text:
        return None
    if not _INTEGER.match(text):
        return -1
    value = int(text)
    return value if value > 0 else -1
