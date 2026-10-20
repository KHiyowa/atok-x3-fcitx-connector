#!/usr/bin/env python3
"""Genuine DicUT close (WM titlebar or the product's own Exit control) plus
subsequent settings launch and same/other-client input."""
import argparse
import json
from pathlib import Path
import subprocess
import sys

from check_installed_dicut import validate as validate_dictionary

ROOT = Path(__file__).resolve().parents[2]

# ``--close-method`` -> the summary close_method it must produce.
CLOSE_METHOD_NAMES = {'titlebar': 'wm_titlebar_button',
                      'exit-button': 'dicuit_exit_button'}

# GTK/GLib/X errors that prove a genuine product GUI toplevel was torn down
# before the application itself ran its own cleanup.  Their presence means the
# phase was finished by window destruction, not by the product's own exit.
PRODUCT_LOG_FORBIDDEN = (
    'BadDrawable',
    'unexpectedly destroyed',
    'invalid unclassed pointer',
    'Gtk-CRITICAL',
    'GLib-GObject-CRITICAL',
)


def product_logs(output):
    """Every captured genuine product GUI log, oldest first."""
    return sorted(Path(output).glob('private/gui-product-*.log'))


def validate_product_logs(output):
    """Require every product GUI log and forbid premature-destroy GTK errors.

    Each genuine DicUT/settings launch records ``private/gui-product-<gen>.log``
    (and the matching ``gui-launcher-<gen>.json``).  A log missing entirely, a
    launcher record with no captured product log, or a log that shows
    ``BadDrawable``, an unexpectedly destroyed widget, an invalid unclassed
    pointer, ``Gtk-CRITICAL`` or ``GLib-GObject-CRITICAL``, all prove the GUI
    phase was finished by window destruction rather than the application's own
    cleanup.  That is never a clean close and is rejected here instead of being
    downgraded to a warning.
    """
    private = Path(output) / 'private'
    logs = sorted(private.glob('gui-product-*.log'))
    assert logs, 'no genuine product GUI log (private/gui-product-*.log) was captured'
    # Every genuine launcher invocation must have captured its product log; a
    # missing one means the phase ended before the product ran its own cleanup.
    for record in sorted(private.glob('gui-launcher-*.json')):
        generation = record.stem.rsplit('-', 1)[-1]
        assert (private / f'gui-product-{generation}.log').is_file(), (
            f'{record.name} has no gui-product-{generation}.log: the product GUI '
            'phase ended without a captured product log')
    for path in logs:
        text = path.read_text(encoding='utf-8', errors='replace')
        for marker in PRODUCT_LOG_FORBIDDEN:
            assert marker not in text, (
                f'{path.name} contains {marker!r}: the product GUI was torn down '
                'before its own cleanup')
    return logs


def validate(report, close_method='wm_titlebar_button'):
    validate_dictionary(report)
    assert report['close_method'] == close_method, report['close_method']
    if 'post_restart_close_method' in report:
        assert report['post_restart_close_method'] == close_method, \
            report['post_restart_close_method']
    for key in ('propertyaux_after_dicut_started', 'propertyaux_after_dicut_closed',
                'gui_lock_reacquired_after_dicut', 'original_client_after_settings',
                'second_client_after_settings', 'original_client_handoff_back',
                'original_client_window_reused', 'original_client_pid_reused',
                'second_client_window_reused', 'second_client_pid_reused'):
        assert report[key] is True, (key, report.get(key))
    assert report['gui_product_lingering_after_close'] is False
    assert report['propertyaux_lingering_after_close'] is False
    assert report['original_client_pid'] != report['second_client_pid']
    assert report['original_client_window'] != report['second_client_window']
    assert report['propertyaux_exit_status'] in (0, 1)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, required=True)
    parser.add_argument('--fixture', type=Path, required=True)
    parser.add_argument('--addon', type=Path)
    parser.add_argument('--worker', type=Path)
    parser.add_argument('--bridge', type=Path)
    parser.add_argument('--close-method', choices=tuple(CLOSE_METHOD_NAMES), default='titlebar',
                        help='titlebar = real WM decoration click, '
                             'exit-button = real click on the product 終了 control')
    parser.add_argument('--scratch-root', type=Path,
                        help='scratch root forwarded to the runner; must be /tmp/opencode '
                             'or a private child of it (otherwise the installer refuses the '
                             'alternate root)')
    args = parser.parse_args()
    output, fixture = args.output_dir.resolve(), args.fixture.resolve(strict=True)
    assert output != ROOT and ROOT not in output.parents and not output.exists()
    assert ROOT not in fixture.parents
    command = [sys.executable, str(ROOT / 'tools/probe/run_installed_dicut.py'),
               '--output-dir', str(output), '--fixture', str(fixture),
               '--close-method', args.close_method, '--verify-settings-after-close']
    for name in ('addon', 'worker', 'bridge'):
        if getattr(args, name):
            command += ['--' + name, str(getattr(args, name))]
    if args.scratch_root:
        command += ['--scratch-root', str(args.scratch_root)]
    subprocess.run(command, check=True)
    validate(json.loads((output / 'summary.json').read_text()),
             CLOSE_METHOD_NAMES[args.close_method])
    validate_product_logs(output)
    print(f'PASS installed DicUT {args.close_method} close -> settings -> '
          'original/second-client input')


if __name__ == '__main__':
    main()
