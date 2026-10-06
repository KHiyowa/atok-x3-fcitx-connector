"""Offscreen Qt6 test with synthetic metadata only."""
import pathlib
import sys
import unittest
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / 'tools/settings'))
from qt_settings import QApplication, SettingsWindow, MockBackend, RadioEnumControl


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

    def test_page_tree_reviewed_radio_join_and_apply(self):
        doc = dict(version=1, items=[dict(id='mode', section='入力・変換', key='漢字入力モード',
            codec=2, enum=[dict(value=0, label='ローマ字入力'), dict(value=1, label='カナ入力')])],
            pages=[dict(id='CInputCnvMain_MainGtkTable', widgets=[
                dict(row=0, parent=0, widget_class=0x0c, control_id=0, radio_group=0, label='入力', flags=0),
                dict(row=1, parent=0, widget_class=0x22, control_id=0x627, radio_group=0, label='ローマ字入力(_R)', flags=0),
                dict(row=2, parent=0, widget_class=0x22, control_id=0x628, radio_group=0x627, label='カナ入力(_K)', flags=0)])])
        backend = MockBackend(doc)
        window = SettingsWindow(doc, backend); window.load(backend.read())
        self.assertEqual(window.tabs.count(), 8)
        self.assertEqual([window.tabs.tabText(i) for i in range(6)], ['入力・変換','辞書・学習','校正支援','パレット','キー・ローマ字','電子辞典検索'])
        control = window.controls[0]
        self.assertIsInstance(control, RadioEnumControl)
        self.assertEqual(control.currentIndex(), 0)
        control.setCurrentIndex(1)
        self.assertEqual(window.draft, {0: 1})
        self.assertTrue(window.apply_button.isEnabled())
        window.apply_button.click()
        self.assertIsNotNone(window.thread)
        window.thread.wait(2000)
        self.app.processEvents()
        self.assertEqual(window.original['items'][0]['value'], 'カナ入力')
        self.assertFalse(window.draft)
        self.assertFalse(window.apply_button.isEnabled())

    def test_shell_layout_and_diagnostic_leftovers(self):
        doc = dict(version=1, items=[], pages=[
            dict(id='CInputCnvMain_MainGtkTable', widgets=[]),
            dict(id='CAtutDlg_MainGtkTable', widgets=[]),
            dict(id='CSearchDlg_MainGtkTable', widgets=[]),
        ])
        window = SettingsWindow(doc, MockBackend(doc)); window.load(MockBackend(doc).read())
        shell = window.tabs.widget(0)
        self.assertEqual(shell.count(), 2)
        self.assertEqual(window.tabs.tabText(6), 'サブダイアログ（診断）')
        diag = window.tabs.widget(6)
        self.assertEqual(diag.layout().itemAt(0).widget().topLevelItemCount(), 1)
        self.assertEqual(diag.layout().itemAt(0).widget().topLevelItem(0).text(0), 'CSearchDlg_MainGtkTable')
        self.assertTrue(window.read_button.isEnabled())
        self.assertFalse(window.keycard_ok.isEnabled())
        self.assertEqual(window.keycard_ok.toolTip(), '未接続(再現デコレーション)')


if __name__ == '__main__':
    unittest.main()
