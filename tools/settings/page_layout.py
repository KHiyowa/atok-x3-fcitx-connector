"""Schema page-tree reconstruction and reviewed property-sheet declaration.

The structure is a best-effort reconstruction from the bundled at12_d_property
help and in-page labels; binary proof of InitCategoryTree has not been done.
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

SHEET_ORDER = ('入力・変換', '辞書・学習', '校正支援', 'パレット', 'キー・ローマ字', '電子辞典検索')
SHEETS = SHEET_ORDER
INPUT = [('基本','CInputCnvMain'),('入力補助','CInputDetail'),('コメント形式','CCommentSet'),
 ('警告','CWarningSet'),('特殊','CSpecialSet'),('変換補助','CConvDetail'),('日付','CDateSet'),
 ('表示','CNaviSet'),('入力支援','CJACSet'),('訂正学習',''),('文語','CBungo'),
 ('半角全角変換','CHZCnvSet'),('句読点変換','CKutotenSet'),('省入力・推測変換','CAbbrevSet'),
 ('確定履歴','CAbbrevHistSet'),('省入力データ','CAbbrevDataSet'),('和英自動モード変更','CJEMixedInputSet'),
 ('候補ウィンドウ','CCandidateSet'),('追加する候補','CAddCandidate'),('ヘルプ','CHelpConf')]
PROPERTY_SHEETS = {
 '入力・変換': {'shell':'CInputCnvDlg_MainGtkTable','tree':INPUT,'dialogs':[]},
 '辞書・学習': {'direct':'CDicGakuDlg_MainGtkTable','tree':[], 'dialogs':[
  ('詳細設定','CDicGakuDetailDlg'),('辞書セット名の変更','CDicGakuChgNameDlg'),('追加・削除','CAddDicFileDialog')]},
 '校正支援': {'shell':'CMeddlerDlg_MainGtkTable','tree':[
  ('校正支援','CMeddlerSet'),('誤りチェック','CMeddlerMissSet'),('表現の洗練','CMeddlerExpSet'),
  ('用語・用例','CMeddlerWordSet'),('環境依存文字','CMeddlerCharRestrictSet'),('印刷標準字体','CMeddlerPrintSet')],'dialogs':[]},
 'パレット': {'direct':'CPltDlg_MainGtkTable','tree':[],'dialogs':[]},
 'キー・ローマ字': {'direct':'CStyleDlg_MainGtkTable','tree':[],'dialogs':[
  ('キーカスタマイズ','CKeyMainDlg'),('キーの変更','CKeyChangeAllDlg'),('機能一覧','CKeyChgAllFuncDlg'),
  ('未使用のキーから選択','CAssignableDlg'),('キーボード入力から変更','CChgFromKeyDlg'),
  ('ローマ字カスタマイズ','CRmjMainDlg'),('ローマ字の追加','CRmjAddDlg'),('ローマ字特殊設定','CSpecialRuleDlg'),
  ('スタイルの追加','CStyleAddDlg'),('スタイルファイルの参照','CAddStyFileDialog'),('スタイル名の変更','CChgNameDlg'),
  ('スタイルの読み込み','CStyLoadDlg'),('スタイルのファイル出力','CStyleFileOutDlg'),('新規スタイル','CNewStyleDlg')]},
 '電子辞典検索': {'direct':'CDrmSearchDlg_MainGtkTable','tree':[],'dialogs':[('辞典の追加・削除','CEditDicSetDlg')]}}

def name_page(page):
    """Legacy compatibility: declared page name, otherwise diagnostic id."""
    pid = page['id'].removesuffix('_MainGtkTable')
    for sheet, spec in PROPERTY_SHEETS.items():
        if spec.get('direct','').removesuffix('_MainGtkTable') == pid:
            return sheet, sheet
        for label, prefix in spec['tree'] + spec['dialogs']:
            if prefix == pid:
                return sheet, label
    return 'サブダイアログ（診断）', page['id']

def leftovers(pages):
    used = {'CAtutDlg_MainGtkTable'}
    used.update(spec.get('direct') for spec in PROPERTY_SHEETS.values())
    used.update(spec.get('shell') for spec in PROPERTY_SHEETS.values())
    for spec in PROPERTY_SHEETS.values():
        used.update(prefix + '_MainGtkTable' for _, prefix in spec['tree'] + spec['dialogs'] if prefix)
    return [page for page in pages if page['id'] not in used]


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
