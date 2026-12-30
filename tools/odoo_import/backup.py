"""Inspect an Odoo 18 backup zip in place and stream its entries safely."""

from __future__ import annotations

from contextlib import nullcontext
from dataclasses import dataclass, field, replace
import codecs
import hashlib
import json
import os
import re
import stat
from typing import Iterator
import zipfile
import zlib

from .sql_parser import DumpRefused


PIECE_BYTES = 1024 * 1024
MAX_COMPRESSION_RATIO = 200
MAX_MANIFEST_BYTES = 16 * 1024 * 1024
_VERSION_18 = re.compile(r"^18\.0(?:[^0-9]|$)")
_DRIVE = re.compile(r"^[A-Za-z]:")
_FILESTORE = re.compile(r"(?:^|/)filestore/(?:(?![0-9a-f]{2}/|checklist/)[^/]+/)?((?:[0-9a-f]{2}|checklist)/.+)$")


class BackupError(ValueError):
    """The backup cannot be trusted or does not have the expected shape."""


@dataclass(frozen=True)
class ArchiveEntry:
    name: str
    file_size: int
    compressed_size: int
    is_directory: bool
    stored_as: str = ""  # its name in the zip, where the backup is laid out in another way


@dataclass
class SafeBackup:
    path: str
    sha256: str
    entries: list[ArchiveEntry]
    by_name: dict[str, ArchiveEntry]
    manifest: dict
    version: str  # "" when only the dump says it (no manifest)
    extras: list[str] = field(default_factory=list)
    archive: zipfile.ZipFile | None = None

    def dump_chunks(self) -> Iterator[bytes]:
        entry = self.by_name["dump.sql"]
        chunks = read_entry_chunks(self.path, "dump.sql", entry)
        yield from unpacked_chunks(chunks, entry.file_size) if entry.stored_as.endswith(".gz") else chunks

    def dump_lines(self) -> Iterator[str]:
        yield from decode_dump_lines(self.dump_chunks())

    def entry_chunks(self, name: str) -> Iterator[bytes]:
        entry = self.by_name.get(name)
        if entry is None:
            raise BackupError(f"archive entry '{name}' is not present")
        # One opened zip for all files: opening it reads the names of every file in it once more.
        if self.archive is None:
            self.archive = zipfile.ZipFile(self.path)
        yield from read_entry_chunks(self.path, name, entry, self.archive)

    def close(self) -> None:
        if self.archive is not None:
            self.archive.close()
            self.archive = None


def sha256_file(path: str) -> str:
    """Hash a file in pieces without holding it in memory."""
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        while True:
            piece = handle.read(PIECE_BYTES)
            if not piece:
                break
            digest.update(piece)
    return digest.hexdigest()


def _unsafe_name(name: str) -> str | None:
    if not name or "\x00" in name:
        return "empty name or zero byte"
    if "\\" in name:
        return "backslash in path"
    if name.startswith("/") or _DRIVE.match(name):
        return "absolute path or drive letter"
    parts = name.split("/")
    body = parts[:-1] if name.endswith("/") else parts
    if any(part in ("", ".", "..") for part in body):
        return "'..', '.' or an empty path component"
    if any(_DRIVE.match(part) for part in body):
        return "drive letter in a path component"
    return None


def find_places(names: list[str]) -> dict[str, str]:
    """Say which entries of a backup without a manifest (Odoo.sh's) are the dump and the files, by their usual names.

    The dump may lie in a folder and be packed once more (.gz); the files may lie under folders of the server
    they came from, with the name of the database between. Whatever else is there (logs, sessions) is not named here.
    """
    dumps = [name for name in names if name.rsplit("/", 1)[-1] in ("dump.sql", "dump.sql.gz")]
    dumps = dumps or [name for name in names if name.endswith((".sql", ".sql.gz"))]
    if not dumps:
        raise BackupError(
            "the zip has neither 'manifest.json' nor a database dump (dump.sql or dump.sql.gz): it is not a backup "
            "made by Odoo's database manager or by Odoo.sh"
        )
    if len(dumps) > 1:
        raise BackupError(f"the zip holds several database dumps ({', '.join(sorted(dumps)[:5])}); one is expected")
    places = {dumps[0]: "dump.sql"}
    taken = set()
    for name in names:
        found = _FILESTORE.search(name)
        if found and found.group(1) not in taken and not name.endswith("/"):
            taken.add(found.group(1))
            places[name] = "filestore/" + found.group(1)
    return places


def _check_name(name: str) -> None:
    reason = _unsafe_name(name)
    if reason:
        raise BackupError(f"unsafe archive entry '{name}': {reason}")


def _check_entry(info: zipfile.ZipInfo) -> ArchiveEntry:
    name = info.filename
    _check_name(name)
    mode = (info.external_attr >> 16) & 0xFFFF
    if stat.S_ISLNK(mode):
        raise BackupError(f"archive entry '{name}' is a symbolic link; links are refused")
    kind = stat.S_IFMT(mode)
    is_directory = name.endswith("/") or (kind == stat.S_IFDIR and info.file_size == 0)
    if kind not in (0, stat.S_IFREG, stat.S_IFDIR):
        raise BackupError(f"archive entry '{name}' is not a regular file or directory")
    if info.flag_bits & 0x1:
        raise BackupError(f"archive entry '{name}' is encrypted; encrypted backups are refused")
    if info.file_size > 0 and info.compress_size == 0:
        raise BackupError(f"archive entry '{name}' declares data but has no compressed bytes")
    if (
        info.file_size >= 64 * 1024
        and info.compress_size > 0
        and info.file_size / info.compress_size > MAX_COMPRESSION_RATIO
    ):
        raise BackupError(
            f"archive entry '{name}' has an absurd compression ratio "
            f"({info.file_size // info.compress_size}:1); it may be a zip bomb"
        )
    return ArchiveEntry(
        name=name,
        file_size=info.file_size,
        compressed_size=info.compress_size,
        is_directory=is_directory,
    )


def read_entry_chunks(
    path: str, name: str, entry: ArchiveEntry, opened: zipfile.ZipFile | None = None
) -> Iterator[bytes]:
    """Yield an entry in bounded pieces and verify its declared size and CRC."""
    try:
        with nullcontext(opened) if opened is not None else zipfile.ZipFile(path) as archive:
            info = archive.getinfo(entry.stored_as or name)
            if entry.is_directory:
                return
            with archive.open(info, "r") as handle:
                total = 0
                while True:
                    piece = handle.read(PIECE_BYTES)
                    if not piece:
                        break
                    total += len(piece)
                    if total > entry.file_size:
                        raise BackupError(
                            f"archive entry '{name}' is larger than the {entry.file_size} bytes it declares"
                        )
                    yield piece
                if total != entry.file_size:
                    raise BackupError(
                        f"archive entry '{name}' really has {total} bytes; {entry.file_size} were declared"
                    )
    except BackupError:
        raise
    except (zipfile.BadZipFile, zlib.error) as error:
        raise BackupError(f"archive entry '{name}' failed its zip checksum or size check: {error}") from error
    except (OSError, EOFError) as error:
        raise BackupError(f"archive entry '{name}' could not be read: {error}") from error


def unpacked_chunks(chunks: Iterator[bytes], packed_size: int) -> Iterator[bytes]:
    """Unpack a gzip file in bounded pieces; one that is cut off or unpacks to an absurd size is refused."""
    unpacker = zlib.decompressobj(wbits=31)
    most = max(64 * 1024 * 1024, packed_size * MAX_COMPRESSION_RATIO)
    total = 0
    begun = False
    try:
        for chunk in chunks:
            while chunk:
                if unpacker.eof:
                    unpacker = zlib.decompressobj(wbits=31)  # a gzip file may be several, one after another
                begun = True
                piece = unpacker.decompress(chunk, PIECE_BYTES)
                chunk = unpacker.unused_data if unpacker.eof else unpacker.unconsumed_tail
                total += len(piece)
                if total > most:
                    raise BackupError("the packed dump has an absurd compression ratio; it may be a zip bomb")
                if piece:
                    yield piece
        while begun and not unpacker.eof:
            piece = unpacker.decompress(b"", PIECE_BYTES)
            if not piece:
                raise BackupError("the packed dump is cut off")
            total += len(piece)
            yield piece
    except zlib.error as error:
        raise BackupError(f"the packed dump is damaged: {error}") from error


def version_in_dump(modules: list[tuple[str, str]]) -> str:
    """Return the version the database itself says, by its modules (name, version), or refuse any but Odoo 18.0."""
    version = next((version for name, version in modules if name == "base"), "")
    if not version:
        raise BackupError("the backup has no manifest.json and its database does not say its Odoo version")
    return validate_version({"version": version})


def validate_version(manifest: object) -> str:
    """Return the backup's version or refuse any version other than Odoo 18.0."""
    if not isinstance(manifest, dict):
        raise BackupError("manifest.json must be a JSON object")
    version = manifest.get("version")
    if not isinstance(version, str) or not version:
        raise BackupError("manifest.json does not say its Odoo version; only Odoo 18.0 backups are accepted")
    if not _VERSION_18.match(version):
        raise BackupError(
            f"this backup says Odoo version '{version}'. Only Odoo 18.0 backups are accepted; "
            "make a fresh backup from an Odoo 18.0 database."
        )
    return version


def open_backup(path: str) -> SafeBackup:
    """Validate the zip central directory, paths, ratio, manifest and version."""
    if not os.path.isfile(path):
        raise BackupError(f"the backup file does not exist: {path}")
    try:
        digest = sha256_file(path)
    except OSError as error:
        raise BackupError(f"the backup file cannot be read: {error}") from error
    try:
        archive = zipfile.ZipFile(path)
    except (zipfile.BadZipFile, OSError) as error:
        raise BackupError(f"the backup is not a readable zip file: {error}") from error
    with archive:
        entries: list[ArchiveEntry] = []
        by_name: dict[str, ArchiveEntry] = {}
        extras: list[str] = []
        infos = archive.infolist()
        by_manifest = any(info.filename == "manifest.json" for info in infos)
        places = {} if by_manifest else find_places([info.filename for info in infos])
        for info in infos:
            if not by_manifest and info.filename not in places:
                _check_name(info.filename)
                if not info.filename.endswith("/"):
                    extras.append(info.filename)  # logs and sessions of the server: named, never read
                continue
            entry = _check_entry(info)
            if not by_manifest:
                entry = replace(entry, name=places[info.filename], stored_as=info.filename)
            if entry.name in by_name:
                raise BackupError(f"archive entry '{entry.name}' appears twice")
            by_name[entry.name] = entry
            entries.append(entry)
    if not by_manifest:
        return SafeBackup(path=path, sha256=digest, entries=entries, by_name=by_name, manifest={}, version="", extras=extras)
    for required in ("manifest.json", "dump.sql"):
        entry = by_name.get(required)
        if entry is None or entry.is_directory:
            raise BackupError(f"the zip has no '{required}'; it is not an Odoo Database Manager backup")
    manifest_entry = by_name["manifest.json"]
    if manifest_entry.file_size > MAX_MANIFEST_BYTES:
        raise BackupError("manifest.json is absurdly large")
    raw = b"".join(read_entry_chunks(path, "manifest.json", manifest_entry))
    try:
        manifest = json.loads(raw.decode("utf-8", errors="strict"))
    except (UnicodeDecodeError, json.JSONDecodeError) as error:
        raise BackupError(f"manifest.json is not valid UTF-8 JSON: {error}") from error
    version = validate_version(manifest)
    for entry in entries:
        if entry.is_directory or entry.name in ("manifest.json", "dump.sql"):
            continue
        if entry.name.startswith("filestore/"):
            continue
        extras.append(entry.name)
    return SafeBackup(
        path=path,
        sha256=digest,
        entries=entries,
        by_name=by_name,
        manifest=manifest,
        version=version,
        extras=extras,
    )


def decode_dump_lines(chunks: Iterator[bytes]) -> Iterator[str]:
    """Decode a UTF-8 dump in chunks and yield complete lines, refusing invalid UTF-8."""
    decoder = codecs.getincrementaldecoder("utf-8")("strict")
    text = ""
    first = True
    for chunk in chunks:
        if first:
            first = False
            if chunk.startswith(b"PGDMP"):
                raise DumpRefused(
                    "dump.sql begins with PGDMP, a PostgreSQL custom-format dump. This importer "
                    "reads only plain SQL text; recreate the backup with Odoo Database Manager's "
                    "zip (plain) format."
                )
        try:
            text += decoder.decode(chunk)
        except UnicodeDecodeError as error:
            raise BackupError(f"dump.sql is not valid UTF-8: {error}") from error
        *lines, text = text.split("\n")
        yield from lines
    try:
        text += decoder.decode(b"", final=True)
    except UnicodeDecodeError as error:
        raise BackupError(f"dump.sql is not valid UTF-8: {error}") from error
    if text:
        yield text
