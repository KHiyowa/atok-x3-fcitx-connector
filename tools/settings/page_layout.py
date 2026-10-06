"""Rebuild page layout trees from schema pages. Qt-free, heuristics documented.

The widget tables were recovered statically from the product ELF
(docs/propertyaux-schema-analysis-2026-10-06.md). This module interprets them
for diagnostic display only. Nesting follows the extracted parent index
verbatim: ``parent == row`` descends into the deepest open container (the
first-child chain), an explicit ``parent < row`` attaches to that row's node
and rewinds the open-container stack. A row naming a leaf as its parent is
reattached to the leaf's own parent and reported as an anomaly. This is not
proof of the original builder's exact geometry.
"""

# class id -> kind, from the recovered widget class enum.
CLASS_KIND = {
    0x01: 'window', 0x02: 'box', 0x03: 'box', 0x04: 'box', 0x05: 'box',
    0x07: 'table', 0x08: 'note', 0x09: 'page', 0x0b: 'scroll', 0x0c: 'frame',
    0x15: 'event', 0x16: 'space', 0x19: 'label', 0x1a: 'entry', 0x1c: 'spin',
    0x1e: 'button', 0x21: 'check', 0x22: 'radio', 0x24: 'option', 0x25: 'option',
    0x26: 'list', 0x27: 'list', 0x29: 'tree', 0x2d: 'checklist', 0x33: 'textview',
}
CONTAINER_KINDS = ('window', 'box', 'table', 'note', 'page', 'scroll', 'frame', 'event')
PANEL_KINDS = CONTAINER_KINDS + ('unknown',)

# Confirmed by in-page labels plus the verified schema join (report sec.4).
SHEET = '入力・変換'
PAGE_TITLES = {
    'CInputCnvMain_MainGtkTable': (SHEET, '基本'),
    'CInputCnvDlg_MainGtkTable': (SHEET, '入力・変換'),
    'CCandidateSet_MainGtkTable': (SHEET, '候補ウィンドウ'),
    'CAddCandidate_MainGtkTable': (SHEET, '追加する候補'),
    'CPltDlg_MainGtkTable': ('パレット', 'ATOKパレット'),
    'CKeyMainDlg_MainGtkTable': ('キー・ローマ字', 'キー割付'),
    'CRmjMainDlg_MainGtkTable': ('キー・ローマ字', 'ローマ字'),
    'CStyleDlg_MainGtkTable': ('キー・ローマ字', 'スタイル'),
    'CDicGakuDlg_MainGtkTable': ('辞書・学習', '辞書・学習'),
    'CMeddlerDlg_MainGtkTable': ('校正支援', '校正支援'),
}
# keyword -> (sheet, title). Applied only when a page really contains a label
# holding the keyword, so a visible title never exceeds the extracted data.
LABEL_TITLES = (
    ('省入力データの内容', (SHEET, '省入力データ')),
    ('確定履歴', (SHEET, '確定履歴')),
    ('和英自動モード', (SHEET, '和英自動モード変更')),
    ('半角全角', (SHEET, '半角全角変換')),
    ('句読点', (SHEET, '句読点変換')),
    ('文語', (SHEET, '文語')),
    ('コメント', (SHEET, 'コメント形式')),
    ('警告', (SHEET, '警告')),
    ('環境依存', ('校正支援', '環境依存文字')),
    ('印刷標準', ('校正支援', '印刷標準字体')),
    ('誤りチェック', ('校正支援', '誤りチェック')),
    ('校正支援', ('校正支援', '校正支援')),
)
SHEETS = ('入力・変換', '辞書・学習', '校正支援', 'パレット', 'キー・ローマ字',
          '電子辞典検索', '未分類（診断）')


def name_page(page):
    """(sheet, title) for a page id. Titles stay raw class names when unsure."""
    if page['id'] in PAGE_TITLES:
        return PAGE_TITLES[page['id']]
    labels = [w['label'] for w in page['widgets'] if w['label']]
    for keyword, (sheet, title) in LABEL_TITLES:
        if any(keyword in x for x in labels):
            return sheet, page['id'] if title == page['id'] else title + '（自動）'
    return '未分類（診断）', page['id']


def build(page):
    """Return {'root': node, 'anchors': [..], 'anomalies': [str]} for one page.

    A row naming a non-container (label/space/check/...) as its parent is the
    normal anchor convention of the linear table: it attaches after that row
    inside the anchor's own parent, recorded in ``anchors``. Missing parent
    rows are real anomalies.
    """
    nodes, anchors, anomalies = {}, [], []
    root = dict(row=None, kind='box', label='', control_id=0, radio_group=0, children=[])
    stack = [root]

    def resolve(row, fallback):
        node = nodes.get(row)
        if node is None:
            anomalies.append('missing parent row %s' % row)
            return fallback
        while node is not None and node['kind'] not in PANEL_KINDS:
            anchors.append('row %s anchored after %s (%s)' % (row, node['row'], node['kind']))
            node = node.get('host')
        return node if node is not None else fallback

    for widget in page['widgets']:
        kind = CLASS_KIND.get(widget['widget_class'])
        if kind is None:
            anomalies.append('row %d: unknown widget class 0x%x' % (widget['row'], widget['widget_class']))
            kind = 'unknown'
        node = dict(row=widget['row'], kind=kind, label=widget['label'],
                    control_id=widget['control_id'], radio_group=widget['radio_group'], children=[])
        if widget['parent'] == widget['row']:
            host = stack[-1]
        else:
            host = resolve(widget['parent'], stack[-1])
            while len(stack) > 1 and stack[-1]['row'] is not None and stack[-1]['row'] > widget['parent']:
                stack.pop()
        node['host'] = host
        host['children'].append(node)
        nodes[widget['row']] = node
        if kind in CONTAINER_KINDS:
            stack.append(node)
    return dict(root=root, anchors=anchors, anomalies=anomalies)


def count(node):
    return 1 + sum(count(x) for x in node['children'])


def controls(node):
    """Every non-structural control node under the tree, in row order."""
    found = []
    for child in node['children']:
        if child['kind'] in CONTAINER_KINDS:
            found.extend(controls(child))
        else:
            found.append(child)
    return found
