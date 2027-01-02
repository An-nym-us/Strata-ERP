"""Errors meant for a person at the command line or on the local page."""


class OperationError(RuntimeError):
    """A command cannot start or finish safely; the sentence says what to do."""

    def __init__(self, message: str) -> None:
        super().__init__(message)
        self.message = message
