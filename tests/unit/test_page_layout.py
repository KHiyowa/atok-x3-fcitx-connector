"""Synthetic page table reconstruction tests."""
import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / 'tools/settings'))
from page_layout import build, count, controls, name_page, PROPERTY_SHEETS, SHEET_ORDER, leftovers


def widget(row, parent, klass, label='', control=0):
    return dict(row=row, parent=parent, widget_class=klass, control_id=control,
                radio_group=0, label=label, flags=0)


class PageLayoutTest(unittest.TestCase):
    def test_first_child_chain_and_explicit_parent(self):
        page = dict(id='synthetic', widgets=[widget(0, 0, 0x0c),
            widget(1, 1, 0x02), widget(2, 2, 0x19, 'label'),
            widget(3, 0, 0x21, 'check', 22)])
        result = build(page)
        outer = result['root']['children'][0]
        self.assertEqual(outer['children'][0]['children'][0]['label'], 'label')
        self.assertEqual(outer['children'][1]['label'], 'check')
        self.assertEqual(count(result['root']), 5)
        self.assertEqual([x['control_id'] for x in controls(result['root'])], [0, 22])

    def test_leaf_parent_is_normal_anchor(self):
        page = dict(id='leaf', widgets=[widget(0, 0, 0x0c), widget(1, 0, 0x19),
                                      widget(2, 1, 0x21, control=9)])
        result = build(page)
        self.assertEqual(result['root']['children'][0]['children'][-1]['control_id'], 9)
        self.assertTrue(any('anchored after' in x for x in result['anchors']))
        self.assertEqual(result['anomalies'], [])

    def test_missing_parent_row_is_anomaly(self):
        page = dict(id='missing', widgets=[widget(0, 0, 0x0c), widget(1, 7, 0x21, control=3)])
        result = build(page)
        self.assertTrue(any('missing parent row 7' in x for x in result['anomalies']))

    def test_unknown_class_and_declared_page_naming(self):
        page = dict(id='unmapped', widgets=[widget(0, 0, 0x777, '省入力データの内容')])
        result = build(page)
        self.assertEqual(result['root']['children'][0]['kind'], 'unknown')
        self.assertTrue(result['anomalies'])
        self.assertEqual(name_page(page), ('サブダイアログ（診断）', 'unmapped'))
        self.assertEqual(name_page(dict(id='CInputCnvMain_MainGtkTable', widgets=[])), ('入力・変換', '基本'))
        self.assertEqual(name_page(dict(id='raw', widgets=[])), ('サブダイアログ（診断）', 'raw'))

    def test_declared_sheets_and_all_synthetic_pages_land_once(self):
        self.assertEqual(SHEET_ORDER, ('入力・変換','辞書・学習','校正支援','パレット','キー・ローマ字','電子辞典検索'))
        ids = ['CAtutDlg_MainGtkTable']
        for spec in PROPERTY_SHEETS.values():
            ids.extend(x for x in (spec.get('direct'), spec.get('shell')) if x)
            ids.extend(prefix + '_MainGtkTable' for _, prefix in spec['tree'] + spec['dialogs'] if prefix)
        pages = [dict(id=x, widgets=[]) for x in ids + ['Unlisted_MainGtkTable']]
        self.assertEqual([x['id'] for x in leftovers(pages)], ['Unlisted_MainGtkTable'])


if __name__ == '__main__':
    unittest.main()
