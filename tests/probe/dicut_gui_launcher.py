#!/usr/bin/env python3
"""Test-only ``ATOKX3_GUI_LAUNCHER`` wrapper for the installed DicUT acceptance.

The genuine installed launcher (``LIBDIR/atokx3/atokx3-tool.py``) is spawned by
the real Fcitx Engine.  The Engine does not expose the child's exit status to
anything the host runner can observe (``fcitx::startProcess`` owns the reap),
and the standalone launcher returns the *product's* return code, so the only
honest way to record a real product GUI exit is to interpose one process that
waits for the exact launcher invocation and records its true return code.

This wrapper is mounted read-only at ``/probe/dicut-gui-launcher.py`` and named
by ``ATOKX3_GUI_LAUNCHER``.  It is *pure instrumentation*:

  * it never rewrites the installed layout or any manifest;
  * it forwards the Engine argv (``--tool dicut --socket ... --owner-pid ...``)
    verbatim to the real installed launcher, run by the real interpreter;
  * it forwards the environment unchanged;
  * it only *adds* nothing and changes no product behaviour.  It does, however,
    capture the product's stdout/stderr to ``gui-product-<n>.log`` so the
    genuine ``DICUT_CAPTURE`` payloads stay tied to the GUI session that
    produced them even if the Engine discards the child's file descriptors.

Every invocation appends a JSON record (``gui-launcher-<n>.json``) containing
the wrapper argv, the real installed launcher argv, and finally the real return
code.  The acceptance reads that return code as ``gui_exit_status``; it is never
inferred from a window disappearing.
"""
import json
import os
import subprocess
import sys
import time
from pathlib import Path


def atomic_json(path, data):
    temporary = path.with_name(path.name + f'.tmp.{os.getpid()}')
    temporary.write_text(json.dumps(data, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    os.replace(temporary, path)


def main():
    real_python = os.environ.get('ATOK_INSTALLED_DICUT_PYTHON', '/usr/bin/python3')
    real_launcher = os.environ.get('ATOK_INSTALLED_DICUT_LAUNCHER')
    evidence = Path(os.environ.get('ATOK_GUI_LAUNCHER_EVIDENCE', '/evidence/private'))
    if not real_launcher:
        print('ATOK_INSTALLED_DICUT_LAUNCHER is not set', file=sys.stderr)
        return 2
    evidence.mkdir(parents=True, exist_ok=True)

    counter = evidence / 'gui-launcher-generation'
    generation = 0
    if counter.is_file():
        try:
            generation = int(counter.read_text(encoding='utf-8').strip() or '0')
        except ValueError:
            generation = 0
    generation += 1
    counter.write_text(str(generation), encoding='utf-8')
    record_path = evidence / f'gui-launcher-{generation}.json'
    product_log = evidence / f'gui-product-{generation}.log'

    forwarded = [real_python, real_launcher] + list(sys.argv[1:])
    record = {
        'generation': generation,
        'wrapper_argv': list(sys.argv[1:]),
        'installed_python': real_python,
        'installed_launcher': real_launcher,
        'forwarded_argv': forwarded,
        'product_log': str(product_log),
        'started': time.time(),
        'instrumentation': 'test-only ATOKX3_GUI_LAUNCHER wrapper; forwards the installed launcher argv/env unchanged',
    }
    atomic_json(record_path, record)

    started = time.monotonic()
    with open(product_log, 'wb') as stream:
        completed = subprocess.run(forwarded, stdout=stream, stderr=subprocess.STDOUT)
    record['returncode'] = completed.returncode
    record['elapsed_seconds'] = round(time.monotonic() - started, 3)
    atomic_json(record_path, record)
    return completed.returncode


if __name__ == '__main__':
    sys.exit(main())
