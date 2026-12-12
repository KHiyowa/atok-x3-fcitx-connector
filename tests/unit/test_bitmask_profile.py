"""Narrow, validated profile readback contract; no product assets required."""
import ctypes
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class BitmaskProfileTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory(prefix='bitmask-profile-')
        library = Path(cls.scratch.name) / 'profile.so'
        subprocess.run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                        str(ROOT / 'src/ipc/dicset_profile.c'), '-o', str(library)], check=True)
        cls.lib = ctypes.CDLL(str(library))
        cls.lib.dicset_profile_parse.argtypes = [ctypes.c_char_p, ctypes.c_size_t]
        cls.lib.dicset_profile_parse.restype = ctypes.c_void_p
        cls.lib.dicset_profile_free.argtypes = [ctypes.c_void_p]
        cls.lookup = cls.lib.dicset_profile_bitmask_value
        cls.lookup.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p,
                               ctypes.POINTER(ctypes.c_char_p)]
        cls.lookup.restype = ctypes.c_int

    @classmethod
    def tearDownClass(cls):
        cls.scratch.cleanup()

    def query(self, text, section='入力・変換', key='句読点モード'):
        data = text.encode()
        profile = self.lib.dicset_profile_parse(data, len(data))
        self.assertTrue(profile, 'fixture must parse before testing the lookup')
        try:
            out = ctypes.c_char_p(b'unchanged')
            code = self.lookup(profile, section.encode(), key.encode(), ctypes.byref(out))
            return code, out.value
        finally:
            self.lib.dicset_profile_free(profile)

    def test_punctuation_preserves_exact_text_and_bit_order(self):
        for value in ('1111', '0111', '1011', '1101', '1110', '0000'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\n句読点モード=' + value + '\n'),
                                 (0, value.encode()))

    def test_space_preserves_mixed_flags_and_leading_zeroes(self):
        for value in ('11111', '00000', '11010', '00101'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\nスペースキー全角入力=' + value + '\n',
                                            key='スペースキー全角入力'), (0, value.encode()))

    def test_fixed_input_bitmask_readback(self):
        key = '固定入力確定優先'
        for value in ('00000', '11111', '11010', '00101'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                 (0, value.encode()))
        for value in ('', '0000', '000000', '0000x'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                 (-1, b'unchanged'))

    def test_input_assistance_bitmask_readback(self):
        for key, width, value in (
                ('自動修復ローマ字', 3, '000'),
                ('自動修復カナ', 4, '0111'),
                ('長音・句読点の自動置換', 4, '1010')):
            for candidate, expected in ((value, 0), ('1' * width, 0),
                                        ('1' * (width - 1), -1),
                                        ('1' * width + '1', -1),
                                        ('x' * width, -1)):
                with self.subTest(key=key, value=candidate):
                    code, result = self.query('[入力・変換]\n' + key + '=' + candidate + '\n', key=key)
                    self.assertEqual((code, result),
                                     (expected, candidate.encode() if expected == 0 else b'unchanged'))

    def test_classical_kana_bitmask_readback(self):
        key = '文語モードでのかな制限'
        for value in ('000', '010', '111'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                 (0, value.encode()))
        for value in ('', '00', '0000', '0x0'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                 (-1, b'unchanged'))
        self.assertEqual(self.query('[入力・変換]\n', key=key), (1, b'unchanged'))

    def test_punctuation_conversion_bitmask_readback(self):
        key = '句読点変換文字種'
        for value in ('1011', '0101', '0000', '1111'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                 (0, value.encode()))
        for value in ('', '111', '11111', '111x'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                 (-1, b'unchanged'))

    def test_prediction_detail_bitmask_readback(self):
        key = '推測変換詳細モード'
        for value in ('101', '110', '111', '000'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                 (0, value.encode()))
        for value in ('', '10', '1111', '102'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                 (-1, b'unchanged'))
        self.assertEqual(self.query('[入力・変換]\n', key=key), (1, b'unchanged'))

    def test_proofreading_particle_sequence_readback(self):
        key = '校正支援助詞連続'
        for value in ('0000', '1111', '1010', '0101'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                 (0, value.encode()))
        for value in ('', '101', '10101', '10x0'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                 (-1, b'unchanged'))
        self.assertEqual(self.query('[入力・変換]\n', key=key), (1, b'unchanged'))

    def test_environment_dependent_character_detail_readback(self):
        key = '校正支援環境依存文字詳細'
        for value in ('101', '010', '110', '111', '000'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                 (0, value.encode()))
        for value in ('', '10', '1111', '102'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                 (-1, b'unchanged'))
        self.assertEqual(self.query('[入力・変換]\n', key=key), (1, b'unchanged'))

    def test_shift_space_bitmask_readback(self):
        key = 'シフトスペースキー全角入力'
        for value in ('00101', '00000', '11111', '10101'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                 (0, value.encode()))
        for value in ('', '0010', '001011', '0010x'):
            with self.subTest(value=value):
                self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                 (-1, b'unchanged'))
        self.assertEqual(self.query('[入力・変換]\n', key=key), (1, b'unchanged'))

    def test_wrong_width_or_nonbinary_value_is_error_not_fabricated_default(self):
        for key, values in [('句読点モード', ('', '111', '11111', '1112', '-111', ' 1111', '1111 ')),
                            ('スペースキー全角入力', ('', '1111', '111111', '00x00'))]:
            for value in values:
                with self.subTest(key=key, value=value):
                    self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                     (-1, b'unchanged'))

    def test_candidate_bitmask_keys_preserve_exact_text_and_width(self):
        widths = {
            '半角全角候補の自動追加': 4,
            '半角全角カタカナ候補の追加': 2,
            '半角全角英字候補の追加': 2,
            '半角全角数字候補の追加': 2,
            '半角全角記号候補の追加': 2,
            '後変換候補の追加': 5,
            'かな英字置換候補の追加': 2,
        }
        for key, width in widths.items():
            for value in ('1' * width, '0' * width, '1' * (width - 1) + '0',
                          '0' + '1' * (width - 1)):
                with self.subTest(key=key, value=value):
                    self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                     (0, value.encode()))

    def test_candidate_bitmask_wrong_width_is_error_not_fabricated_default(self):
        widths = {
            '半角全角候補の自動追加': 4,
            '半角全角カタカナ候補の追加': 2,
            '半角全角英字候補の追加': 2,
            '半角全角数字候補の追加': 2,
            '半角全角記号候補の追加': 2,
            '後変換候補の追加': 5,
            'かな英字置換候補の追加': 2,
        }
        for key, width in widths.items():
            for value in ('', '1' * (width - 1), '1' * (width + 1), '1' * (width - 1) + 'x'):
                with self.subTest(key=key, value=value):
                    self.assertEqual(self.query('[入力・変換]\n' + key + '=' + value + '\n', key=key),
                                     (-1, b'unchanged'))

    def test_all_verified_bitmasks_coexist_in_one_profile(self):
        values = {
            '句読点モード': '0111',
            'スペースキー全角入力': '10110',
            '半角全角候補の自動追加': '0111',
            '半角全角カタカナ候補の追加': '01',
            '半角全角英字候補の追加': '10',
            '半角全角数字候補の追加': '01',
            '半角全角記号候補の追加': '10',
            '後変換候補の追加': '10110',
            'かな英字置換候補の追加': '01',
            '句読点変換文字種': '0101',
        }
        text = '[入力・変換]\n' + ''.join(key + '=' + value + '\n' for key, value in values.items())
        for key, value in values.items():
            with self.subTest(key=key):
                self.assertEqual(self.query(text, key=key), (0, value.encode()))

    def test_missing_and_unverified_keys_do_not_expand_the_whitelist(self):
        text = '[入力・変換]\n入力文字種=全角カタカナ\n未知のビット設定=0101\n'
        self.assertEqual(self.query(text), (1, b'unchanged'))
        for key in ('入力文字種', '未知のビット設定', '句読点モード/../x',
                    '半角全角候補の自動追加/../x'):
            self.assertEqual(self.query(text, key=key), (1, b'unchanged'))
        self.assertEqual(self.query('[Other]\n句読点モード=0000\n', section='Other'),
                         (1, b'unchanged'))
        self.assertEqual(self.query('[Other]\n半角全角英字候補の追加=01\n', section='Other',
                                    key='半角全角英字候補の追加'), (1, b'unchanged'))
        # Absent whitelisted keys stay absent: never invent an all-ones default.
        self.assertEqual(self.query('[入力・変換]\n句読点モード=0111\n',
                                    key='後変換候補の追加'), (1, b'unchanged'))

    def test_each_query_uses_its_profile_not_a_saved_value_cache(self):
        self.assertEqual(self.query('[入力・変換]\n句読点モード=0111\n'), (0, b'0111'))
        self.assertEqual(self.query('[入力・変換]\n句読点モード=1011\n'), (0, b'1011'))


if __name__ == '__main__':
    unittest.main()
