'use strict';
const fs = require('fs');
const vm = require('vm');
const path = require('path');
const assert = require('assert');
const root = path.resolve(__dirname, '../..');

function fixture(ready) {
    const client = {resourceName: 'atok-panel-probe', hidden: false,
        frameGeometry: {x: 100, y: 100, width: 640, height: 400},
        bufferGeometry: {x: 100, y: 100, width: 640, height: 400}};
    const panel = {inputMethod: true, hidden: false, minimized: false,
        frameGeometry: {x: 130, y: 158, width: 160, height: 40}};
    if (ready !== undefined) panel.readyForPainting = ready;
    const lines = [];
    const context = {workspace: {windowList: () => [client, panel], activeWindow: client},
        console: {warn: line => lines.push(line)},
        QTimer: function () {
            this.timeout = {connect: () => {}};
            this.start = () => {};
            this.stop = () => {};
        }};
    // No Qt.rect or readyForPainting property: match the public KWin JS API.
    vm.createContext(context);
    return {client, panel, lines, context};
}

for (const ready of [undefined, true, false]) {
    const f = fixture(ready);
    vm.runInContext(fs.readFileSync(path.join(root, 'tools/probe/kwin_panel_observer.js'), 'utf8'), f.context);
    const line = f.lines.find(value => value.startsWith('ATOK_PANEL '));
    assert(line, 'must emit an actual sample rather than silently swallowing API errors');
    const sample = JSON.parse(line.slice('ATOK_PANEL '.length));
    assert.strictEqual(sample.panel_count, ready === false ? 0 : 1,
        'unknown readiness is not false; known false must remain excluded');
}
{
    const f = fixture(undefined);
    vm.runInContext(fs.readFileSync(path.join(root, 'tools/probe/kwin_panel_move_once.js'), 'utf8'), f.context);
    assert.strictEqual(f.client.frameGeometry.x, 300);
    assert.strictEqual(f.client.frameGeometry.y, 250);
}
console.log('PASS isolated observer public-property semantics');
