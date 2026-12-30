"""The four commands as plain functions shared by the CLI and the local page."""

from __future__ import annotations

from .checks import run_check
from .errors import OperationError
from .plan import api_key_for_command, run_plan
from .server import StrataClient
from .staging import get_meta, open_staging
from .upload import run_upload
from .verify import run_verify


def perform_check(backup: str, work: str, progress=None) -> int:
    return run_check(backup, work, progress)


def perform_plan(
    work: str,
    server: str,
    api_key: str | None = None,
    company: str = "",
    progress=None,
    client: StrataClient | None = None,
) -> int:
    return run_plan(work, server, api_key=api_key, company_name=company, progress=progress, client=client)


def perform_upload(
    work: str,
    server: str,
    api_key: str | None = None,
    company: str = "",
    confirmation: str | None = None,
    progress=None,
    client: StrataClient | None = None,
    batch_size: int = 50,
    stop_after_batches: int | None = None,
) -> int:
    """Plan afresh (changes nothing on Strata), then test and save with confirmation."""
    import json

    key = api_key_for_command(api_key)
    active = client or StrataClient(server, key)
    try:
        connection = open_staging(work)
    except FileNotFoundError as error:
        raise OperationError(str(error)) from error
    try:
        planned_server = json.loads(get_meta(connection, "plan_server", "{}") or "{}").get("address", "")
        plan_errors = int(get_meta(connection, "plan_errors", "0") or 0)
        need_plan = (
            get_meta(connection, "plan_complete") != "1"
            or plan_errors > 0
            or planned_server != active.base
            or get_meta(connection, "plan_company", "") != company.strip().casefold()
        )
    finally:
        connection.close()
    plan_code = 0
    if need_plan:
        plan_code = run_plan(work, server, api_key=key, company_name=company, progress=progress, client=active)
        connection = open_staging(work)
        try:
            plan_errors = int(get_meta(connection, "plan_errors", "0") or 0)
        finally:
            connection.close()
    if plan_errors > 0:
        raise OperationError(
            "the plan has blocking errors; see report.html. Nothing was saved. "
            f"(plan exit code {plan_code})"
        )
    return run_upload(
        work,
        server,
        api_key=key,
        company_name=company,
        confirmation=confirmation,
        progress=progress,
        client=active,
        batch_size=batch_size,
        stop_after_batches=stop_after_batches,
    )


def perform_verify(
    work: str,
    server: str,
    api_key: str | None = None,
    progress=None,
    client: StrataClient | None = None,
) -> int:
    return run_verify(work, server, api_key=api_key, progress=progress, client=client)
