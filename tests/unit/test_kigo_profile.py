"""Readback contract for the three quoted half/full-width symbol sets."""
import ctypes
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class SymbolProfileTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory(prefix='kigo-profile-')
        library = Path(cls.scratch.name) / 'profile.so'
        subprocess.run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                        str(ROOT / 'src/ipc/dicset_profile.c'), '-o', str(library)], check=True)
        cls.lib = ctypes.CDLL(str(library))
        cls.lib.dicset_profile_parse.argtypes = [ctypes.c_char_p, ctypes.c_size_t]
        cls.lib.dicset_profile_parse.restype = ctypes.c_void_p
        cls.lib.dicset_profile_free.argtypes = [ctypes.c_void_p]
        cls.lookup = cls.lib.dicset_profile_kigo_value
        cls.lookup.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p,
                               ctypes.POINTER(ctypes.c_char_p), ctypes.POINTER(ctypes.c_int)]
        cls.lookup.restype = ctypes.c_int

    @classmethod
    def tearDownClass(cls):
        cls.scratch.cleanup()

    def query(self, key, value, section='入力・変換'):
        data = ('[' + section + ']\n' + key + '=' + value + '\n').encode()
        profile = self.lib.dicset_profile_parse(data, len(data))
        self.assertTrue(profile)
        try:
            out = ctypes.c_char_p(b'unchanged')
            quoted = ctypes.c_int(-1)
            code = self.lookup(profile, section.encode(), key.encode(),
                               ctypes.byref(out), ctypes.byref(quoted))
            return code, out.value, quoted.value
        finally:
            self.lib.dicset_profile_free(profile)

    def test_valid_quoted_values(self):
        for key, inner in (('半角記号指定文字', ''),
                           ('全角記号指定文字', '｡､･｢｣'),
                           ('学習記号指定文字', '!"#$%&\\~')):
            with self.subTest(key=key):
                self.assertEqual(self.query(key, '"' + inner + '"'),
                                 (0, inner.encode(), 1))

    def test_invalid_values_and_unrelated_section(self):
        key = '学習記号指定文字'
        for value in ('unquoted', '"A"', '"0"', '"' + '!' * 49 + '"'):
            with self.subTest(value=value):
                self.assertEqual(self.query(key, value), (-1, b'unchanged', -1))
        self.assertEqual(self.query(key, '"!"', section='他'), (1, b'unchanged', -1))


if __name__ == '__main__':
    unittest.main()
