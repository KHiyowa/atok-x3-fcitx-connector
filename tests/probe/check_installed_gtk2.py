#!/usr/bin/env python3
"""Installed-tree GTK2 settings acceptance, never against the host desktop."""
import argparse
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, required=True)
    parser.add_argument('--addon', type=Path)
    parser.add_argument('--worker', type=Path)
    parser.add_argument('--bridge', type=Path)
    parser.add_argument('--ui-clicks')
    parser.add_argument('--ui-ok')
    args = parser.parse_args()
    output = args.output_dir.expanduser().resolve()
    assert output != ROOT and ROOT not in output.parents
    command = [sys.executable, str(ROOT / 'tools/probe/run_installed_gtk2.py'),
               '--output-dir', str(output)]
    for option in ('addon', 'worker', 'bridge', 'ui_clicks', 'ui_ok'):
        value = getattr(args, option)
        if value is not None:
            command += ['--' + option.replace('_', '-'), str(value)]
    subprocess.run(command, check=True)
    report = json.loads((output / 'summary.json').read_text())
    for key in ('isolated_install_completed', 'real_gui', 'real_le', 'real_fcitx_engine',
                'network_none', 'product_readonly', 'fresh_private_store',
                'installed_launcher_used', 'menu_action_registered', 'menu_action_triggered',
                'fcitx_alive_after_gui_close', 'save_ack_observed',
                'normal_input_after_gui', 'uninstall_completed'):
        assert report[key] is True, (key, report)
    for key in ('host_display_used', 'runtime_source_repo_visible', 'host_home_used',
                'legacy_fresh_attestation_reused'):
        assert report[key] is False, (key, report)
    assert report['window_map_state'] == 'IsViewable'
    assert report['worker_gui_role'] == 'native_propertyaux'
    assert report['gui_save_source'] == 'XTest_key_and_pointer_events'
    assert report['input_mode_before'] in ('Ｒ漢', 'カナ漢')
    assert report['input_mode_after'] in ('Ｒ漢', 'カナ漢')
    assert report['input_mode_after'] != report['input_mode_before']
    assert report['input_mode_readback'] == report['input_mode_after']
    # The genuine ordinary input session must itself observe the persisted
    # mode; the GUI/reopened-GUI reply must never be substituted here.
    assert report['engine_input_mode_readback'] == report['input_mode_after'], report
    entry = json.loads(report['entry_text_after_gui'])
    assert isinstance(entry, dict) and entry.get('text') == report['first_commit_text'], report
    assert report['gui_process_exited'] is True
    assert report['gui_exit_status'] in (0, 1)
    assert report['worker_exit_status'] == 0
    assert report['unrelated_files_preserved'] is True
    assert report['private_store_preserved_on_uninstall'] is True
    print('PASS installed GTK2 settings: genuine GUI Save/readback, input, close, uninstall')


if __name__ == '__main__':
    main()
