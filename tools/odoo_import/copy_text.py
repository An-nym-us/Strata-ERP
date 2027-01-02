"""Decode PostgreSQL COPY text fields without ever executing the SQL dump."""

from __future__ import annotations

from dataclasses import dataclass


class CopyTextError(ValueError):
    """A COPY row or field is not valid PostgreSQL text format."""


@dataclass(frozen=True)
class CopyRowError(CopyTextError):
    row_number: int
    expected: int
    found: int

    def __str__(self) -> str:
        return (
            f"COPY row {self.row_number} has {self.found} values; "
            f"{self.expected} columns were declared"
        )


_SIMPLE_ESCAPES = {
    "b": 0x08,
    "f": 0x0C,
    "n": 0x0A,
    "r": 0x0D,
    "t": 0x09,
    "v": 0x0B,
    "\\": 0x5C,
}


def unescape_field(encoded: str) -> str | None:
    """Decode one field of PostgreSQL COPY text; a whole-field \\N is SQL NULL."""
    if "\\" not in encoded:
        return encoded
    if encoded == "\\N":
        return None
    data = bytearray()
    index = 0
    while index < len(encoded):
        character = encoded[index]
        if character != "\\":
            data.extend(character.encode("utf-8"))
            index += 1
            continue
        index += 1
        if index >= len(encoded):
            raise CopyTextError("COPY text ends in a lone backslash")
        escape = encoded[index]
        if escape in _SIMPLE_ESCAPES:
            data.append(_SIMPLE_ESCAPES[escape])
            index += 1
        elif escape in "01234567":
            end = index + 1
            while end < len(encoded) and end < index + 3 and encoded[end] in "01234567":
                end += 1
            value = int(encoded[index:end], 8)
            if value > 255:
                raise CopyTextError("octal escape is larger than one byte")
            data.append(value)
            index = end
        elif escape == "x":
            end = index + 1
            while end < len(encoded) and end < index + 3 and encoded[end] in "0123456789abcdefABCDEF":
                end += 1
            if end == index + 1:
                raise CopyTextError("hex escape has no hexadecimal digit")
            data.append(int(encoded[index + 1 : end], 16))
            index = end
        else:
            raise CopyTextError(f"unknown COPY escape '\\{escape}'")
    try:
        return data.decode("utf-8", errors="strict")
    except UnicodeDecodeError as error:
        raise CopyTextError("escaped COPY field is not valid UTF-8") from error


def decode_copy_row(line: str, column_count: int, row_number: int) -> list[str | None]:
    """Split one COPY text row and decode every field."""
    fields = line.split("\t")
    if len(fields) != column_count:
        raise CopyRowError(row_number=row_number, expected=column_count, found=len(fields))
    try:
        return [unescape_field(field) for field in fields]
    except CopyTextError as error:
        raise CopyTextError(f"COPY row {row_number}: {error}") from error
