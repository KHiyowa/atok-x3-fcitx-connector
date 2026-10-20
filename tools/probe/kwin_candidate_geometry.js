// Read-only KWin geometry probe for KWin 6.5/6.6 scripting.
// It never moves or activates a window and never reads titles, classes,
// process identity, candidate text, or other applications' window lists.
// Only windows whose public inputMethod property is exactly true are tracked.
// All output is one fixed prefix + a JSON payload on console.warn.
'use strict';

var PREFIX = 'ATOK kwin-probe ';
var TIMEOUT_MS = 120000;
var MAX_EVENTS = 512;
var MAX_WINDOWS = 32;
var MAX_ABS = 1000000000;
var MAX_ELAPSED_MS = 9007199254740991;

var ws = null;
var wsConnections = [];
var records = [];
var eventCount = 0;
var stopped = false;
var timer = null;
var nextWindowId = 1;
var startedAt = null;
var lastElapsedMs = 0;

function readClock() {
    try {
        if (typeof Date !== 'undefined' && Date && typeof Date.now === 'function') {
            var value = Date.now();
            if (typeof value === 'number' && isFinite(value)) {
                return value;
            }
        }
    } catch (e) {
        // Fall through to the fixed fail-safe elapsed value.
    }
    return null;
}

function nextElapsedMs() {
    var now = readClock();
    var elapsed = lastElapsedMs;
    if (startedAt !== null && now !== null) {
        var delta = now - startedAt;
        if (isFinite(delta) && delta > elapsed) {
            elapsed = delta;
        }
    }
    if (!isFinite(elapsed) || elapsed < 0) {
        elapsed = lastElapsedMs;
    }
    if (elapsed > MAX_ELAPSED_MS) {
        elapsed = MAX_ELAPSED_MS;
    }
    elapsed = Math.floor(elapsed);
    if (elapsed < lastElapsedMs) {
        elapsed = lastElapsedMs;
    }
    lastElapsedMs = elapsed;
    return elapsed;
}

function warnLine(payload) {
    var line = PREFIX + JSON.stringify(payload);
    try {
        if (typeof console !== 'undefined' && console && typeof console.warn === 'function') {
            console.warn(line);
        }
    } catch (e) {
        // Journal output is best effort; never fall back to a different stream.
    }
}

function emit(payload) {
    if (stopped) {
        return false;
    }
    // Reserve the final slot for the fixed stopped event.
    if (eventCount >= MAX_EVENTS - 1) {
        stop('event-limit');
        return false;
    }
    payload.elapsedMs = nextElapsedMs();
    payload.seq = eventCount;
    eventCount += 1;
    warnLine(payload);
    return true;
}

function detach(rec) {
    if (!rec) {
        return;
    }
    for (var i = 0; i < rec.connections.length; i++) {
        try {
            rec.connections[i].signal.disconnect(rec.connections[i].handler);
        } catch (e) {
            // A signal may already be gone while KWin tears a window down.
        }
    }
    rec.connections = [];
    rec.window = null;
}

function stop(reason) {
    if (stopped) {
        return;
    }
    stopped = true;
    if (timer) {
        try {
            timer.stop();
        } catch (e) {
        }
    }
    for (var i = 0; i < wsConnections.length; i++) {
        try {
            wsConnections[i].signal.disconnect(wsConnections[i].handler);
        } catch (e) {
        }
    }
    wsConnections = [];
    for (var j = 0; j < records.length; j++) {
        detach(records[j]);
    }
    records = [];
    var payload = {event: 'stopped', reason: reason};
    payload.elapsedMs = nextElapsedMs();
    if (eventCount < MAX_EVENTS) {
        payload.seq = eventCount;
        eventCount += 1;
    }
    warnLine(payload);
}

function readInputMethod(w) {
    try {
        var value = w.inputMethod;
        return typeof value === 'boolean' ? value : null;
    } catch (e) {
        return null;
    }
}

function readGeometry(w) {
    try {
        var rect = w.frameGeometry;
        if (!rect || typeof rect !== 'object') {
            return null;
        }
        var x = rect.x;
        var y = rect.y;
        var width = rect.width;
        var height = rect.height;
        if (typeof x !== 'number' || typeof y !== 'number' ||
            typeof width !== 'number' || typeof height !== 'number') {
            return null;
        }
        if (!isFinite(x) || !isFinite(y) || !isFinite(width) || !isFinite(height)) {
            return null;
        }
        if (x < -MAX_ABS || x > MAX_ABS || y < -MAX_ABS || y > MAX_ABS ||
            width < 0 || width > MAX_ABS || height < 0 || height > MAX_ABS) {
            return null;
        }
        return {x: x, y: y, width: width, height: height};
    } catch (e) {
        return null;
    }
}

function readState(w) {
    var props = ['hidden', 'minimized', 'deleted', 'readyForPainting'];
    var values = {};
    var available = 0;
    for (var i = 0; i < props.length; i++) {
        try {
            var value = w[props[i]];
            if (typeof value === 'boolean') {
                values[props[i]] = value;
                available += 1;
            }
        } catch (e) {
            // Missing or version-dependent properties are simply omitted.
        }
    }
    return {values: values, available: available};
}

function geometryKey(geometry) {
    if (!geometry) {
        return 'invalid';
    }
    return String(geometry.x) + '/' + String(geometry.y) + '/' +
        String(geometry.width) + '/' + String(geometry.height);
}

function logGeometry(rec) {
    if (stopped || !rec || !rec.window) {
        return;
    }
    var geometry = readGeometry(rec.window);
    var key = geometryKey(geometry);
    if (rec.lastGeometryKey === key) {
        return;
    }
    rec.lastGeometryKey = key;
    if (!geometry) {
        emit({
            event: 'geometry-invalid',
            windowId: rec.windowId,
            reason: 'invalid-geometry'
        });
        return;
    }
    emit({
        event: 'geometry',
        windowId: rec.windowId,
        x: geometry.x,
        y: geometry.y,
        width: geometry.width,
        height: geometry.height
    });
}

function logState(rec) {
    if (stopped || !rec || !rec.window) {
        return;
    }
    var state = readState(rec.window);
    var key = String(state.available) + ':' + JSON.stringify(state.values);
    if (rec.lastStateKey === key) {
        return;
    }
    rec.lastStateKey = key;
    var payload = {event: 'state', windowId: rec.windowId, available: state.available};
    for (var name in state.values) {
        if (Object.prototype.hasOwnProperty.call(state.values, name)) {
            payload[name] = state.values[name];
        }
    }
    emit(payload);
}

function attachSignal(rec, name, handler) {
    try {
        var signal = rec.window[name];
        if (signal && typeof signal.connect === 'function') {
            signal.connect(handler);
            rec.connections.push({signal: signal, handler: handler});
        }
    } catch (e) {
        // Probe older or newer KWin without failing on absent signals.
    }
}

function findRecord(w) {
    for (var i = 0; i < records.length; i++) {
        if (records[i].window === w) {
            return i;
        }
    }
    return -1;
}

function trackWindow(w, isNew) {
    if (stopped || !w) {
        return;
    }
    if (findRecord(w) >= 0) {
        return;
    }
    if (records.length >= MAX_WINDOWS) {
        stop('window-limit');
        return;
    }
    var rec = {
        window: w,
        windowId: nextWindowId,
        connections: [],
        lastGeometryKey: null,
        lastStateKey: null
    };
    nextWindowId += 1;
    records.push(rec);
    if (isNew && !emit({event: 'window-added', windowId: rec.windowId})) {
        return;
    }
    if (stopped) {
        return;
    }
    attachSignal(rec, 'frameGeometryChanged', function () {
        if (!stopped) {
            logGeometry(rec);
        }
    });
    attachSignal(rec, 'hiddenChanged', function () {
        if (!stopped) {
            logState(rec);
        }
    });
    attachSignal(rec, 'minimizedChanged', function () {
        if (!stopped) {
            logState(rec);
        }
    });
    attachSignal(rec, 'readyForPaintingChanged', function () {
        if (!stopped) {
            logState(rec);
        }
    });
    logGeometry(rec);
    logState(rec);
}

function connectWorkspace(name, handler) {
    if (!ws) {
        return false;
    }
    try {
        var signal = ws[name];
        if (signal && typeof signal.connect === 'function') {
            signal.connect(handler);
            wsConnections.push({signal: signal, handler: handler});
            return true;
        }
    } catch (e) {
        // Fall through to the fixed unsupported status.
    }
    return false;
}

function handleAdded(w) {
    if (stopped) {
        return;
    }
    if (readInputMethod(w) === true) {
        trackWindow(w, true);
    }
}

function handleRemoved(w) {
    if (stopped) {
        return;
    }
    var index = findRecord(w);
    if (index < 0) {
        return;
    }
    var rec = records[index];
    detach(rec);
    records.splice(index, 1);
    emit({event: 'window-removed', windowId: rec.windowId});
}

function main() {
    startedAt = readClock();
    lastElapsedMs = 0;
    if (typeof workspace !== 'undefined' && workspace) {
        ws = workspace;
    }

    try {
        if (typeof QTimer === 'function') {
            timer = new QTimer();
            if (!timer.timeout || typeof timer.timeout.connect !== 'function') {
                timer = null;
            } else {
                timer.timeout.connect(function () {
                    stop('timeout');
                });
                try {
                    timer.singleShot = true;
                } catch (e) {
                }
                try {
                    timer.interval = TIMEOUT_MS;
                } catch (e) {
                }
                timer.start(TIMEOUT_MS);
            }
        }
    } catch (e) {
        timer = null;
    }

    if (!timer) {
        emit({
            event: 'startup',
            schema: 2,
            timeoutMs: TIMEOUT_MS,
            maxEvents: MAX_EVENTS,
            maxWindows: MAX_WINDOWS,
            windowList: 'unsupported',
            windowAdded: 'unsupported',
            windowRemoved: 'unsupported',
            windows: 0,
            candidates: 0,
            missingInputMethod: 0,
            inputMethod: 'unknown',
            timer: 'unavailable'
        });
        stop('timer-unavailable');
        return;
    }

    var addedConnected = connectWorkspace('windowAdded', function (w) {
        handleAdded(w);
    });
    var removedConnected = connectWorkspace('windowRemoved', function (w) {
        handleRemoved(w);
    });

    var list = null;
    var listStatus = 'unsupported';
    var total = 0;
    if (ws && typeof ws.windowList === 'function') {
        try {
            list = ws.windowList();
            if (list && typeof list.length === 'number') {
                total = list.length;
                listStatus = 'ok';
            } else {
                list = null;
                listStatus = 'unsupported';
            }
        } catch (e) {
            list = null;
            listStatus = 'error';
        }
    }

    var candidates = [];
    var inputMethodAvailable = false;
    var missingInputMethod = 0;
    if (list) {
        for (var i = 0; i < list.length; i++) {
            var w = null;
            try {
                w = list[i];
            } catch (e) {
                continue;
            }
            if (!w) {
                continue;
            }
            var inputMethod = readInputMethod(w);
            if (inputMethod === null) {
                missingInputMethod += 1;
            } else {
                inputMethodAvailable = true;
                if (inputMethod === true) {
                    candidates.push(w);
                }
            }
        }
    }

    var inputMethodState = 'unknown';
    if (total > 0) {
        inputMethodState = inputMethodAvailable ? 'available' : 'missing';
    }

    emit({
        event: 'startup',
        schema: 2,
        timeoutMs: TIMEOUT_MS,
        maxEvents: MAX_EVENTS,
        maxWindows: MAX_WINDOWS,
        windowList: listStatus,
        windowAdded: addedConnected ? 'connected' : 'unsupported',
        windowRemoved: removedConnected ? 'connected' : 'unsupported',
        windows: total,
        candidates: candidates.length,
        missingInputMethod: missingInputMethod,
        inputMethod: inputMethodState,
        timer: 'armed'
    });

    for (var j = 0; j < candidates.length; j++) {
        if (stopped) {
            break;
        }
        trackWindow(candidates[j], false);
    }
}

main();
