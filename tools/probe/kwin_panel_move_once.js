// One-shot geometry move scoped to the isolated test's fixed app_id.
'use strict';
var attempts = 0;
var finished = false;
function moveProbe() {
    if (finished) return;
    var windows = workspace.windowList();
    for (var i = 0; i < windows.length; ++i) {
        var w = windows[i];
        if (w && w.deleted !== true &&
            (w.resourceName === 'atok-panel-probe' ||
             w.desktopFileName === 'atok-panel-probe') &&
            workspace.activeWindow === w) {
            try {
                var geometry = w.frameGeometry;
                if (!geometry || typeof geometry.x !== 'number' ||
                    typeof geometry.y !== 'number' || geometry.width <= 0 ||
                    geometry.height <= 0) throw new Error('invalid geometry');
                var movedGeometry = Object.assign({}, geometry);
                movedGeometry.x = 300;
                movedGeometry.y = 250;
                w.frameGeometry = movedGeometry;
            } catch (e) {
                console.warn('ATOK_PANEL_SCRIPT_ERROR move-once');
            }
            finished = true;
            timer.stop();
            return;
        }
    }
    if (++attempts >= 150) {
        finished = true;
        timer.stop();
        console.warn('ATOK_PANEL_SCRIPT_ERROR move-target-timeout');
    }
}
var timer = new QTimer();
timer.interval = 20;
timer.timeout.connect(moveProbe);
timer.start();
moveProbe();
