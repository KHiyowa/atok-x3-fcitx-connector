"""Synthetic page table reconstruction tests."""
import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / 'tools/settings'))
from page_layout import build, count, controls, name_page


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

    def test_unknown_class_and_page_naming(self):
        page = dict(id='unmapped', widgets=[widget(0, 0, 0x777, '省入力データの内容')])
        result = build(page)
        self.assertEqual(result['root']['children'][0]['kind'], 'unknown')
        self.assertTrue(result['anomalies'])
        self.assertEqual(name_page(page)[1], '省入力データ（自動）')
        self.assertEqual(name_page(dict(id='raw', widgets=[])), ('未分類（診断）', 'raw'))


if __name__ == '__main__':
    unittest.main()
