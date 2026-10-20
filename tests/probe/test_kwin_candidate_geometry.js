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
function run(initial, clock) {
    const lines = [], timers = [];
    const workspace = {windowList() { return initial; }, windowAdded:signal(), windowRemoved:signal()};
    const context = {workspace, console:{warn(line) { lines.push(String(line)); }, log(line) { lines.push(String(line)); }},
        print(line) { lines.push(String(line)); }, QTimer:function() {
            this.timeout=signal(); this.start=function() {}; this.stop=function() {};
            timers.push(this);
        }};
    if (clock) context.Date = {now: clock};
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

// Schema 2 correlates multiple input-method windows without exposing KWin ids.
function events(result) {
    return result.lines.map(line => {
        assert(line.startsWith('ATOK kwin-probe '));
        return JSON.parse(line.slice('ATOK kwin-probe '.length));
    });
}
let now = 10000;
const first = window(true), second = window(true);
const correlated = run([first, second], () => now);
assert.equal(events(correlated)[0].schema, 2, 'new correlation schema advertised');
const initialGeometry = events(correlated).filter(e => e.event === 'geometry');
assert.equal(initialGeometry.length, 2);
const firstId = initialGeometry[0].windowId, secondId = initialGeometry[1].windowId;
assert(Number.isSafeInteger(firstId) && firstId > 0, 'probe-local positive window id');
assert(Number.isSafeInteger(secondId) && secondId > firstId, 'distinct increasing window ids');
const offset = correlated.lines.length;
correlated.workspace.windowAdded.emit(first);
assert.equal(correlated.lines.length, offset, 'duplicate add does not allocate another identity');
for (const [time, x] of [[10005, 820], [10006, 846], [10007, 820]]) {
    now = time;
    first.frameGeometry = {x, y:449, width:79, height:274};
    first.frameGeometryChanged.emit();
}
const jitter = events(correlated).slice(offset);
assert.deepEqual(jitter.map(e => e.x), [820,846,820], 'do not debounce or smooth real geometry jitter');
assert(jitter.every(e => e.windowId === firstId), 'same window keeps id across geometry updates');
assert.deepEqual(jitter.map(e => e.elapsedMs), [5,6,7], 'timing preserves successive updates');
second.hidden = true;
second.hiddenChanged.emit();
assert.equal(events(correlated).at(-1).windowId, secondId, 'state identifies its window');
correlated.workspace.windowRemoved.emit(first);
assert.equal(events(correlated).at(-1).windowId, firstId, 'removal identifies its window');
const third = window(true);
correlated.workspace.windowAdded.emit(third);
const thirdId = events(correlated).find(e => e.event === 'window-added').windowId;
assert(thirdId > secondId, 'removed ids must not be reused');
const laterOffset = correlated.lines.length;
third.frameGeometry = {x:NaN,y:0,width:1,height:1};
third.frameGeometryChanged.emit();
assert.equal(events(correlated).at(-1).event, 'geometry-invalid');
assert.equal(events(correlated).at(-1).windowId, thirdId, 'invalid geometry identifies its window');
now = 9990; // Wall-clock adjustments must not produce negative/decreasing elapsedMs.
correlated.timers.forEach(t => t.timeout.emit());
const correlatedEvents = events(correlated);
assert(correlatedEvents.length > laterOffset);
for (let i=0; i<correlatedEvents.length; i++) {
    const e = correlatedEvents[i];
    assert(Number.isSafeInteger(e.elapsedMs) && e.elapsedMs >= 0, 'finite elapsed time on every event including stop');
    if (i) assert(e.elapsedMs >= correlatedEvents[i-1].elapsedMs, 'nondecreasing elapsed time');
    if (['geometry','geometry-invalid','state','window-added','window-removed'].includes(e.event)) {
        assert(Number.isSafeInteger(e.windowId) && e.windowId > 0);
    }
}
assert.equal(correlatedEvents.at(-1).event, 'stopped');
assert(!('windowId' in correlatedEvents[0]), 'startup has no synthetic window identity');
const restarted = events(run([window(true)]));
assert.equal(restarted.find(e => e.event === 'geometry').windowId, firstId, 'identity resets per probe run');
for (const result of [r, empty, invalidRun, bounded]) {
    const parsed = events(result);
    parsed.forEach((e, i) => {
        assert(Number.isSafeInteger(e.elapsedMs) && e.elapsedMs >= 0, 'elapsed time on empty/invalid/event-limit paths');
        if (i) assert(e.elapsedMs >= parsed[i-1].elapsedMs);
        if (['geometry','geometry-invalid','state','window-added','window-removed'].includes(e.event)) {
            assert(Number.isSafeInteger(e.windowId) && e.windowId > 0, 'identity on every window event');
        }
    });
}
let brokenClock = 2000;
const clockWindow = window(true);
const clockResult = run([clockWindow], () => {
    if (brokenClock === null) throw Error('private clock failure');
    return brokenClock;
});
for (const [index, value] of [NaN, Infinity, null, 2003, 1999].entries()) {
    brokenClock = value;
    clockWindow.frameGeometry = {x:index, y:0, width:1, height:1};
    clockWindow.frameGeometryChanged.emit();
}
const clockEvents = events(clockResult);
clockEvents.forEach((e, i) => {
    assert(Number.isSafeInteger(e.elapsedMs) && e.elapsedMs >= 0, 'bad clock cannot leak invalid timestamps');
    if (i) assert(e.elapsedMs >= clockEvents[i-1].elapsedMs);
});
assert(!clockResult.lines.some(l => /private clock failure|NaN|Infinity/.test(l)), 'clock errors stay private');
console.log('PASS read-only KWin probe lifecycle, geometry, deduplication, privacy, auto-expiry, window correlation and timing');
