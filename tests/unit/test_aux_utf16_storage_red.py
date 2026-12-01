"""C policy functions must receive actual uint16_t objects."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2] / "src" / "fcitx5"


class AuxUtf16Storage(unittest.TestCase):
    def test_policy_calls_do_not_alias_char16_storage(self):
        for name in ("engine_internal_helpers.h", "aux_service.cpp"):
            with self.subTest(file=name):
                source = (ROOT / name).read_text()
                self.assertNotIn("reinterpret_cast<const uint16_t *>", source)


if __name__ == "__main__":
    unittest.main()
