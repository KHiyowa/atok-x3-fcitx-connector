"""Validate native registration/list payloads using synthetic target data only."""
import importlib.util
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[2]


def line(event, command, integers, strings=()):
    suffix = ''.join(f' str{i}_utf16be={value.encode("utf-16-be").hex()}'
                     for i, value in enumerate(strings))
    return (f'DICUT_CAPTURE event={event} ' + ('session=1 index=5 ' if event == 'aux_request' else '')
            + f'command=0x{command:08x} ni={len(integers)} ns={len(strings)} ints='
            + ','.join(map(str, integers)) + suffix)


class RegistrationEvidence(unittest.TestCase):
    target = {'word': '仮名', 'reading': 'かめい', 'part_of_speech': '固有人他',
              'dictionary_set': 'fixture-set'}

    def load(self):
        spec = importlib.util.spec_from_file_location('registration_evidence', ROOT / 'tools/probe/run_dicut_registration.py')
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        return module

    def fixture(self, *, swapped=False, ack=1, row_word=None, row_pos=4, dictionary='synthetic.dic', stamp=3072):
        keys = ['辞書セット名称'] + [f'fixture-key-{i}' for i in range(10)] + ['ユーザー辞書']
        values = ['"fixture-set"'] + [''] * 10 + [f'1,{dictionary}']
        dictionary_texts = ['', '辞書セット１'] + [item for pair in zip(keys, values) for item in pair]
        reading, word = self.target['reading'], self.target['word']
        return '\n'.join([
            line('aux_reply', 0xff200001, [7, 26, 0xff300001, 3, 1, 0, 12], dictionary_texts),
            line('aux_request', 0x0520002c, [7, 3, 0x0520002c, stamp, 4, 0, 0],
                 ['synthetic.dic', word if swapped else reading, reading if swapped else word]),
            line('aux_reply', 0x0520002c, [6, 0, 0x0530002c, stamp, ack, 0]),
            line('aux_reply', 0x05200001, [12, 2, 0x05300001, 256, 1, 1, 0, 1, 1, row_pos, 2, 0],
                 [reading, word if row_word is None else row_word]),
        ])

    def test_native_values_define_registration_and_listed_entry(self):
        result = self.load().decode_registration_evidence(self.fixture(), self.target)
        self.assertEqual(result['registration_strings'], ['synthetic.dic', 'かめい', '仮名'])
        self.assertEqual(result['listed_entry'], {'word': '仮名', 'reading': 'かめい', 'part_of_speech_code': 4})
        self.assertEqual(result['dictionary_resolution']['set_name'], 'fixture-set')
        self.assertEqual(result['dictionary_resolution']['user_dictionary_basename'], 'synthetic.dic')

    def test_swapped_fields_wrong_target_or_negative_ack_are_not_success(self):
        module = self.load()
        for text in (self.fixture(swapped=True), self.fixture(ack=0), self.fixture(row_word='別名'),
                     self.fixture(row_pos=1), self.fixture(dictionary='other.dic')):
            with self.assertRaises(ValueError):
                module.decode_registration_evidence(text, self.target)

    def test_no_list_reply_or_wrong_stamp_is_not_success(self):
        module = self.load()
        text = self.fixture()
        for invalid in ('\n'.join(text.splitlines()[:-1]),
                        text.replace('87031852,3072,1,0', '87031852,3073,1,0')):
            with self.assertRaises(ValueError):
                module.decode_registration_evidence(invalid, self.target)

    def test_transport_stamp_is_echoed_not_a_fixed_value(self):
        result = self.load().decode_registration_evidence(self.fixture(stamp=4097), self.target)
        self.assertEqual(result['listed_entry']['part_of_speech_code'], 4)

    def test_unsupported_pos_label_is_not_copied_onto_code_four(self):
        target = dict(self.target, part_of_speech='名詞')
        with self.assertRaises(ValueError):
            self.load().decode_registration_evidence(self.fixture(), target)


if __name__ == '__main__':
    unittest.main()
