"""Synthetic schema only; no product text or tables."""
import importlib.util
import pathlib
import unittest
import sys

path = pathlib.Path(__file__).resolve().parents[2] / 'tools/settings/normalize_schema.py'
sys.path.insert(0, str(path.parent))
spec = importlib.util.spec_from_file_location('schema', path)
schema = importlib.util.module_from_spec(spec)
spec.loader.exec_module(schema)
sys.path.insert(0, str(path.parent))
import extract_schema
from schema import validate_schema


def fixture():
    row = dict(table='demo', index='0', section='General', key='Mode', codec='2',
               enum_cnt='2', width='2', cat_mask='0x1', buf_off='0', min='0', max='1')
    row.update({f'default_{x}': '0' for x in 'abcd'})
    row.update(val0='0x0', val1='0x1', label0='First', label1='Second')
    return row


class SchemaTest(unittest.TestCase):
    def test_invalid_hash_rejected(self):
        with self.assertRaisesRegex(ValueError, 'invalid source hash'):
            schema.normalize([fixture()], 'hash')

    def test_wire_alias_is_marked_not_automatically_joined(self):
        a, b = fixture(), fixture(); b['index'] = '1'
        result = schema.normalize([a, b], '0' * 64)
        self.assertTrue(all(x['wire_identity_ambiguous'] for x in result['items']))
        self.assertFalse(any(x['writable'] for x in result['items']))

    def test_duplicate_enum_rejected(self):
        row = fixture(); row['val1'] = row['val0']
        with self.assertRaisesRegex(ValueError, 'duplicate enum choice'):
            schema.normalize([row], '0' * 64)

    def test_unknown_elf_rejected(self):
        with self.assertRaisesRegex(ValueError, 'unreviewed product version'):
            extract_schema.extract(b'not a supported product')

    def test_enum_is_not_automatically_writable(self):
        result = schema.normalize([fixture()], '0' * 64)
        self.assertEqual(result['items'][0]['enum'][1]['value'], 1)
        self.assertFalse(result['items'][0]['writable'])

    def test_sectionless_excluded(self):
        row = fixture(); row['section'] = ''
        self.assertEqual(len(schema.normalize([row], '0' * 64)['excluded']), 1)

    def test_duplicate_rejected(self):
        with self.assertRaises(ValueError):
            schema.normalize([fixture(), fixture()], 'hash')

    def test_bad_enum_rejected(self):
        row = fixture(); row['enum_cnt'] = '7'
        with self.assertRaises(ValueError):
            schema.normalize([row], 'hash')

    def test_pages_minimal_validation(self):
        from schema import validate_schema
        doc = dict(version=1, items=[], pages=[dict(id='synthetic', widgets=[dict(
            row=0, parent=0, widget_class=1, control_id=0, radio_group=0, flags=0, label='')])])
        self.assertIs(validate_schema(doc), doc)
        doc['pages'][0]['widgets'][0]['row'] = 1
        with self.assertRaisesRegex(ValueError, 'page row'):
            validate_schema(doc)


if __name__ == '__main__':
    unittest.main()
