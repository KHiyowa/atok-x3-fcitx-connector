#!/usr/bin/env python3
"""Schema-driven Qt6 diagnostic client. No product libraries are imported.

With ``pages`` in the schema the window reproduces the legacy layout tree:
a category tree on the left and per-page rebuilt widget trees on the right,
plus a diagnostic table of every extracted item. Only reviewed joins become
editable; everything else stays disabled read-only furniture.
"""
import argparse
import copy
import json
import pathlib
import sys
from PyQt6.QtCore import QThread, pyqtSignal
from PyQt6.QtGui import QColor
from PyQt6.QtWidgets import (QApplication, QCheckBox, QComboBox, QFormLayout,
                            QGridLayout, QGroupBox, QHBoxLayout, QLabel, QLineEdit,
                            QListWidget, QPlainTextEdit, QPushButton, QRadioButton,
                            QScrollArea, QSpinBox, QSplitter, QStackedWidget,
                            QTabWidget, QTableWidget, QTableWidgetItem, QTreeWidget,
                            QTreeWidgetItem, QVBoxLayout, QWidget)

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
from ipc_client import Client, CREATE, STOP, SETTINGS_READ, SETTINGS_APPLY, integers
from page_layout import SHEET_ORDER, PROPERTY_SHEETS, build, leftovers, name_page
from schema import validate_schema

# Reviewed joins only: (section, key) -> (page id, ordered control ids).
# docs/propertyaux-schema-analysis-2026-10-06.md sec.4 verified both
# directions (CheckRadioButton(base + val) and read-back) for this pair.
JOINS = {('入力・変換', '漢字入力モード'): ('CInputCnvMain_MainGtkTable', (0x627, 0x628))}
CONTROL_HINT = ('radio', 'option', 'spin', 'entry', 'list', 'checklist', 'tree', 'textview')


class WorkerBackend:
    def __init__(self, path):
        self.client = Client(path, secure=True)
        self.session = 1
        self.client.request(CREATE, 1)

    def read(self):
        self.client.request(SETTINGS_READ, self.session, integers(1))
        return copy.deepcopy(self.client.settings)

    def apply(self, revision, changes):
        fields = [revision, len(changes)]
        for index, value in changes:
            fields += [index, value & 0xffffffff]
        self.client.request(SETTINGS_APPLY, self.session, integers(*fields))
        return copy.deepcopy(self.client.settings)

    def close(self):
        # The client owns this dedicated worker, not a running Fcitx connection.
        try:
            self.client.request(STOP)
        finally:
            self.client.close()


class BrokerBackend(WorkerBackend):
    def __init__(self, path):
        self.path = path
        self.client = Client(path, secure=True)
        self.session = 0
        self.disconnected = False

    def read(self):
        # Reconnection only on an explicit Read, never automatic Apply replay.
        if self.disconnected:
            self.client = Client(self.path, secure=True)
            self.disconnected = False
        try:
            return super().read()
        except Exception:
            self.client.close(); self.disconnected = True
            raise

    def apply(self, revision, changes):
        if self.disconnected:
            raise ValueError('explicit read required after disconnect')
        try:
            return super().apply(revision, changes)
        except Exception:
            self.client.close(); self.disconnected = True
            raise

    def close(self):
        self.client.close() # Never STOP an addon-owned worker.


class MockBackend:
    def __init__(self, schema):
        items = [x for x in schema['items'] if x['codec'] == 2 and x['enum'] and
                 sum(y['section'] == x['section'] and y['key'] == x['key']
                     for y in schema['items']) == 1]
        self.snapshot = dict(revision=1, items=[
            dict(index=i, section=x['section'], key=x['key'],
                 value=x.get('mock_value', x['enum'][0]['label']), enum=x['enum'])
            for i, x in enumerate(items)])

    def read(self):
        self.snapshot['revision'] += 1
        return copy.deepcopy(self.snapshot)

    def apply(self, revision, changes):
        if revision != self.snapshot['revision']:
            raise ValueError('stale revision; read required')
        updated = copy.deepcopy(self.snapshot)
        for index, value in changes:
            item = next(x for x in updated['items'] if x['index'] == index)
            item['value'] = next(x['label'] for x in item['enum'] if x['value'] == value)
        updated['revision'] += 1
        self.snapshot = updated
        return copy.deepcopy(updated)

    def close(self):
        pass


class BackendThread(QThread):
    success = pyqtSignal(object)
    failure = pyqtSignal(str)

    def __init__(self, operation):
        super().__init__()
        self.operation = operation

    def run(self):
        try:
            self.success.emit(self.operation())
        except Exception as e:
            self.failure.emit(str(e))


class RadioEnumControl:
    """Combo-like facade over a reviewed radio group for window/test APIs."""

    def __init__(self, radios, values):
        self.radios, self.values = radios, values

    def currentIndex(self):
        return next((i for i, radio in enumerate(self.radios) if radio.isChecked()), -1)

    def itemText(self, index):
        return self.radios[index].text().replace('&', '')

    def findText(self, text):
        return next((i for i in range(len(self.radios)) if self.itemText(i) == text), -1)

    def setCurrentIndex(self, index):
        if 0 <= index < len(self.radios):
            self.radios[index].setChecked(True)

    def setEnabled(self, enabled):
        for radio in self.radios:
            radio.setEnabled(enabled)


class SettingsWindow(QWidget):
    def __init__(self, schema, backend):
        super().__init__()
        self.schema, self.backend = validate_schema(schema), backend
        self.original, self.draft, self.controls = None, {}, {}
        self.thread = None
        self.anomalies = []
        self.setWindowTitle('ATOK設定 — 隔離試験（Qt6）')
        layout = QVBoxLayout(self)
        self.status = QLabel('Not loaded'); layout.addWidget(self.status)
        self.scroll = None
        self.tabs = None
        if schema.get('pages'):
            self.tabs = QTabWidget(); layout.addWidget(self.tabs, 1)
            self.tree, self.stack, self.splitter = None, None, None
        else:
            self.tree, self.stack = None, None
            self.scroll = QScrollArea(); self.scroll.setWidgetResizable(True)
            layout.addWidget(self.scroll)
        keycard = QHBoxLayout(); keycard.addWidget(QLabel('ATOK プロパティ')); keycard.addStretch(1)
        self.keycard_ok = QPushButton('OK')
        self.keycard_cancel = QPushButton('キャンセル')
        self.keycard_help = QPushButton('ヘルプ(_H)')
        for button in (self.keycard_ok, self.keycard_cancel, self.keycard_help):
            button.setEnabled(False); button.setToolTip('未接続(再現デコレーション)'); keycard.addWidget(button)
        layout.addLayout(keycard)
        actions = QHBoxLayout()
        self.read_button = QPushButton('Read / resynchronize')
        self.apply_button = QPushButton('Apply changes')
        self.cancel_button = QPushButton('Discard unsent edits')
        for button in (self.read_button, self.apply_button, self.cancel_button):
            actions.addWidget(button)
        layout.addLayout(actions)
        self.read_button.clicked.connect(lambda: self.start(self.backend.read))
        self.apply_button.clicked.connect(self.apply)
        self.cancel_button.clicked.connect(self.discard)
        self.update_buttons()

    def update_buttons(self):
        busy = self.thread is not None
        # The reconstructed key-card row is decoration only; its buttons remain inert.
        for button in (self.keycard_ok, self.keycard_cancel, self.keycard_help):
            button.setEnabled(False)
        self.read_button.setEnabled(not busy)
        self.apply_button.setEnabled(not busy and self.original is not None and bool(self.draft))
        self.cancel_button.setEnabled(not busy and bool(self.draft))
        for area in (self.scroll, self.stack, self.tree, self.tabs):
            if area is not None:
                area.setEnabled(not busy)

    def select_page(self, current, previous):
        index = current.data(0, 0x0100) if current is not None else None
        if index is not None:
            self.stack.setCurrentIndex(index)

    def load(self, snapshot):
        by_key = {}
        for item in self.schema['items']:
            by_key.setdefault((item['section'], item['key']), []).append(item)
        backend_items = {}
        for item in snapshot['items']:
            identity = (item['section'], item['key'])
            candidates = by_key.get(identity, [])
            if (identity in backend_items or len(candidates) != 1 or candidates[0]['codec'] != 2 or
                    candidates[0]['enum'] != item['enum']):
                raise ValueError('backend policy/schema mismatch; write disabled')
            backend_items[identity] = item
        self.original = copy.deepcopy(snapshot)
        self.draft, self.controls = {}, {}
        self.anomalies = []
        if self.schema.get('pages'):
            self.build_pages(backend_items)
        else:
            content = QWidget(); form = QFormLayout(content)
            for item in self.schema['items']:
                identity = (item['section'], item['key'])
                live = backend_items.get(identity)
                label = item['section'] + ' / ' + item['key']
                if live:
                    control = QComboBox()
                    for choice in live['enum']:
                        control.addItem(choice['label'], choice['value'])
                    index = control.findText(live['value'])
                    if index < 0:
                        control.addItem('Unknown (preserved): ' + live['value'], None)
                        index = control.count() - 1
                    control.setCurrentIndex(index)
                    ordinal = live['index']
                    control.currentIndexChanged.connect(
                        lambda _, ordinal=ordinal, control=control: self.edit(ordinal, control))
                    self.controls[ordinal] = control
                    form.addRow(label, control)
                else:
                    form.addRow(label, QLabel('Read-only: codec / dependencies not verified'))
            previous = self.scroll.takeWidget()
            if previous:
                previous.deleteLater()
            self.scroll.setWidget(content)
        self.status.setText('Synchronized — revision %d / pages %d' % (
            snapshot['revision'], len(self.schema.get('pages', []))))
        self.update_buttons()

    def build_pages(self, backend_items):
        while self.tabs.count():
            widget = self.tabs.widget(0); self.tabs.removeTab(0); widget.deleteLater()
        pages = {p['id']: p for p in self.schema['pages']}
        for sheet in SHEET_ORDER:
            spec = PROPERTY_SHEETS[sheet]
            if spec.get('direct'):
                page = pages.get(spec['direct'])
                widget = self.render_page(page, backend_items) if page else QLabel('ページ未取得')
            else:
                splitter = QSplitter(); tree = QTreeWidget(); tree.setHeaderHidden(True)
                stack = QStackedWidget(); splitter.addWidget(tree); splitter.addWidget(stack)
                for title, prefix in spec['tree']:
                    pid = prefix + '_MainGtkTable' if prefix else None
                    node = QTreeWidgetItem([title])
                    content = self.render_page(pages[pid], backend_items) if pid in pages else QLabel('ページ未分離')
                    node.setData(0, 0x0100, stack.addWidget(content)); tree.addTopLevelItem(node)
                for title, prefix in spec['dialogs']:
                    node = QTreeWidgetItem([title + '（ダイアログ）']); node.setForeground(0, QColor('gray'))
                    pid = prefix + '_MainGtkTable'; content = self.render_page(pages[pid], backend_items) if pid in pages else QLabel('未取得')
                    node.setData(0, 0x0100, stack.addWidget(content)); tree.addTopLevelItem(node)
                tree.currentItemChanged.connect(lambda current, previous, s=stack: s.setCurrentIndex(current.data(0, 0x0100)) if current else None)
                if tree.topLevelItemCount(): tree.setCurrentItem(tree.topLevelItem(0))
                widget = splitter
            self.tabs.addTab(widget, sheet)
        diag = QWidget(); v = QVBoxLayout(diag); d_tree = QTreeWidget(); d_tree.setHeaderHidden(True); d_stack = QStackedWidget()
        v.addWidget(d_tree); v.addWidget(d_stack)
        for page in leftovers(self.schema['pages']):
            node = QTreeWidgetItem([page['id']]); node.setData(0, 0x0100, d_stack.addWidget(self.render_page(page, backend_items))); d_tree.addTopLevelItem(node)
        d_tree.currentItemChanged.connect(lambda current, previous: d_stack.setCurrentIndex(current.data(0, 0x0100)) if current else None)
        if d_tree.topLevelItemCount(): d_tree.setCurrentItem(d_tree.topLevelItem(0))
        self.tabs.addTab(diag, 'サブダイアログ（診断）')
        self.tabs.addTab(self.items_table(backend_items), '全項目（診断）')

    def render_page(self, page, backend_items):
        tree = build(page)
        self.anomalies.extend('%s: %s' % (page['id'], x) for x in tree['anomalies'])
        sheet, title = name_page(page)
        join = next(((identity, target) for identity, target in JOINS.items()
                     if target[0] == page['id'] and identity in backend_items), None)
        made = {}
        body = self.container(tree['root'], made)
        if join:
            self.bind_join(join, backend_items, made)
        box = QWidget(); vbox = QVBoxLayout(box)
        vbox.addWidget(QLabel('%s — %s' % (sheet, title)))
        note = QLabel('live: %s' % ' / '.join('0x%x' % x for x in join[1][1]) if join
                     else '表示のみ／制御の結合は未検証')
        note.setStyleSheet('color: gray'); vbox.addWidget(note)
        area = QScrollArea(); area.setWidgetResizable(True); area.setWidget(body)
        vbox.addWidget(area, 1)
        return box

    def container(self, node, made):
        kind = node['kind']
        if kind == 'note':
            tabs = QTabWidget(); made[id(node)] = tabs
            inner = [c for c in node['children'] if c['kind'] == 'page']
            for child in inner:
                tabs.addTab(self.container(child, made),
                           self.mnemonic_text(child['label']) if child['label']
                           else 'ページ%d' % child['row'])
            if not inner:
                holder = QLabel('ページ内容はこの table に含まれません（別 table 参照）')
                holder.setStyleSheet('color: gray')
                tabs.addTab(holder, 'ページ未結合')
            return tabs
        if kind == 'frame':
            panel = QGroupBox(self.mnemonic_text(node['label']) if node['label'] else '')
        else:
            panel = QWidget()
        made[id(node)] = panel
        if kind == 'table':
            panel.setLayout(QGridLayout())
        else:
            panel.setLayout(QVBoxLayout())
        panel.layout().setContentsMargins(2, 2, 2, 2)
        self.fill_children(node, panel.layout(), made)
        return panel

    def next_significant(self, children, index):
        while index < len(children) and children[index]['kind'] == 'space':
            index += 1
        return index

    def fill_children(self, node, layout, made):
        children = node['children']
        i = 0
        while i < len(children):
            child = children[i]
            if child['kind'] == 'radio':
                row = QHBoxLayout(); row.addWidget(self.leaf(child, made)); i += 1
                j = self.next_significant(children, i)
                while j < len(children) and children[j]['kind'] == 'radio':
                    row.addWidget(self.leaf(children[j], made))
                    i = j + 1
                    j = self.next_significant(children, i)
                i = j
                row.addStretch(1)
                self.place(layout, row)
                continue
            widget = self.leaf(child, made)
            if widget is None:
                i += 1
                continue
            j = self.next_significant(children, i + 1)
            nxt = children[j] if j < len(children) else None
            if child['kind'] == 'label' and nxt is not None and nxt['kind'] in CONTROL_HINT:
                row = QHBoxLayout(); row.addWidget(widget)
                partner = self.leaf(nxt, made)
                if partner is not None:
                    row.addWidget(partner, 1)
                self.place(layout, row)
                i = j + 1
                continue
            self.place(layout, widget)
            i += 1

    def place(self, layout, item):
        if isinstance(layout, QGridLayout):
            if isinstance(item, QWidget):
                layout.addWidget(item, layout.rowCount(), 0, 1, 2)
            else:
                layout.addLayout(item, layout.rowCount(), 0, 1, 2)
        elif isinstance(item, QWidget):
            layout.addWidget(item)
        else:
            layout.addLayout(item)

    def mnemonic_text(self, text):
        if len(text) >= 4 and text.endswith(')') and text[-4] == '(':
            return text[:-4] + '&' + text[-2]
        return text

    def leaf(self, node, made):
        kind = node['kind']
        if kind == 'space':
            spacer = QWidget(); spacer.setFixedHeight(4); return spacer
        if kind == 'unknown':
            label = QLabel('［未復元クラス row %s］' % node['row'])
            label.setStyleSheet('color: gray'); return label
        if kind in ('window', 'box', 'table', 'scroll', 'event', 'page', 'frame'):
            return self.container(node, made)
        if kind == 'note':
            return self.container(node, made)
        if kind == 'label':
            widget = QLabel(self.mnemonic_text(node['label'])); made[id(node)] = widget; return widget
        if kind == 'radio':
            widget = QRadioButton(self.mnemonic_text(node['label'])); widget.setEnabled(False)
            made[id(node)] = widget
            if node['control_id']:
                made.setdefault('controls', {})[node['control_id']] = widget
            return widget
        if kind == 'check':
            widget = QCheckBox(self.mnemonic_text(node['label'])); widget.setEnabled(False)
            made[id(node)] = widget; return widget
        if kind == 'option':
            widget = QComboBox(); widget.addItem('（値未取得）'); widget.setEnabled(False)
            widget.setToolTip('control id 0x%x' % node['control_id'])
            made[id(node)] = widget
            if node['control_id']:
                made.setdefault('controls', {})[node['control_id']] = widget
            return widget
        if kind == 'spin':
            widget = QSpinBox(); widget.setEnabled(False); made[id(node)] = widget; return widget
        if kind == 'entry':
            widget = QLineEdit(); widget.setEnabled(False); made[id(node)] = widget; return widget
        if kind == 'button':
            widget = QPushButton(self.mnemonic_text(node['label'])); widget.setEnabled(False)
            if node['control_id'] == 0x43f:
                widget.setToolTip('未接続：初期値に戻すは現工程では提供しない')
            made[id(node)] = widget; return widget
        if kind in ('list', 'checklist'):
            widget = QListWidget(); widget.setEnabled(False); made[id(node)] = widget; return widget
        if kind == 'tree':
            widget = QTreeWidget(); widget.setHeaderHidden(True); widget.setEnabled(False)
            made[id(node)] = widget; return widget
        if kind == 'textview':
            widget = QPlainTextEdit(); widget.setReadOnly(True); made[id(node)] = widget; return widget
        return None

    def bind_join(self, join, backend_items, made):
        identity, (page_id, control_ids) = join
        live = backend_items[identity]
        widgets = made.get('controls', {})
        radios = [widgets.get(cid) for cid in control_ids]
        if any(x is None for x in radios) or len(live['enum']) != len(control_ids):
            return
        original = next(x for x in self.original['items'] if x['index'] == live['index'])
        index = next((i for i, c in enumerate(live['enum']) if c['label'] == original['value']), -1)
        ordinal = live['index']
        for i, radio in enumerate(radios):
            radio.setEnabled(index >= 0)
            radio.setChecked(i == index)
        control = RadioEnumControl(radios, [c['value'] for c in live['enum']])
        self.controls[ordinal] = control
        if index < 0:
            self.status.setText('Unknown backend value preserved; editing disabled: ' + original['value'])
            return
        for radio in radios:
            radio.toggled.connect(lambda on, ordinal=ordinal: self.edit_radio(ordinal) if on else None)

    def edit_radio(self, ordinal):
        control = self.controls[ordinal]
        index = control.currentIndex()
        original = next(x for x in self.original['items'] if x['index'] == ordinal)
        original_index = next((i for i, c in enumerate(original['enum'])
                               if c['label'] == original['value']), -1)
        if index < 0 or index == original_index:
            self.draft.pop(ordinal, None)
        else:
            self.draft[ordinal] = control.values[index]
        self.status.setText('Unsaved edits' if self.draft else 'No unsaved edits')
        self.update_buttons()

    def items_table(self, backend_items):
        table = QTableWidget(0, 6)
        table.setHorizontalHeaderLabels(['section', 'key', 'codec', 'enum', '書込み', '現在値'])
        rows = [[x['section'], x['key'], str(x['codec']),
                 ' / '.join('%s=%s' % (c['value'], c['label']) for c in x['enum']),
                 'allowlist' if (x['section'], x['key']) in backend_items else '読取専用（未検証）',
                 ''] for x in self.schema['items']]
        for item in backend_items.values():
            for row in rows:
                if row[0] == item['section'] and row[1] == item['key']:
                    row[5] = item['value']
        table.setRowCount(len(rows))
        for r, row in enumerate(rows):
            for c, value in enumerate(row):
                table.setItem(r, c, QTableWidgetItem(value))
        table.resizeColumnsToContents()
        return table

    def edit(self, ordinal, control):
        value = control.currentData()
        original = next(x for x in self.original['items'] if x['index'] == ordinal)
        if value is None or control.currentText() == original['value']:
            self.draft.pop(ordinal, None)
        else:
            self.draft[ordinal] = value
        self.status.setText('Unsaved edits' if self.draft else 'No unsaved edits')
        self.update_buttons()

    def discard(self):
        if self.original:
            self.load(self.original)

    def start(self, operation):
        if self.thread:
            return
        self.status.setText('Working…')
        self.thread = BackendThread(operation)
        self.thread.success.connect(self.completed)
        self.thread.failure.connect(self.failed)
        self.thread.finished.connect(self.thread_finished)
        self.update_buttons()
        self.thread.start()

    def completed(self, snapshot):
        try:
            self.load(snapshot)
        except Exception as e:
            self.failed(str(e))

    def failed(self, reason):
        self.original = None
        for control in self.controls.values():
            control.setEnabled(False)
        self.status.setText('State unknown / read required: ' + reason)

    def thread_finished(self):
        old = self.thread; self.thread = None
        old.deleteLater()
        self.update_buttons()

    def apply(self):
        if self.original and self.draft:
            revision, changes = self.original['revision'], list(self.draft.items())
            self.start(lambda: self.backend.apply(revision, changes))

    def closeEvent(self, event):
        if self.thread:
            event.ignore() # No thread termination during a possibly partial save.
        else:
            event.accept()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('schema', type=pathlib.Path)
    group = p.add_mutually_exclusive_group(required=True)
    group.add_argument('--mock', action='store_true')
    group.add_argument('--socket', help='dedicated fresh-store worker socket; NOT an addon-owned socket')
    group.add_argument('--manager-socket', help='addon private management socket')
    args = p.parse_args()
    schema = validate_schema(json.loads(args.schema.read_text()))
    app = QApplication(sys.argv[:1])
    backend = (MockBackend(schema) if args.mock else BrokerBackend(args.manager_socket)
               if args.manager_socket else WorkerBackend(args.socket))
    window = SettingsWindow(schema, backend)
    window.resize(900, 640); window.show(); window.start(backend.read)
    try:
        app.exec()
    finally:
        backend.close()


if __name__ == '__main__':
    main()
