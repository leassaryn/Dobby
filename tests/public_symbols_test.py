"""Regression checks for the exported-symbol gate."""
from pathlib import Path
import runpy
import unittest

module = runpy.run_path(str(Path(__file__).resolve().parents[1] / "scripts" / "check-public-symbols.py"))
unexpected = module["unexpected_symbols"]
exported = module["exported_symbols"]

NM = """\
0000000000001000 T DobbyHook
0000000000001004 T log_set_level
0000000000001008 W dobby_register_image_load_callback
000000000000100c t local_helper
0000000000001010 U undefined_symbol
0000000000001014 T internal_helper
"""


class ExportTest(unittest.TestCase):
    def test_parses_global_defined_symbols(self):
        self.assertEqual(
            exported(NM), {"DobbyHook", "log_set_level", "dobby_register_image_load_callback", "internal_helper"}
        )

    def test_allowlisted_symbol_accepted(self):
        self.assertEqual(unexpected(NM, {"DobbyHook", "dobby_register_image_load_callback"}, {"log_set_level"}), ["internal_helper"])

    def test_unexpected_symbol_reported(self):
        self.assertEqual(unexpected(NM, {"DobbyHook"}, set()), ["dobby_register_image_load_callback", "internal_helper", "log_set_level"])


if __name__ == "__main__":
    unittest.main()