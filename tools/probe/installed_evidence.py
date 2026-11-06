"""Shared evidence-file and polling helpers for installed acceptance probes."""
import json
import os
from pathlib import Path
import time


def atomic_json(path, data):
    temporary = path.with_name(path.name + f'.tmp.{os.getpid()}')
    temporary.write_text(json.dumps(data, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    os.replace(temporary, path)


def read_text(path):
    try:
        return Path(path).read_text(errors='replace')
    except OSError:
        return ''


def wait_for(predicate, timeout, description, log=None, process=None):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if predicate():
            return
        if process is not None and process.poll() is not None:
            detail = f'; see {log}' if log else ''
            raise RuntimeError(f'container exited {process.returncode} while waiting for {description}{detail}')
        time.sleep(0.05)
    detail = f'; see {log}' if log else ''
    raise TimeoutError(f'timed out waiting for {description}{detail}')
