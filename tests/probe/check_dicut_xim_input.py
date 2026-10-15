#!/usr/bin/env python3
"""Real XIM-to-Fcitx-to-LE input into genuine DicUT under isolated Xvfb."""
import argparse
import json
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, required=True)
    args = parser.parse_args()
    output = args.output_dir.expanduser().resolve()
    assert output != ROOT and ROOT not in output.parents
    subprocess.run([sys.executable, str(ROOT / 'tools/probe/run_dicut_xim_input.py'),
                    '--try-input', '--output-dir', str(output)], check=True)
    report = json.loads((output / 'summary.json').read_text())
    for key in ('real_gui', 'real_le', 'real_fcitx_engine', 'normal_engine_session_ready', 'fresh_tmpfs',
                'network_none', 'product_readonly', 'gui_aux_role_alive'):
        assert report[key] is True, (key, report)
    assert report['host_display_used'] is False
    assert report['input_backend'] == 'XIM'
    assert report['input_injection'] == 'XTest_key_events'
    assert report['entry_readback_source'] == 'GTK2_widget_readback'
    assert report['entry_text_before_input'] == ''
    assert report['typed_preedit'] == 'あ'
    assert report['worker_key_request_count'] >= 3
    assert {'code': 65, 'character': 97, 'modifiers': 0} in report['worker_key_events']
    assert report['proxy_snapshot_count'] > 0
    assert report['proxy_decode_errors'] == []
    assert report['commit_source'] == 'LE_IMM_COMMIT'
    assert len(report['commits']) == 1 and report['commits'][0]
    assert any(ord(c) > 127 for c in report['commits'][0])
    assert report['entry_text_after_commit'] == report['commits'][0]
    assert report['window_map_state'] == 'IsViewable'
    assert report['fcitx_alive_after_gui_close'] is True, 'closing the product must not crash Fcitx'
    assert report['gui_close_method'] in ('Escape_key_event', 'WM_DELETE_WINDOW_event'), 'test an application close, not just stopping Docker'
    assert report['gui_process_exited'] is True, 'a close request alone is not an observed product exit'
    assert report['product_exit_status'] in (0, 1), 'reject signal termination; observed product status 1 remains explicit evidence'
    assert report['fcitx_normal_shutdown'] is True
    assert report['worker_eof_status'] == 0, 'expected clean proxy EOF, not idle-timeout status 10'
    print('PASS genuine DicUT entry receives Japanese through XIM/Fcitx/real LE')
    print('NOTE: isolated Xvfb only; host input still requires manual confirmation')


if __name__ == '__main__':
    main()
