// Run the real KWin script in a private mock workspace; never attach to KWin.
'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const path = require('node:path');
const source = fs.readFileSync(path.join(__dirname, '../../tools/probe/kwin_candidate_geometry.js'), 'utf8');
function signal() {
    const slots = new Set();
    return { connect(fn) { slots.add(fn); }, disconnect(fn) { slots.delete(fn); },
        emit(...args) { [...slots].forEach(fn => fn(...args)); }, count() { return slots.size; } };
}
function window(inputMethod, rect = {x:100, y:200, width:160, height:240}) {
    const w = {inputMethod, frameGeometry:rect, hidden:false, minimized:false,
        deleted:false, readyForPainting:true, frameGeometryChanged:signal(),
        hiddenChanged:signal(), minimizedChanged:signal(), shown:signal(),
        closed:signal()};
    for (const key of ['caption','resourceClass','resourceName','pid','internalId']) {
        Object.defineProperty(w,key,{get() { throw Error('private property read'); }});
    }
    return w;
}
function run(initial) {
    const lines = [], timers = [];
    const workspace = {windowList() { return initial; }, windowAdded:signal(), windowRemoved:signal()};
    const context = {workspace, console:{warn(line) { lines.push(String(line)); }, log(line) { lines.push(String(line)); }},
        print(line) { lines.push(String(line)); }, QTimer:function() {
            this.timeout=signal(); this.start=function() {}; this.stop=function() {};
            timers.push(this);
        }};
    vm.runInNewContext(source,context,{timeout:2000});
    return {lines, workspace, timers};
}
const normal = window(false), candidate = window(true);
const r = run([normal,candidate]);
assert(r.lines.some(l => l.includes('ATOK kwin-probe') && l.includes('startup')), 'startup marker');
assert(r.lines.some(l => l.includes('100') && l.includes('200') && l.includes('160') && l.includes('240')), 'initial candidate geometry');
assert.equal(normal.frameGeometryChanged.count(),0,'do not subscribe to unrelated windows');
const initialCount = r.lines.length;
candidate.frameGeometryChanged.emit();
assert.equal(r.lines.length,initialCount,'identical geometry must be deduplicated');
candidate.frameGeometry={x:-900,y:30,width:180.5,height:200};
candidate.frameGeometryChanged.emit();
assert(r.lines.slice(initialCount).some(l => l.includes('-900') && l.includes('180.5')), 'negative origins and logical fractional sizes');
const next = window(true,{x:700,y:800,width:190,height:250});
r.workspace.windowAdded.emit(next);
assert(r.lines.some(l => l.includes('700') && l.includes('800')), 'new window geometry');
const beforeRemove=r.lines.length;
r.workspace.windowRemoved.emit(candidate);
assert(r.lines.slice(beforeRemove).some(l => /removed|remove/.test(l)), 'window removal recorded');
assert.equal(candidate.frameGeometryChanged.count(),0,'removed windows must be disconnected');
candidate.frameGeometryChanged.emit();
assert(!r.lines.some(l => /undefined|NaN|Infinity|private property|SECRET/.test(l)), 'bounded metadata only');
assert(r.timers.length>0,'auto-expiry timer required');
r.timers.forEach(t=>t.timeout.emit());
const stopped=r.lines.length;
next.frameGeometryChanged.emit();
r.workspace.windowAdded.emit(window(true));
assert.equal(r.lines.length,stopped,'no callbacks after timeout');
assert.equal(r.workspace.windowAdded.count(),0,'workspace listener removed on expiry');
assert.equal(next.frameGeometryChanged.count(),0,'window listener removed on expiry');
const empty=run([]);
assert(empty.lines.some(l=>l.includes('startup')),'zero matches is a valid observation');
const invalid=window(true,{x:NaN,y:0,width:Infinity,height:10});
const invalidRun=run([invalid]);
assert(!invalidRun.lines.some(l=>/NaN|Infinity/.test(l)),'invalid geometry values must never be serialized');
const busy=window(true), bounded=run([busy]);
for(let i=0;i<700;i++) {
    busy.frameGeometry={x:i,y:1,width:100,height:200};
    busy.frameGeometryChanged.emit();
}
assert(bounded.lines.length<=520,'geometry logging must be bounded');
assert.equal(busy.frameGeometryChanged.count(),0,'event limit must disconnect observation');
console.log('PASS read-only KWin probe lifecycle, geometry, deduplication, privacy and auto-expiry');
