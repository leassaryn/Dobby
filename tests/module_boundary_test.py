"""Regression checks for the module boundary gate."""
from pathlib import Path
import runpy
import tempfile
import unittest

check = runpy.run_path(str(Path(__file__).resolve().parents[1] / "scripts/check-module-boundaries.py"))["check"]


class BoundaryTest(unittest.TestCase):
    def test_repository(self):
        check(Path(__file__).resolve().parents[1])

    def test_violation_detected(self):
        with tempfile.TemporaryDirectory() as tmp:
            bad = Path(tmp) / "src" / "core" / "bad.cc"
            bad.parent.mkdir(parents=True)
            bad.write_text('#include "backend/routing/route.h"\n')
            with self.assertRaises(ValueError):
                check(tmp)

    def test_allowed_edge_accepted(self):
        with tempfile.TemporaryDirectory() as tmp:
            good = Path(tmp) / "src" / "backend" / "ok.cc"
            good.parent.mkdir(parents=True)
            good.write_text('#include "core/hook_routing.h"\n#include "architecture/code_allocator.h"\n')
            check(tmp)


if __name__ == "__main__":
    unittest.main()