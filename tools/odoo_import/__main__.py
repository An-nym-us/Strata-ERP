"""Command line for the Odoo 18 importer; with no command it starts the local page."""

from __future__ import annotations

import argparse
import os
import sys

from .commands import perform_check, perform_plan, perform_upload, perform_verify
from .errors import OperationError
from .server import ServerError
from .web import serve_web


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="python -m odoo_import",
        description="Check an Odoo 18 zip backup, then plan, upload or verify it against Strata.",
    )
    sub = parser.add_subparsers(dest="command")
    check = sub.add_parser("check", help="read and check the backup; uploads nothing")
    check.add_argument("backup", help="Odoo Database Manager zip backup")
    check.add_argument("--work", required=True, help="work folder for staging and reports")
    plan = sub.add_parser("plan", help="compare the checked backup with a Strata server; changes nothing")
    plan.add_argument("--work", required=True)
    plan.add_argument("--server", required=True, help="Strata address (https, or http only for this computer)")
    plan.add_argument("--company", default="", help="existing Strata company name for the primary Odoo company")
    upload = sub.add_parser("upload", help="test and save the planned import; asks for typed YES first")
    upload.add_argument("--work", required=True)
    upload.add_argument("--server", required=True)
    upload.add_argument("--company", default="")
    verify = sub.add_parser("verify", help="read everything back and compare with the checked backup")
    verify.add_argument("--work", required=True)
    verify.add_argument("--server", required=True)
    return parser


def _progress(message: str) -> None:
    print(message, flush=True)


def main(argv: list[str] | None = None) -> int:
    argv = list(sys.argv[1:] if argv is None else argv)
    if not argv:
        return serve_web(open_browser=True)
    parser = _parser()
    args = parser.parse_args(argv)
    if args.command is None:
        return serve_web(open_browser=True)
    try:
        if args.command == "check":
            code = perform_check(args.backup, args.work, _progress)
        elif args.command == "plan":
            code = perform_plan(args.work, args.server, company=args.company, progress=_progress)
        elif args.command == "upload":
            code = perform_upload(args.work, args.server, company=args.company, progress=_progress)
        elif args.command == "verify":
            code = perform_verify(args.work, args.server, progress=_progress)
        else:
            parser.error("unknown command")
            return 2
    except KeyboardInterrupt:
        print("Stopped. Nothing half-sent will be duplicated when you run the command again.", file=sys.stderr)
        return 130
    except (OperationError, ServerError) as error:
        print(f"Error: {error}", file=sys.stderr)
        return 1
    report = os.path.join(args.work, "report.html")
    print(f"Report: {report}", flush=True)
    if args.command == "upload" and code == 0:
        print("Upload finished. Verify is still to be done: run the verify command against the same server.", flush=True)
    return int(code)


if __name__ == "__main__":
    raise SystemExit(main())
