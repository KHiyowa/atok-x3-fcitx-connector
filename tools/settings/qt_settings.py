#!/usr/bin/env python3
"""Schema-driven Qt6 diagnostic client. No product libraries are imported."""
import argparse
import copy
import json
import pathlib
import sys
from PyQt6.QtCore import QThread, pyqtSignal
from PyQt6.QtWidgets import (QApplication, QComboBox, QFormLayout, QLabel,
                            QPushButton, QScrollArea, QVBoxLayout, QWidget)

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
from ipc_client import Client, CREATE, STOP, SETTINGS_READ, SETTINGS_APPLY, integers
from schema import validate_schema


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


class SettingsWindow(QWidget):
    def __init__(self, schema, backend):
        super().__init__()
        self.schema, self.backend = validate_schema(schema), backend
        self.original, self.draft, self.controls = None, {}, {}
        self.thread = None
        self.setWindowTitle('ATOK isolated settings — schema diagnostic')
        layout = QVBoxLayout(self)
        self.status = QLabel('Not loaded'); layout.addWidget(self.status)
        self.scroll = QScrollArea(); self.scroll.setWidgetResizable(True)
        layout.addWidget(self.scroll)
        self.read_button = QPushButton('Read / resynchronize')
        self.apply_button = QPushButton('Apply changes')
        self.cancel_button = QPushButton('Discard unsent edits')
        for button in (self.read_button, self.apply_button, self.cancel_button):
            layout.addWidget(button)
        self.read_button.clicked.connect(lambda: self.start(self.backend.read))
        self.apply_button.clicked.connect(self.apply)
        self.cancel_button.clicked.connect(self.discard)
        self.update_buttons()

    def update_buttons(self):
        busy = self.thread is not None
        self.read_button.setEnabled(not busy)
        self.apply_button.setEnabled(not busy and self.original is not None and bool(self.draft))
        self.cancel_button.setEnabled(not busy and bool(self.draft))
        if self.scroll.widget():
            self.scroll.widget().setEnabled(not busy)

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
        self.status.setText('Synchronized — revision ' + str(snapshot['revision']))
        self.update_buttons()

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
        if self.original is None:
            for control in self.controls.values():
                control.setEnabled(False)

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
    window.resize(780, 620); window.show(); window.start(backend.read)
    try:
        app.exec()
    finally:
        backend.close()


if __name__ == '__main__':
    main()
