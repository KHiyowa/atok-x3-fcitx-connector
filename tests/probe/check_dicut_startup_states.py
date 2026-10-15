#!/usr/bin/env python3
"""Compare genuine DicUT visibility after cancel/commit, focused/unfocused.

Run in the Docker development environment with explicit stage/relay settings.
No host display or existing store is used. Each case owns a new fresh worker.
"""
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
    output.mkdir(mode=0o700, parents=True, exist_ok=False)
    results = []
    for finish in ('cancel', 'commit'):
        for focused in (False, True):
            case = output / (finish + ('-focused' if focused else '-unfocused'))
            command = [sys.executable, str(ROOT / 'tools/probe/run_dicut_initial_view.py'),
                       '--via-aux-service', '--normal-romaji', 'ka',
                       '--normal-finalize', finish, '--output-dir', str(case)]
            if focused:
                command.append('--normal-keep-focus')
            completed = subprocess.run(command, check=False)
            assert completed.returncode == 0, (command, completed.returncode)
            report = json.loads((case / 'summary.json').read_text())
            assert report['real_gui'] and report['real_le']
            assert report['fresh_tmpfs'] and report['network_none'] and report['product_readonly']
            assert report['host_display_used'] is False
            assert report['window_map_state'] == 'IsViewable'
            assert report['window_width'] > 200 and report['window_height'] > 200
            assert report['pending_initial_requests'] == 0
            assert report['unexpected_protocol_rejections'] == 0
            baseline = json.loads((case / 'normal-baseline.json').read_text())
            assert baseline['finalize'] == finish
            assert baseline['focused_at_gui_start'] is focused
            assert baseline['cancelled_preedit'] == ''
            if finish == 'commit':
                assert len(baseline['commits']) == 1 and baseline['commits'][0]
                assert baseline['commit_source'] == 'LE_IMM_COMMIT'
            else:
                assert baseline['commits'] == []
            results.append({'finish': finish, 'focused': focused, 'viewable': True})
    (output / 'comparison.json').write_text(json.dumps(results, indent=2) + '\n')
    print('PASS genuine DicUT is visible after cancel/commit with either normal focus state')
    print('NOTE: Xvfb only; host visibility remains a separate manual confirmation')


if __name__ == '__main__':
    main()
