"""Run the importer's unittest suite from any current directory, without external packages."""

from __future__ import annotations

import os
import sys
import unittest


def main() -> int:
    here = os.path.dirname(os.path.abspath(__file__))
    parent = os.path.dirname(here)
    if parent not in sys.path:
        sys.path.insert(0, parent)
    suite = unittest.defaultTestLoader.discover(
        os.path.join(here, "tests"), pattern="test*.py", top_level_dir=parent
    )
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    raise SystemExit(main())
