// Test-only KWin script. Never installed or loaded into a user's session.
'use strict';
var PREFIX = 'ATOK_PANEL ';
var APP_ID = 'atok-panel-probe';
var initialPlaced = false;
var initialMoveAttempted = false;

function readBool(window, name) {
    try {
        var value = window[name];
        if (typeof value === 'boolean') return {known: true, value: value};
    } catch (e) {}
    return {known: false, value: false};
}

function rect(value) {
    try {
        if (!value) return null;
        var x = value.x, y = value.y, w = value.width, h = value.height;
        if (typeof x !== 'number' || typeof y !== 'number' ||
            typeof w !== 'number' || typeof h !== 'number' ||
            !isFinite(x) || !isFinite(y) || !isFinite(w) || !isFinite(h) ||
            Math.abs(x) > 100000 || Math.abs(y) > 100000 ||
            w <= 0 || h <= 0 || w > 100000 || h > 100000) return null;
        return [x, y, w, h];
    } catch (e) { return null; }
}

function isProbeClient(window) {
    try {
        return window.resourceName === APP_ID || window.desktopFileName === APP_ID;
    } catch (e) { return false; }
}

function moveOwnClient(window, x, y) {
    try {
        if (!window || workspace.activeWindow !== window) return false;
        var geometry = window.frameGeometry;
        if (!geometry || typeof geometry !== 'object' ||
            typeof geometry.x !== 'number' || typeof geometry.y !== 'number' ||
            typeof geometry.width !== 'number' || typeof geometry.height !== 'number' ||
            geometry.width <= 0 || geometry.height <= 0) return false;
        var movedGeometry = Object.assign({}, geometry);
        movedGeometry.x = x;
        movedGeometry.y = y;
        window.frameGeometry = movedGeometry;
        return true;
    } catch (e) {
        console.warn('ATOK_PANEL_SCRIPT_ERROR own-window-move');
        return false;
    }
}

function tick() {
    try {
        var windows = workspace.windowList();
        var panels = [];
        var inputMethodWindows = 0;
        var visibleInputMethodWindows = 0;
        var readyInputMethodWindows = 0;
        var readyKnownInputMethodWindows = 0;
        var firstInputMethodGeometry = null;
        var firstInputMethodVisible = false;
        var firstInputMethodReadyKnown = false;
        var firstInputMethodReadyValue = false;
        var client = null;
        for (var i = 0; i < windows.length; ++i) {
            var w = windows[i];
            if (!w || readBool(w, 'deleted').value === true) continue;
            if (isProbeClient(w)) client = w;
            if (w.inputMethod === true) {
                inputMethodWindows++;
                var hidden = readBool(w, 'hidden');
                var minimized = readBool(w, 'minimized');
                var ready = readBool(w, 'readyForPainting');
                if (inputMethodWindows === 1) {
                    firstInputMethodGeometry = rect(w.frameGeometry);
                    firstInputMethodVisible = hidden.known && hidden.value === false;
                    firstInputMethodReadyKnown = ready.known;
                    firstInputMethodReadyValue = ready.value;
                }
                if (hidden.known && hidden.value === false) visibleInputMethodWindows++;
                if (ready.known) {
                    readyKnownInputMethodWindows++;
                    if (ready.value) readyInputMethodWindows++;
                }
                if (hidden.known && hidden.value === false && minimized.value !== true &&
                    (!ready.known || ready.value)) {
                    var geometry = rect(w.frameGeometry);
                    if (geometry) panels.push(geometry);
                }
            }
        }
        var clientBuffer = client ? rect(client.bufferGeometry) : null;
        var active = !!client && workspace.activeWindow === client;
        if (!initialPlaced && !initialMoveAttempted && client && active && clientBuffer) {
            initialMoveAttempted = true;
            initialPlaced = moveOwnClient(client, 100, 100);
        }
        var panel = panels.length ? panels[panels.length - 1] : null;
        console.warn(PREFIX + JSON.stringify({panel_count: panels.length,
            panel: panel, client_buffer: clientBuffer, client_active: active,
            panel_candidates: inputMethodWindows,
            panel_visible: visibleInputMethodWindows,
            panel_ready: readyInputMethodWindows,
            panel_ready_known: readyKnownInputMethodWindows,
            panel_candidate_geometry: firstInputMethodGeometry,
            panel_candidate_visible: firstInputMethodVisible,
            panel_candidate_ready_known: firstInputMethodReadyKnown,
            panel_candidate_ready_value: firstInputMethodReadyValue}));
    } catch (e) {
        // Keep the observer alive; invalid observations are omitted rather than
        // manufacturing geometry from script-side expectations.
    }
}

var timer = new QTimer();
timer.interval = 20;
timer.timeout.connect(tick);
timer.start();
tick();
