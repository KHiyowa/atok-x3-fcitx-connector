#!/usr/bin/env python3
"""End-to-end installed DicUT acceptance on a private container X server only."""
import argparse
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]


def validate(report):
    for key in ('isolated_install_completed', 'real_gui', 'real_le', 'real_fcitx_engine',
                'network_none', 'product_readonly', 'fresh_private_store',
                'installed_launcher_used', 'menu_action_triggered',
                'gui_input_commit_matches_entry', 'normal_input_after_gui',
                'original_client_input_after_gui',
                'registration_ack_observed', 'real_le_list_entry_matches',
                'conversion_matches_registered_word', 'dictionary_survives_worker_restart',
                'real_le_list_after_restart_matches', 'worker_pid_changed_on_restart',
                'fcitx_alive_after_gui_close', 'uninstall_completed',
                'private_store_preserved_on_uninstall'):
        assert report[key] is True, (key, report)
    for key in ('host_display_used', 'host_home_used', 'runtime_source_repo_visible',
                'legacy_fresh_attestation_reused'):
        assert report[key] is False, (key, report)
    assert report['worker_gui_role'] == 'native_dicut', report
    assert report['registration_source'] == 'genuine_DicUTAux', report
    assert report['gui_input_source'] == 'XTest_key_events', report
    assert report['commit_source'] == 'LE_IMM_COMMIT', report
    assert report['gui_exit_status'] in (0, 1), report
    assert report['worker_exit_status'] == 0, report
    assert report['idle_seconds_after_context_destroy'] > 10, report
    assert report['input_after_context_recreate'] is True, report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, required=True)
    parser.add_argument('--fixture', type=Path, required=True)
    parser.add_argument('--addon', type=Path)
    parser.add_argument('--worker', type=Path)
    parser.add_argument('--bridge', type=Path)
    args = parser.parse_args()
    output, fixture = args.output_dir.resolve(), args.fixture.resolve(strict=True)
    assert ROOT not in output.parents and output != ROOT
    assert ROOT not in fixture.parents, 'dictionary fixture stays outside repository'
    assert not output.exists(), 'never overwrite saved evidence'
    command = [sys.executable, str(ROOT / 'tools/probe/run_installed_dicut.py'),
               '--output-dir', str(output), '--fixture', str(fixture)]
    for name in ('addon', 'worker', 'bridge'):
        if getattr(args, name):
            command += ['--' + name, str(getattr(args, name))]
    subprocess.run(command, check=True)
    validate(json.loads((output / 'summary.json').read_text()))
    print('PASS installed DicUT: real GUI input/register/list/convert, restart persistence, idle lifecycle, uninstall')


if __name__ == '__main__':
    main()
