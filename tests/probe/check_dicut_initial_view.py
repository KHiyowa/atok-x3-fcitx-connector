#!/usr/bin/env python3
"""Acceptance for the genuine DicUTAux + real LE in a headless fresh trial.

No host display or user dictionaries. The delegated runner preserves the
native GUI/worker logs and window metadata beside its summary.json.
"""
import json
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[2]
if len(sys.argv) not in (2, 3) or (len(sys.argv) == 3 and sys.argv[2] != '--via-aux-service'):
    raise SystemExit('usage: check_dicut_initial_view.py NEW_OUTPUT_DIRECTORY [--via-aux-service]')
output = Path(sys.argv[1]).resolve()
via_service = len(sys.argv) == 3
subprocess.run([sys.executable, str(ROOT / 'tools/probe/run_dicut_initial_view.py'),
                '--output-dir', str(output)] + (['--via-aux-service'] if via_service else []), check=True)
report = json.loads((output / 'summary.json').read_text())
assert report['product_executable'] == '/opt/atokx3/lib/client/xaux/DicUTAux'
assert report['aux_index'] == 5
for key in ('real_gui', 'real_le', 'fresh_tmpfs', 'network_none', 'product_readonly'):
    assert report[key] is True, (key, report)
assert report['host_display_used'] is False
assert report['window_map_state'] == 'IsViewable'
assert report['window_width'] > 0 and report['window_height'] > 0
assert report['real_negotiate_reply'] is True
assert report['real_initial_get_replies'] >= 6
assert report['pending_initial_requests'] == 0
assert report['unexpected_protocol_rejections'] == 0
if via_service:
    assert report['via_aux_service'] is True
    assert report['gui_to_worker_mapping_verified'] is True
    assert (output / 'aux-service.log').is_file()
for name in ('gui.log', 'worker.log', 'window.json'):
    assert (output / name).is_file(), name
print('PASS genuine DicUTAux initial view and real-LE initialization in fresh headless trial')
print('NOTE: not a host Wayland/XWayland GUI test or a dictionary-editing test')
