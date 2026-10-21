// Read-only KWin 6.5/6.6 geometry script, used by the managed viewer and manual probe.
//
// It observes only public inputMethod windows and sends a bounded geometry
// snapshot to the private detail viewer endpoint. It never moves, focuses,
// hides, shows or configures a window, and never reads titles, classes,
// resources, process identity, candidate text, or other applications' lists.
// Every instance expires after two minutes; the viewer renews managed instances.
'use strict';

var DEST = 'org.atokx3.DetailPlacement';
var PATH = '/Placement';
var IFACE = 'org.atokx3.DetailPlacement';
var METHOD = 'UpdateGeometry';
var TICK_MS = 100;
var HEARTBEAT_MS = 400;
var TIMEOUT_MS = 120000;
var MAX_WINDOWS = 32;
var MAX_ABS = 10000000;
var MAX_SENDS = 1200;
// Additional independent safety bounds. The single-shot deadline below is the
// authoritative 120-second stop; these only cap work if timers misbehave.
var MAX_TICKS = 1200;

var ws = null;
var wsConnections = [];
var records = [];
var timer = null;
var deadlineTimer = null;
var stopped = false;
var ticks = 0;
var nextWindowId = 1;
var lastPayload = null;
var lastSentAt = -1;
var sendCount = 0;
var dirty = true;

// Read one public property without letting a deleted QObject wrapper, a
// version-dependent field, or a throwing getter escape a timer/signal
// callback. Private identity properties are never requested by this script.
function propertyValue(object, name) {
    try {
        if (!object) return {ok: false, value: undefined};
        return {ok: true, value: object[name]};
    } catch (e) {
        return {ok: false, value: undefined};
    }
}

function nowMs() {
    try {
        if (typeof Date !== 'undefined' && Date && typeof Date.now === 'function') {
            var value = Date.now();
            if (typeof value === 'number' && isFinite(value)) return value;
        }
    } catch (e) {
    }
    return null;
}

function warn(line) {
    try {
        if (typeof console !== 'undefined' && console && typeof console.warn === 'function') {
            console.warn('ATOK kwin-placement ' + line);
        }
    } catch (e) {
    }
}

function inactivePayload() {
    return JSON.stringify({version: 1, active: false});
}

function sendRaw(payload, force) {
    if (!force && sendCount >= MAX_SENDS) return false;
    // Reserve exactly one extra slot for the final inactive snapshot.
    if (sendCount >= MAX_SENDS + 1) return false;
    try {
        callDBus(DEST, PATH, IFACE, METHOD, String(payload));
    } catch (e) {
        return false;
    }
    sendCount += 1;
    return true;
}

function disconnectRecord(rec) {
    if (!rec) return;
    for (var i = 0; i < rec.connections.length; i++) {
        try {
            rec.connections[i].signal.disconnect(rec.connections[i].handler);
        } catch (e) {
        }
    }
    rec.connections = [];
    rec.window = null;
}

function disconnectAll() {
    for (var i = 0; i < wsConnections.length; i++) {
        try {
            wsConnections[i].signal.disconnect(wsConnections[i].handler);
        } catch (e) {
        }
    }
    wsConnections = [];
    for (var j = 0; j < records.length; j++) disconnectRecord(records[j]);
    records = [];
}

function stop(reason) {
    if (stopped) return;
    stopped = true;
    // Stop every timer even if one wrapper already became unusable. The
    // independent deadline timer must not survive a failed sample timer.
    try {
        if (timer) timer.stop();
    } catch (e) {
    }
    timer = null;
    try {
        if (deadlineTimer) deadlineTimer.stop();
    } catch (e) {
    }
    deadlineTimer = null;
    disconnectAll();
    sendRaw(inactivePayload(), true);
    warn('stop reason=' + reason);
}

function failStop(reason) {
    warn('fail-closed reason=' + reason);
    stop(reason);
}

function readBool(w, name) {
    var found = propertyValue(w, name);
    if (found.ok && typeof found.value === 'boolean') return {known: true, value: found.value};
    return {known: false, value: false};
}

function isInputMethod(w) {
    var found = propertyValue(w, 'inputMethod');
    return found.ok && found.value === true;
}

function readGeometry(w) {
    var holder = propertyValue(w, 'frameGeometry');
    if (!holder.ok) return null;
    var g = holder.value;
    if (!g || typeof g !== 'object') return null;
    // Every field is read inside the same safe accessor: a deleted wrapper or
    // a version-dependent QRect can throw from any getter, not only the first.
    var px = propertyValue(g, 'x');
    var py = propertyValue(g, 'y');
    var pw = propertyValue(g, 'width');
    var ph = propertyValue(g, 'height');
    if (!px.ok || !py.ok || !pw.ok || !ph.ok) return null;
    var x = px.value, y = py.value, width = pw.value, height = ph.value;
    if (typeof x !== 'number' || typeof y !== 'number' ||
        typeof width !== 'number' || typeof height !== 'number') return null;
    if (!isFinite(x) || !isFinite(y) || !isFinite(width) || !isFinite(height)) return null;
    if (Math.abs(x) > MAX_ABS || Math.abs(y) > MAX_ABS ||
        width <= 0 || height <= 0 || width > MAX_ABS || height > MAX_ABS) return null;
    return {x: x, y: y, width: width, height: height};
}

// Resolve a public signal by name and connect it without letting an absent
// signal or a throwing property escape. Returns false when the signal cannot
// be used; callers decide whether that is fatal.
function connectNamedSignal(rec, owner, name, handler) {
    var found = propertyValue(owner, name);
    if (!found.ok || !found.value) return false;
    var connect = propertyValue(found.value, 'connect');
    if (!connect.ok || typeof connect.value !== 'function') return false;
    try {
        found.value.connect(handler);
    } catch (e) {
        return false;
    }
    rec.connections.push({signal: found.value, handler: handler});
    return true;
}

function connectWorkspaceSignal(signal, handler) {
    if (!signal) return false;
    var connect = propertyValue(signal, 'connect');
    if (!connect.ok || typeof connect.value !== 'function') return false;
    try {
        signal.connect(handler);
        return true;
    } catch (e) {
        return false;
    }
}

function addWindow(w) {
    if (stopped || !w) return true;
    for (var i = 0; i < records.length; i++) {
        if (records[i].window === w) return true;
    }
    if (!isInputMethod(w)) return true;
    if (records.length >= MAX_WINDOWS) {
        failStop('window-limit');
        return false;
    }
    var rec = {window: w, windowId: nextWindowId, connections: []};
    nextWindowId += 1;
    records.push(rec);
    var markDirty = function () { dirty = true; };
    // A missing or throwing invalidation signal would leave stale geometry
    // tracked until the trial deadline, so fail closed instead of continuing
    // with a partially connected record.
    var signals = ['frameGeometryChanged', 'hiddenChanged', 'minimizedChanged',
                   'readyForPaintingChanged', 'closed'];
    for (var s = 0; s < signals.length; s++) {
        if (!connectNamedSignal(rec, w, signals[s], markDirty)) {
            failStop('window-signal-unavailable');
            return false;
        }
    }
    dirty = true;
    return true;
}

function removeWindow(w) {
    for (var i = 0; i < records.length; i++) {
        if (records[i].window === w) {
            disconnectRecord(records[i]);
            records.splice(i, 1);
            dirty = true;
            return;
        }
    }
}

function snapshot() {
    var visible = null;
    var visibleCount = 0;
    var uncertain = false;
    for (var i = 0; i < records.length; i++) {
        var w = records[i].window;
        if (!w) {
            uncertain = true;
            continue;
        }
        var hidden = readBool(w, 'hidden');
        var minimized = readBool(w, 'minimized');
        var deleted = readBool(w, 'deleted');
        var ready = readBool(w, 'readyForPainting');
        if ((deleted.known && deleted.value === true) ||
            (minimized.known && minimized.value === true) ||
            (hidden.known && hidden.value === true)) {
            continue; // Proven not visible: it cannot be chosen nor cause ambiguity.
        }
        // A missing hidden value, or a missing/invalid geometry, is uncertain:
        // never pick an arbitrary window in that case.
        if (!hidden.known || hidden.value !== false) {
            uncertain = true;
            continue;
        }
        if (ready.known && ready.value === false) continue;
        var g = readGeometry(w);
        if (!g) {
            uncertain = true;
            continue;
        }
        visibleCount += 1;
        if (visibleCount === 1) visible = {rec: records[i], geometry: g};
    }
    if (uncertain || visibleCount !== 1) return inactivePayload();
    var entry = visible.rec;
    return JSON.stringify({
        version: 1,
        active: true,
        windowId: entry.windowId,
        x: visible.geometry.x,
        y: visible.geometry.y,
        width: visible.geometry.width,
        height: visible.geometry.height
    });
}

function tick() {
    if (stopped) return;
    ticks += 1;
    if (ticks > MAX_TICKS) {
        failStop('tick-limit');
        return;
    }
    var now = nowMs();
    if (now === null) {
        failStop('clock-unavailable');
        return;
    }
    // The 120-second stop is owned by a single-shot QTimer created in start().
    // Date.now is used only for heartbeat spacing: a frozen, adjusted or
    // rolled-back wall clock cannot extend observation past that deadline.
    var payload = snapshot();
    var changed = payload !== lastPayload;
    var heartbeat = lastSentAt < 0 || now - lastSentAt >= HEARTBEAT_MS;
    if (!changed && !heartbeat && !dirty) return;
    if (sendCount >= MAX_SENDS) {
        failStop('send-limit');
        return;
    }
    if (!sendRaw(payload)) {
        failStop('transport-unavailable');
        return;
    }
    lastPayload = payload;
    lastSentAt = now;
    dirty = false;
}

function start() {
    if (nowMs() === null) {
        failStop('clock-unavailable');
        return;
    }
    if (typeof workspace === 'undefined' || !workspace ||
        typeof workspace.windowList !== 'function' ||
        typeof QTimer === 'undefined' || typeof callDBus !== 'function') {
        failStop('api-unavailable');
        return;
    }
    ws = workspace;
    // Keep the enumeration list local: unrelated windows are not retained for
    // the lifetime of the trial.
    var initial = null;
    try {
        initial = ws.windowList();
    } catch (e) {
        failStop('window-list-unavailable');
        return;
    }
    if (!initial || typeof initial.length !== 'number') {
        failStop('window-list-unavailable');
        return;
    }
    for (var i = 0; i < initial.length && !stopped; i++) addWindow(initial[i]);
    initial = null;
    if (stopped) return;

    var added = propertyValue(ws, 'windowAdded');
    var onAdded = function (w) { addWindow(w); };
    if (!added.ok || !connectWorkspaceSignal(added.value, onAdded)) {
        failStop('workspace-signal-unavailable');
        return;
    }
    wsConnections.push({signal: added.value, handler: onAdded});
    var removed = propertyValue(ws, 'windowRemoved');
    var onRemoved = function (w) { removeWindow(w); };
    if (!removed.ok || !connectWorkspaceSignal(removed.value, onRemoved)) {
        failStop('workspace-signal-unavailable');
        return;
    }
    wsConnections.push({signal: removed.value, handler: onRemoved});

    try {
        timer = new QTimer();
        timer.timeout.connect(tick);
        timer.start(TICK_MS);
    } catch (e) {
        failStop('timer-unavailable');
        return;
    }
    // Independent deadline: it does not compare Date.now() values and fires
    // even when the wall clock is frozen or moved backwards.
    try {
        deadlineTimer = new QTimer();
        deadlineTimer.singleShot = true;
        deadlineTimer.timeout.connect(function () { stop('timeout'); });
        deadlineTimer.start(TIMEOUT_MS);
    } catch (e) {
        failStop('deadline-unavailable');
        return;
    }
    warn('start');
}

start();
