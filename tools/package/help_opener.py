#!/usr/bin/env python3
"""Open the installed ATOK help entry page with the desktop default browser.

The Fcitx addon invokes this helper from the user's desktop session.  The
helper owns the fixed path and URL checks so the addon never passes a URL or a
shell command.  Only a validated regular ``main.html`` below the installed
help root is converted to a ``file:`` URL and handed to a fixed ``xdg-open``
executable.  The browser process receives a session environment without the
connector's 32-bit bridge loader settings.
"""
from __future__ import annotations

import argparse
import os
import pathlib
import stat
import subprocess
import sys

PUBLIC_DOC_ROOT = pathlib.Path("/usr/share/doc/atokx3")
ENTRY_NAME = "main.html"
# Fixed absolute candidates only; PATH is never searched for the browser
# dispatcher.  The candidate is still checked as a safe executable.
XDG_OPEN_CANDIDATES = ("/usr/bin/xdg-open", "/bin/xdg-open")
# The installed GUI runs with LD_PRELOAD/LD_LIBRARY_PATH for the 32-bit GTK2
# bridge.  Those values must never reach the browser or its desktop helpers.
FILTERED_ENV_PREFIX = "LD_"


class HelpError(Exception):
    """A safe refusal; no browser process is started."""


def _safe_regular(path: pathlib.Path, what: str, executable: bool = False) -> pathlib.Path:
    try:
        info = path.lstat()
    except OSError as exc:
        raise HelpError(f"{what} is unavailable") from exc
    if stat.S_ISLNK(info.st_mode) or not stat.S_ISREG(info.st_mode):
        raise HelpError(f"{what} must be a real regular file")
    if info.st_uid not in (0, os.getuid()):
        raise HelpError(f"{what} is not owned by root or this user")
    if info.st_mode & 0o022:
        raise HelpError(f"{what} must not be group/other writable")
    if info.st_nlink != 1:
        raise HelpError(f"{what} must not be hardlinked")
    if executable and not info.st_mode & 0o111:
        raise HelpError(f"{what} must be executable")
    return path


def _validate_tree(root: pathlib.Path) -> None:
    def check(path: pathlib.Path) -> None:
        try:
            info = path.lstat()
        except OSError as exc:
            raise HelpError("published help tree is unavailable") from exc
        if stat.S_ISLNK(info.st_mode) or info.st_uid not in (0, os.getuid()) or info.st_mode & 0o022:
            raise HelpError(f"published help tree contains an unsafe path: {path}")
        if stat.S_ISDIR(info.st_mode):
            for child in path.iterdir():
                check(child)
        elif stat.S_ISREG(info.st_mode):
            if info.st_nlink != 1 or not info.st_mode & 0o444:
                raise HelpError("published help tree contains an unsafe file")
        else:
            raise HelpError("published help tree contains a special file")
    check(root)


def _validated_help_page(help_root: pathlib.Path, entry_relative=pathlib.Path("main.html")) -> pathlib.Path:
    root = pathlib.Path(help_root)
    if not root.is_absolute() or any(part in ("", ".", "..") for part in root.parts):
        raise HelpError("help root must be an absolute normalized path")
    if root.is_symlink():
        raise HelpError("help root must not be a symlink")
    try:
        info = root.lstat()
    except OSError as exc:
        raise HelpError("help root is unavailable") from exc
    if not stat.S_ISDIR(info.st_mode):
        raise HelpError("help root must be a real directory")
    if info.st_uid not in (0, os.getuid()) or info.st_mode & 0o022:
        raise HelpError("help root must be owned and not group/other writable")
    _validate_tree(root)
    entry = root / entry_relative
    _safe_regular(entry, "help entry page")
    try:
        resolved_root = root.resolve(strict=True)
        resolved_entry = entry.resolve(strict=True)
    except OSError as exc:
        raise HelpError("help entry page cannot be resolved") from exc
    if not resolved_entry.is_relative_to(resolved_root):
        raise HelpError("help entry page escapes the help root")
    if entry.suffix.lower() not in (".html", ".htm"):
        raise HelpError("help entry page must be HTML")
    return resolved_entry


def _xdg_open() -> pathlib.Path:
    for candidate in XDG_OPEN_CANDIDATES:
        path = pathlib.Path(candidate)
        try:
            resolved = path.resolve(strict=True)
        except OSError:
            continue
        try:
            return _safe_regular(resolved, "xdg-open", executable=True)
        except HelpError:
            continue
    raise HelpError("xdg-open is unavailable")


def build_environment(environment=None) -> dict:
    """Return the user session environment without loader injection variables."""
    source = os.environ if environment is None else environment
    return {key: value for key, value in source.items()
            if not key.startswith(FILTERED_ENV_PREFIX)}


def open_help(environment=None, spawn=subprocess.Popen) -> int:
    """Validate the fixed public documentation page and open it once."""
    page = _validated_help_page(PUBLIC_DOC_ROOT, pathlib.Path("help") / ENTRY_NAME)
    opener = _xdg_open()
    url = page.as_uri()
    if not url.startswith("file:"):
        raise HelpError("help page did not produce a file URL")
    child_environment = build_environment(environment)
    # No shell is involved: the argv list contains exactly xdg-open and the
    # file URL.  The detached child gets its own session so the short-lived
    # Fcitx helper can exit immediately.
    spawn([str(opener), url], env=child_environment, stdin=subprocess.DEVNULL,
          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
          start_new_session=True, close_fds=True)
    return 0


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.parse_args(argv)
    try:
        return open_help()
    except HelpError as error:
        print(f"atokx3-help-opener: {error}", file=sys.stderr)
        return 1
    except OSError:
        print("atokx3-help-opener: could not start xdg-open", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
