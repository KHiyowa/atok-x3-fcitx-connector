// No compositor or session bus: run the real temporary source in a bounded VM.
'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const path = require('node:path');
const source = fs.readFileSync(path.join(__dirname, '../../tools/probe/kwin_detail_placement.js'), 'utf8');
function signal() {
    const handlers = new Set();
    return {connect(fn) { handlers.add(fn); }, disconnect(fn) { handlers.delete(fn); },
        emit(...args) { [...handlers].forEach(fn => fn(...args)); }, count() { return handlers.size; }};
}
let privateReads = 0;
function window(inputMethod, x = 100) {
    const w = {inputMethod, hidden:false, minimized:false, deleted:false, readyForPainting:true,
        frameGeometry:{x, y:200, width:80, height:270}, frameGeometryChanged:signal(),
        hiddenChanged:signal(), minimizedChanged:signal(), readyForPaintingChanged:signal(), closed:signal()};
    for (const key of ['caption','resourceClass','resourceName','pid','internalId']) {
        Object.defineProperty(w,key,{get() { privateReads++; throw Error('SECRET'); }});
    }
    if (!inputMethod) Object.defineProperty(w,'frameGeometry',{get() { privateReads++; throw Error('SECRET'); }});
    return w;
}
function run(initial, clock) {
    let now = 10000;
    const timers = [], calls = [], logs = [];
    const workspace = {windowList() { return initial; }, windowAdded:signal(), windowRemoved:signal()};
    function Timer() {
        this.interval=0; this.singleShot=false; this.active=false; this.next=0; this.timeout=signal();
        this.start=(ms) => {
            if (ms !== undefined) this.interval=ms;
            assert(this.interval>0 && Number.isFinite(this.interval));
            this.active=true; this.next=now+this.interval;
        };
        this.stop=() => { this.active=false; };
        timers.push(this);
    }
    const context = {workspace, QTimer:Timer, Date:{now:() => clock ? clock(now) : now},
        console:{warn(line) { logs.push(String(line)); }, log(line) { logs.push(String(line)); }},
        callDBus(...args) {
            assert.equal(args.length,5, 'bounded fire-and-forget geometry method, no per-call watchers');
            assert.deepEqual(args.slice(0,4), ['org.atokx3.DetailPlacement','/Placement',
                'org.atokx3.DetailPlacement','UpdateGeometry']);
            assert.equal(typeof args[4], 'string');
            assert(Buffer.byteLength(args[4])<=1024);
            const payload=JSON.parse(args[4]);
            assert.equal(payload.version,1);
            assert.equal(typeof payload.active,'boolean');
            const allowed=payload.active ? ['version','active','windowId','x','y','width','height'] : ['version','active'];
            assert.deepEqual(Object.keys(payload).sort(),allowed.sort());
            if (payload.active) {
                assert(Number.isSafeInteger(payload.windowId) && payload.windowId>0);
                for (const name of ['x','y','width','height']) assert(Number.isFinite(payload[name]));
                assert(payload.width>0 && payload.height>0);
            }
            calls.push({time:now,payload});
        }};
    vm.runInNewContext(source,context,{timeout:2000});
    function advance(ms) {
        const target=now+ms;
        let work=0;
        for (;;) {
            const due=timers.filter(t=>t.active && t.next<=target).sort((a,b)=>a.next-b.next)[0];
            if (!due) break;
            assert(++work<10000,'bounded timer work');
            now=due.next;
            if (due.singleShot) due.active=false;
            else due.next=now+due.interval;
            due.timeout.emit();
        }
        now=target;
    }
    return {calls,logs,timers,workspace,advance,last:()=>calls.at(-1)?.payload};
}
const normal=window(false), candidate=window(true);
const r=run([normal,candidate]);
r.advance(100);
assert(r.last()?.active, 'exactly one known-visible input-method window');
assert.equal(r.last().x,100);
assert.equal(normal.frameGeometryChanged.count(),0);
const firstId=r.last().windowId;
const before=r.calls.length;
r.advance(1200);
assert(r.calls.length-before>=2,'heartbeat refreshes unchanged geometry within the lease');
for(let i=1;i<r.calls.length;i++) assert(r.calls[i].time-r.calls[i-1].time<=500,'heartbeat gap');
const burst=r.calls.length;
for(let i=0;i<100;i++) {
    candidate.frameGeometry={x:200+i,y:200,width:80,height:270};
    candidate.frameGeometryChanged.emit();
}
r.advance(100);
assert(r.calls.length-burst<=2,'geometry bursts are coalesced, not forwarded unbounded');
assert.equal(r.last().x,299);
assert.equal(r.last().windowId,firstId);
const other=window(true,600);
r.workspace.windowAdded.emit(other);
r.advance(100);
assert.equal(r.last().active,false,'multiple visible input methods are ambiguous');
other.hidden=true;
other.hiddenChanged.emit();
r.advance(100);
assert.equal(r.last().active,true,'a proven-hidden window does not cause ambiguity');
other.hidden=undefined;
other.hiddenChanged.emit();
r.advance(100);
assert.equal(r.last().active,false,'unknown visibility must not be ignored');
r.workspace.windowRemoved.emit(other);
r.advance(100);
assert(r.last().active);
candidate.frameGeometry={x:200,y:200,width:0,height:0};
candidate.frameGeometryChanged.emit();
r.advance(100);
assert.equal(r.last().active,false,'zero geometry cannot place a viewer');
candidate.frameGeometry={x:300,y:200,width:80,height:270};
candidate.frameGeometryChanged.emit();
r.advance(100);
assert.equal(r.last().active,true);
r.workspace.windowRemoved.emit(candidate);
r.advance(100);
assert.equal(r.last().active,false);
assert.equal(candidate.frameGeometryChanged.count(),0);
r.workspace.windowAdded.emit(candidate);
r.advance(100);
assert(r.last().windowId>firstId,'new tracking lifecycle gets a new local id');
r.advance(120000);
assert.equal(r.last().active,false,'trial expiry invalidates placement');
assert(r.timers.every(t=>!t.active));
assert.equal(r.workspace.windowAdded.count(),0);
assert.equal(r.workspace.windowRemoved.count(),0);
assert.equal(candidate.frameGeometryChanged.count(),0);
const ended=r.calls.length;
r.advance(1000);
r.workspace.windowAdded.emit(window(true));
assert.equal(r.calls.length,ended,'no transport after stopping');
assert(r.calls.length<=1300,'whole trial has a bounded number of calls');
const over=run(Array.from({length:33},()=>window(true)));
over.advance(100);
assert.equal(over.last()?.active,false,'tracking overflow is inactive');
assert(over.timers.every(t=>!t.active));
const frozen=run([window(true)],()=>2000000000);
frozen.advance(120100);
assert(frozen.timers.every(t=>!t.active),'120-second stop must not depend on wall-clock progress');
assert.equal(frozen.last()?.active,false);
let skew=0;
const rollback=run([window(true)],n=>2000000000+n+skew);
rollback.advance(100);
skew=-3600000;
rollback.advance(120100);
assert(rollback.timers.every(t=>!t.active),'wall-clock rollback must not extend observation indefinitely');
assert.equal(rollback.last()?.active,false);
// A version-dependent/deleted QRect wrapper may throw while reading a field.
const broken=window(true);
Object.defineProperty(broken.frameGeometry,'x',{get() { throw Error('SECRET'); }});
const brokenRun=run([broken]);
brokenRun.advance(100);
assert.equal(brokenRun.last()?.active,false,'throwing public geometry fields fail closed');
assert(!brokenRun.logs.some(l=>l.includes('SECRET')));
assert.equal(privateReads,0,'never inspect private identity or unrelated geometry');
assert(!r.logs.some(l=>l.includes('SECRET')));
console.log('PASS temporary KWin placement source: privacy, ambiguity, heartbeat, coalescing and expiry');
