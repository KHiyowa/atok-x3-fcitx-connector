"""Stored prediction-frequency readback must preserve the three GUI choices."""
import ctypes
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class PredictionFrequencyTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory(prefix='prediction-frequency-')
        library = Path(cls.scratch.name) / 'profile.so'
        subprocess.run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                        str(ROOT / 'src/ipc/dicset_profile.c'), '-o', str(library)], check=True)
        cls.lib = ctypes.CDLL(str(library))
        cls.lib.dicset_profile_parse.argtypes = [ctypes.c_char_p, ctypes.c_size_t]
        cls.lib.dicset_profile_parse.restype = ctypes.c_void_p
        cls.lib.dicset_profile_free.argtypes = [ctypes.c_void_p]
        cls.lookup = cls.lib.dicset_profile_prediction_frequency
        cls.lookup.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p,
                               ctypes.POINTER(ctypes.c_char_p)]
        cls.lookup.restype = ctypes.c_int

    @classmethod
    def tearDownClass(cls):
        cls.scratch.cleanup()

    def query(self, value):
        data = ('[入力・変換]\n推測変換候補の表示頻度=' + value + '\n').encode()
        profile = self.lib.dicset_profile_parse(data, len(data))
        self.assertTrue(profile)
        try:
            out = ctypes.c_char_p(b'unchanged')
            code = self.lookup(profile, '入力・変換'.encode(),
                               '推測変換候補の表示頻度'.encode(), ctypes.byref(out))
            return code, out.value
        finally:
            self.lib.dicset_profile_free(profile)

    def test_valid_and_invalid_frequencies(self):
        for value in ('0', '1', '2'):
            with self.subTest(value=value):
                self.assertEqual(self.query(value), (0, value.encode()))
        for value in ('', '3', '10', '01', '0x1', '-1'):
            with self.subTest(value=value):
                self.assertEqual(self.query(value), (-1, b'unchanged'))

    def test_missing_other_key_and_section_are_not_overlaid(self):
        for data, section, key in (
                ('[入力・変換]\n'.encode(), '入力・変換', '推測変換候補の表示頻度'),
                ('[入力・変換]\n別のキー=1\n'.encode(), '入力・変換',
                 '推測変換候補の表示頻度'),
                ('[別の設定]\n推測変換候補の表示頻度=1\n'.encode(), '入力・変換',
                 '推測変換候補の表示頻度')):
            with self.subTest(data=data):
                profile = self.lib.dicset_profile_parse(data, len(data))
                self.assertTrue(profile)
                try:
                    out = ctypes.c_char_p(b'unchanged')
                    rc = self.lookup(profile, section.encode(), key.encode(),
                                     ctypes.byref(out))
                    self.assertEqual((rc, out.value), (1, b'unchanged'))
                finally:
                    self.lib.dicset_profile_free(profile)


if __name__ == '__main__':
    unittest.main()
