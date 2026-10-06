"""Offscreen Qt6 test with synthetic metadata only."""
import pathlib
import sys
import unittest
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / 'tools/settings'))
from qt_settings import QApplication, SettingsWindow, MockBackend


def schema(count=2):
    return dict(version=1, items=[dict(id=f'demo:{i}', section='General', key=f'Mode {i}',
        codec=2, enum=[dict(value=0, label='First'), dict(value=1, label='Second')])
        for i in range(count)])


class QtSettingsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QApplication([])

    def test_schema_growth_and_discard(self):
        for count in (1, 3):
            doc = schema(count); backend = MockBackend(doc)
            window = SettingsWindow(doc, backend); window.load(backend.read())
            self.assertEqual(len(window.controls), count)
            window.controls[0].setCurrentIndex(1)
            self.assertEqual(window.draft, {0: 1})
            window.discard()
            self.assertFalse(window.draft)
            self.assertEqual(backend.snapshot['items'][0]['value'], 'First')

    def test_unknown_value_preserved(self):
        doc = schema(1); doc['items'][0]['mock_value'] = 'Future'
        backend = MockBackend(doc); window = SettingsWindow(doc, backend)
        window.load(backend.read())
        self.assertIsNone(window.controls[0].currentData())
        self.assertFalse(window.draft)
        window.discard()
        self.assertEqual(window.original['items'][0]['value'], 'Future')

    def test_aliased_identity_is_read_only(self):
        doc = schema(2); doc['items'][1]['key'] = doc['items'][0]['key']
        window = SettingsWindow(doc, MockBackend(doc))
        window.load(dict(revision=1, items=[]))
        self.assertFalse(window.controls)
        live = MockBackend(schema(1)).read()
        with self.assertRaisesRegex(ValueError, 'mismatch'):
            window.load(live)

    def test_apply_and_failure(self):
        doc = schema(1); backend = MockBackend(doc)
        window = SettingsWindow(doc, backend); window.load(backend.read())
        window.controls[0].setCurrentIndex(1)
        result = backend.apply(window.original['revision'], list(window.draft.items()))
        window.load(result)
        self.assertEqual(window.original['items'][0]['value'], 'Second')
        self.assertFalse(window.draft)
        window.failed('partial save')
        window.update_buttons()
        self.assertFalse(window.apply_button.isEnabled())


if __name__ == '__main__':
    unittest.main()
