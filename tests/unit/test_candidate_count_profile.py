"""Stored candidate-window threshold must survive GUI readback."""
import ctypes
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class CandidateCountProfileTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory(prefix="candidate-count-")
        library = Path(cls.scratch.name) / "profile.so"
        subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-shared", "-fPIC", str(ROOT / "src/ipc/dicset_profile.c"),
                        "-o", str(library)], check=True)
        cls.lib = ctypes.CDLL(str(library))
        cls.lib.dicset_profile_parse.argtypes = [ctypes.c_char_p, ctypes.c_size_t]
        cls.lib.dicset_profile_parse.restype = ctypes.c_void_p
        cls.lib.dicset_profile_free.argtypes = [ctypes.c_void_p]
        cls.lookup = cls.lib.dicset_profile_candidate_count
        cls.lookup.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p,
                               ctypes.POINTER(ctypes.c_char_p)]
        cls.lookup.restype = ctypes.c_int

    @classmethod
    def tearDownClass(cls):
        cls.scratch.cleanup()

    def query(self, value):
        data = ("[入力・変換]\n次候補表示までの変換回数=" + value + "\n").encode()
        profile = self.lib.dicset_profile_parse(data, len(data))
        self.assertTrue(profile)
        try:
            out = ctypes.c_char_p(b"unchanged")
            code = self.lookup(profile, "入力・変換".encode(),
                               "次候補表示までの変換回数".encode(), ctypes.byref(out))
            return code, out.value
        finally:
            self.lib.dicset_profile_free(profile)

    def test_counts(self):
        for value in ("0", "2", "7", "99", "65535"):
            with self.subTest(value=value):
                self.assertEqual(self.query(value), (0, value.encode()))
        for value in ("", "-1", "65536", "1x"):
            with self.subTest(value=value):
                self.assertEqual(self.query(value), (-1, b"unchanged"))


if __name__ == "__main__":
    unittest.main()
