"""Guard the intended converter sharing, separately from wire behavior tests."""
from pathlib import Path
import re
import unittest


class DicsetUtf8SharingTest(unittest.TestCase):
    def test_dicset_and_legacy_converter_share_decoder(self):
        source = (Path(__file__).resolve().parents[2] / "src/worker/main.c").read_text()
        dicset = source.split("static int dicset_get_reply(", 1)[1]
        dicset = re.split(r"\nstatic [^\n]+\(", dicset, maxsplit=1)[0]
        self.assertRegex(dicset, r"utf8_to_units_bounded\s*\(")
        legacy = re.search(
            r"static uint16_t \*utf8_to_units\([^)]*\)\s*\{([\s\S]*?)\n\}",
            source,
        )
        self.assertIsNotNone(legacy)
        self.assertRegex(legacy.group(1), r"utf8_to_units_bounded\s*\(")


if __name__ == "__main__":
    unittest.main()
