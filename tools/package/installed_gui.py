#!/usr/bin/env python3
"""Standalone launcher for the installed ATOK X3 GTK2 settings GUI.

This file is shipped as ``atokx3-tool.py`` next to an ``installed-gui.json``
layout file inside ``.../atokx3``.  It must not import the source repository,
Docker, the original build tree, or any vendor asset beyond the installed
layout, so ``--help`` keeps working after the script is relocated.

The launcher never edits the running input-method configuration and never
claims a successful save: it only plans or spawns the genuine product GUI
through the shipped bridge launcher.  ``--tool propertyaux`` (the default)
keeps the settings contract; ``--tool dicut`` launches the dictionary utility
with its own XIM/tool opt-in and never inherits the settings save capability.
"""
from __future__ import annotations

import argparse
import contextlib
import fcntl
import json
import os
import pathlib
import re
import signal
import socket
import struct
import stat
import subprocess
import sys
import time

LAYOUT_NAME = "installed-gui.json"
LOCAL_DISPLAY = re.compile(r":([0-9]+)(?:\.[0-9]+)?\Z")
# Only these installed product GUIs may be selected.  The tool name is never
# treated as a path, so a caller cannot point the launcher at another binary.
TOOL_PROPERTYAUX = "propertyaux"
TOOL_DICUT = "dicut"
TOOLS = {
    TOOL_PROPERTYAUX: "PropertyAux",
    TOOL_DICUT: "DicUTAux",
}
DEFAULT_TOOL = TOOL_PROPERTYAUX
LEGACY_LIBRARY_DIRS = ("/lib32", "/usr/lib32",
                       "/lib/i386-linux-gnu", "/usr/lib/i386-linux-gnu",
                       "/opt/atokx3/lib/server")
LOADER_CANDIDATES = ("/lib/ld-linux.so.2", "/lib32/ld-linux.so.2",
                     "/lib/i386-linux-gnu/ld-linux.so.2",
                     "/usr/lib/i386-linux-gnu/ld-linux.so.2")
# Read-only dynamic-loader cache inspection.  A private prefix such as
# /legacy/usr/lib/i386-linux-gnu is reachable only through the distro's
# ld.so.cache, so its libraries are absent from the fixed static search
# directories above.  Only 32-bit ``libc6`` cache entries may satisfy a 32-bit
# dependency; a 64-bit-only entry is never accepted as a substitute.
LDCONFIG_CANDIDATES = ("/sbin/ldconfig", "/usr/sbin/ldconfig", "/usr/bin/ldconfig")
LDCONFIG_TIMEOUT = 10.0
CACHE_32BIT_ARCH = "libc6"
CACHE_64BIT_ARCH_MARKERS = ("x86-64", "x86_64", "amd64")
CACHE_LINE = re.compile(r"^\s*(?P<name>[^\s(]+)\s*\((?P<architecture>[^)]*)\)\s*=>\s*(?P<path>/\S+)\s*$")
# Inherited values that must not reach the product GUI unchanged.
FILTERED_ENV = ("LD_PRELOAD", "LD_AUDIT", "LD_LIBRARY_PATH",
                "ATOK_AUX_SOCKET",
                "ATOK_AUX_TOOL",
                "ATOK_DICUT_ALLOW_INITIAL_VIEW",
                "ATOK_DICUT_EXIT_ON_CLOSE",
                "ATOK_DICUT_SESSION", "ATOK_DICUT_LAUNCHER", "ATOK_DICUT_PYTHON",
                "ATOK_PROPERTYAUX_ALLOW_KANA_SAVE",
                "ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY",
                "ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE")
SAVE_ENV = "ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE"
LOCK_NAME = "installed-gui.lock"
HOME_NAME = "gui-home"
# The commercial GTK2 process must never see the host session bus or the real
# user home; only the shipped bridge and this private home are exposed.
DBUS_NAME = "no-session-bus"


class LauncherError(Exception):
    """A user-visible refusal; the GUI is never started."""


def script_directory() -> pathlib.Path:
    return pathlib.Path(__file__).resolve().parent


def load_layout(directory: pathlib.Path) -> dict:
    layout_path = directory / LAYOUT_NAME
    try:
        raw = layout_path.read_text()
    except OSError as exc:
        raise LauncherError(f"missing installed GUI layout {layout_path}: {exc}") from exc
    try:
        layout = json.loads(raw)
    except ValueError as exc:
        raise LauncherError(f"invalid installed GUI layout {layout_path}") from exc
    if not isinstance(layout, dict) or layout.get("version") != 1:
        raise LauncherError("installed GUI layout must declare version 1")
    for key in ("bridge_dir", "product_root"):
        value = layout.get(key)
        if not isinstance(value, str) or not value.startswith("/"):
            raise LauncherError(f"installed GUI layout needs an absolute {key}")
        layout[key] = pathlib.Path(value)
    return layout


def require_private_directory(path: pathlib.Path, what: str) -> pathlib.Path:
    try:
        info = path.lstat()
    except OSError as exc:
        raise LauncherError(f"{what} is unavailable: {path}") from exc
    if stat.S_ISLNK(info.st_mode) or not stat.S_ISDIR(info.st_mode):
        raise LauncherError(f"{what} must be a real directory: {path}")
    if info.st_uid != os.getuid() or info.st_mode & 0o077:
        raise LauncherError(f"{what} must be privately owned (0700): {path}")
    return path


def require_directory(path: pathlib.Path, what: str) -> pathlib.Path:
    try:
        info = path.lstat()
    except OSError as exc:
        raise LauncherError(f"{what} is unavailable: {path}") from exc
    if stat.S_ISLNK(info.st_mode) or not stat.S_ISDIR(info.st_mode):
        raise LauncherError(f"{what} must be a real directory: {path}")
    return path


def require_installed_file(path: pathlib.Path, what: str, executable: bool = False) -> pathlib.Path:
    try:
        info = path.lstat()
    except OSError as exc:
        raise LauncherError(f"{what} is unavailable: {path}") from exc
    if stat.S_ISLNK(info.st_mode) or not stat.S_ISREG(info.st_mode):
        raise LauncherError(f"{what} must be a real file: {path}")
    if info.st_uid != 0 and info.st_uid != os.getuid():
        raise LauncherError(f"{what} must be owned by root or this user: {path}")
    if info.st_mode & 0o022:
        raise LauncherError(f"{what} must not be group/other writable: {path}")
    if executable and not info.st_mode & 0o111:
        raise LauncherError(f"{what} must be executable: {path}")
    return path


def local_display() -> str:
    display = os.environ.get("DISPLAY", "")
    if not LOCAL_DISPLAY.match(display):
        raise LauncherError("DISPLAY must be a local X display such as :0 or :1.0")
    return display


def xauthority_file() -> pathlib.Path:
    authority = os.environ.get("XAUTHORITY", "")
    if not authority.startswith("/"):
        raise LauncherError("XAUTHORITY must be an absolute path")
    path = pathlib.Path(authority)
    info = require_installed_file(path, "XAUTHORITY")
    st = info.stat()
    if st.st_uid != os.getuid() or st.st_mode & 0o077 or not os.access(info, os.R_OK):
        raise LauncherError("XAUTHORITY must be a readable private file owned by this user")
    return info


def process_identity(pid: int):
    try:
        status = pathlib.Path(f"/proc/{pid}/status").read_text()
        uid = int(re.search(r"^Uid:\s+(\d+)", status, re.M).group(1))
        raw = pathlib.Path(f"/proc/{pid}/stat").read_text()
        starttime = raw[raw.rfind(")") + 2:].split()[19]
        return uid, starttime
    except (OSError, ValueError, AttributeError, IndexError):
        return None


def owner_alive(pid: int, identity) -> bool:
    current = process_identity(pid)
    return identity is not None and current is not None and current == identity


def validate_owner(pid: int):
    identity = process_identity(pid)
    if identity is None:
        raise LauncherError(f"--owner-pid {pid} is not a live process")
    if identity[0] != os.getuid():
        raise LauncherError(f"--owner-pid {pid} is not owned by this user")
    return identity


def validate_endpoint(path: pathlib.Path, owner_pid):
    if not path.is_absolute():
        raise LauncherError("--socket must be an absolute path")
    require_private_directory(path.parent, "socket parent")
    try:
        info = path.lstat()
    except OSError as exc:
        raise LauncherError(f"AUX endpoint is unavailable: {path}") from exc
    if stat.S_ISLNK(info.st_mode) or not stat.S_ISSOCK(info.st_mode):
        raise LauncherError("AUX endpoint must be a real socket, never a symlink")
    if info.st_uid != os.getuid() or info.st_mode & 0o077:
        raise LauncherError("AUX endpoint must be same-UID with mode 0600")
    probe = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        probe.settimeout(2.0)
        probe.connect(str(path))
        credential = probe.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, struct.calcsize("3i"))
        pid, uid, _gid = struct.unpack("3i", credential)
        if uid != os.getuid():
            raise LauncherError("AUX endpoint peer is not the same UID")
        if owner_pid is not None and pid != owner_pid:
            raise LauncherError(f"AUX endpoint peer pid {pid} != --owner-pid {owner_pid}")
        probe.shutdown(socket.SHUT_WR)
        while True:
            data = probe.recv(1)
            if not data:
                break
            raise LauncherError("AUX endpoint sent unexpected probe data")
    except OSError as exc:
        raise LauncherError(f"AUX endpoint did not accept a probe: {exc}") from exc
    finally:
        probe.close()


def default_endpoint() -> pathlib.Path:
    existing = os.environ.get("ATOK_AUX_SOCKET", "")
    if existing.startswith("/"):
        return pathlib.Path(existing)
    runtime = os.environ.get("XDG_RUNTIME_DIR", "")
    if not runtime.startswith("/"):
        raise LauncherError("XDG_RUNTIME_DIR must be set when --socket is omitted")
    return pathlib.Path(runtime) / "atokx3" / "aux.sock"


def private_home(endpoint: pathlib.Path) -> pathlib.Path:
    return endpoint.parent / HOME_NAME


def require_tool(tool: str) -> str:
    """Return an allowlisted tool name or refuse before any path is built."""
    if tool not in TOOLS:
        raise LauncherError(f"unsupported installed GUI tool: {tool}")
    return tool


def tool_executable(product: pathlib.Path, tool: str) -> pathlib.Path:
    return product / "lib/client/xaux" / TOOLS[require_tool(tool)]


def build_environment(bridge: pathlib.Path, product: pathlib.Path, endpoint: pathlib.Path,
                      read_only: bool, tool: str = DEFAULT_TOOL) -> dict:
    tool = require_tool(tool)
    environment = {}
    for key, value in os.environ.items():
        if key in FILTERED_ENV:
            continue
        environment[key] = value
    library_path = [str(bridge), str(product / "lib/client"), str(product / "lib/server")]
    library_path.extend(LEGACY_LIBRARY_DIRS)
    home = private_home(endpoint)
    environment["LD_PRELOAD"] = str(bridge / "libiiimcf.so.3")
    environment["LD_LIBRARY_PATH"] = ":".join(library_path)
    environment["ATOK_AUX_SOCKET"] = str(endpoint)
    environment["DISPLAY"] = local_display()
    # Keep the caller's explicit authority path; it was validated as a private
    # owned regular file and is never rewritten or copied.
    environment["XAUTHORITY"] = str(xauthority_file())
    # Isolate the product GUI: its own private home under the owner runtime and
    # no reachable session bus.  LE persistent state stays in the worker store.
    environment["HOME"] = str(home)
    environment["XDG_CONFIG_HOME"] = str(home / ".config")
    environment["XDG_CACHE_HOME"] = str(home / ".cache")
    environment["XDG_DATA_HOME"] = str(home / ".local/share")
    environment["XDG_RUNTIME_DIR"] = str(home / "runtime")
    environment["DBUS_SESSION_BUS_ADDRESS"] = "unix:path=" + str(home / DBUS_NAME)
    # Never inherit which product tool or capability a previous launch selected.
    environment.pop("ATOK_AUX_TOOL", None)
    environment.pop("ATOK_DICUT_ALLOW_INITIAL_VIEW", None)
    environment.pop("ATOK_DICUT_EXIT_ON_CLOSE", None)
    if tool == TOOL_DICUT:
        # DicUT needs a real XIM connection for Japanese input and a dedicated
        # initial-view opt-in.  It is not a request for PropertyAux native save.
        environment["GTK_IM_MODULE"] = "xim"
        environment["XMODIFIERS"] = "@im=fcitx"
        environment["ATOK_AUX_TOOL"] = "DicUTAux"
        environment["ATOK_DICUT_ALLOW_INITIAL_VIEW"] = "1"
        # The genuine dictionary utility only hides its primary window on a
        # titlebar close, which keeps the shared installed-GUI lock held.  The
        # preload bridge may ask the product's own outer gtk_main loop to return
        # (without destroying any widget) so the product runs its own cleanup and
        # exit status; PropertyAux never gets it.
        environment["ATOK_DICUT_EXIT_ON_CLOSE"] = "1"
        environment.pop(SAVE_ENV, None)
    else:
        environment["GTK_IM_MODULE"] = "gtk-im-context-simple"
        environment["XMODIFIERS"] = "@im=none"
        if not read_only:
            # Only the installed native-store worker may accept GUI-local saves.
            environment[SAVE_ENV] = "1"
    return environment


def build_argv(bridge: pathlib.Path, product: pathlib.Path,
               tool: str = DEFAULT_TOOL) -> list:
    return [str(bridge / "propertyaux-launcher"),
            str(tool_executable(product, tool))]


def _elf_needed(path: pathlib.Path) -> list:
    data = path.read_bytes()
    if len(data) < 52 or data[:4] != b"\x7fELF":
        raise LauncherError(f"not an ELF object: {path}")
    elf_class, elf_data = data[4], data[5]
    if elf_data != 1:
        raise LauncherError(f"unsupported ELF byte order: {path}")
    if elf_class == 1:
        phoff, _flags = struct.unpack_from("<I", data, 0x1C)[0], None
        phentsize, phnum = struct.unpack_from("<HH", data, 0x2A)
    elif elf_class == 2:
        phoff = struct.unpack_from("<Q", data, 0x20)[0]
        phentsize, phnum = struct.unpack_from("<HH", data, 0x36)
    else:
        raise LauncherError(f"unsupported ELF class in {path}")
    loads, dynamic = [], None
    for index in range(phnum):
        off = phoff + index * phentsize
        p_type = struct.unpack_from("<I", data, off)[0]
        if elf_class == 1:
            p_offset, p_vaddr, p_filesz = struct.unpack_from("<III", data, off + 4)
        else:
            p_offset, p_vaddr, p_filesz = struct.unpack_from("<QQQ", data, off + 8)
        if p_type == 1:
            loads.append((p_vaddr, p_offset, p_filesz))
        elif p_type == 2:
            dynamic = (p_offset, p_filesz)
    if dynamic is None:
        return []

    def file_offset(vaddr: int):
        for base, offset, size in loads:
            if base <= vaddr < base + size:
                return offset + (vaddr - base)
        return None

    entry = 8 if elf_class == 1 else 16
    tag_size = 4 if elf_class == 1 else 8
    needed, strtab = [], None
    end = dynamic[0] + dynamic[1]
    cursor = dynamic[0]
    while cursor + entry <= min(end, len(data)):
        tag = struct.unpack_from("<i" if tag_size == 4 else "<q", data, cursor)[0]
        value = struct.unpack_from("<I" if tag_size == 4 else "<Q", data, cursor + tag_size)[0]
        if tag == 0:
            break
        if tag == 1:
            needed.append(value)
        elif tag == 5:
            strtab = value
        cursor += entry
    if strtab is None:
        return []
    base = file_offset(strtab)
    if base is None:
        return []
    names = []
    for offset in needed:
        start = base + offset
        stop = data.find(b"\x00", start)
        if stop < 0:
            continue
        names.append(data[start:stop].decode("utf-8", "replace"))
    return names


def _ldconfig_command() -> str:
    """Return a trusted ``ldconfig`` from a fixed allowlist.

    The name is never resolved through a caller-controlled PATH, so no
    unexpected program can be run in the launcher's place.
    """
    for candidate in LDCONFIG_CANDIDATES:
        if os.path.exists(candidate):
            return candidate
    return LDCONFIG_CANDIDATES[0]


def _ldconfig_cache() -> dict:
    """Index ``ldconfig -p`` output by SONAME.

    The cache is only read, never rewritten, and no package is installed.  When
    the tool is absent, slow, fails, or prints something unrecognized the result
    stays empty, so the caller keeps reporting the dependency as missing rather
    than silently treating it as satisfied.
    """
    entries: dict = {}
    try:
        completed = subprocess.run([_ldconfig_command(), "-p"], check=False,
                                   text=True, stdout=subprocess.PIPE,
                                   stderr=subprocess.DEVNULL, timeout=LDCONFIG_TIMEOUT)
    except (OSError, subprocess.SubprocessError):
        return entries
    if completed.returncode != 0 or not isinstance(completed.stdout, str):
        return entries
    for line in completed.stdout.splitlines():
        match = CACHE_LINE.match(line)
        if match is None:
            continue
        entries.setdefault(match.group("name"), []).append(
            (match.group("architecture"), match.group("path")))
    return entries


def _cache_library(name: str, entries: dict) -> pathlib.Path | None:
    """Return an existing 32-bit cached path for ``name``, or None.

    A cache line alone is never proof: the file it names must still exist on
    disk, and only the 32-bit (``libc6``) architecture may stand in for the
    32-bit GUI.  64-bit-only entries are ignored.
    """
    for architecture, path in entries.get(name, ()):
        tokens = [token.strip() for token in architecture.split(",")]
        if CACHE_32BIT_ARCH not in tokens:
            continue
        if any(marker in tokens for marker in CACHE_64BIT_ARCH_MARKERS):
            continue
        candidate = pathlib.Path(path)
        if candidate.exists():
            return candidate
    return None


def missing_dependencies(bridge: pathlib.Path, product: pathlib.Path,
                         tool: str = DEFAULT_TOOL) -> list:
    tool = require_tool(tool)
    search = [bridge, product / "lib/client", product / "lib/server"]
    search.extend(pathlib.Path(part) for part in LEGACY_LIBRARY_DIRS)
    search.extend([pathlib.Path("/lib"), pathlib.Path("/usr/lib"),
                   pathlib.Path("/lib64"), pathlib.Path("/usr/lib64")])
    cache = None
    missing = []
    for loader in LOADER_CANDIDATES:
        if pathlib.Path(loader).exists():
            break
    else:
        missing.append("32-bit ELF loader (looked for " + ", ".join(LOADER_CANDIDATES) + ")")
    subjects = [tool_executable(product, tool),
                bridge / "libiiimcf.so.3", bridge / "libiiimp.so.1",
                bridge / "propertyaux-launcher"]
    for subject in subjects:
        if not subject.exists():
            missing.append(f"{subject} (missing)")
            continue
        try:
            needed = _elf_needed(subject)
        except (LauncherError, OSError) as exc:
            missing.append(f"{subject} ({exc})")
            continue
        for name in needed:
            if any((directory / name).exists() for directory in search):
                continue
            # Fall back to the distro's read-only loader cache so a private
            # prefix registered with ldconfig is honored.  Only 32-bit libc6
            # entries count and the cached path must really exist.
            if cache is None:
                cache = _ldconfig_cache()
            if _cache_library(name, cache) is not None:
                continue
            missing.append(f"{subject} needs {name}")
    return missing


def run_check(bridge: pathlib.Path, product: pathlib.Path,
              tool: str = DEFAULT_TOOL) -> int:
    missing = missing_dependencies(bridge, product, tool)
    if not missing:
        print(f"installed {TOOLS[require_tool(tool)]} prerequisites satisfied")
        return 0
    print(f"installed {TOOLS[require_tool(tool)]} prerequisites are missing:", file=sys.stderr)
    for item in missing:
        print(f"  - {item}", file=sys.stderr)
    print("no package is installed automatically; install the 32-bit runtime "
          "libraries for the target distribution", file=sys.stderr)
    return 1


class LaunchLock:
    """One ATOK product GUI at a time; the lock file is created but never removed.

    While the lock is held, the holder records a bounded, printable identity
    (its own pid, the product tool it launched, the owner process it follows
    and the start time) inside the private 0600 lock file.  A later launch that
    the kernel refuses *because a live process still holds the ``flock``* can
    then name the active tool/process instead of emitting a bare, misleading
    message.  The recorded text is never itself treated as proof of a holder:
    only a real failed ``flock`` reports one, and an empty lock file is never
    described as a holder.

    Because the metadata write truncates and rewrites the file, a lock file that
    is hardlinked to any other same-UID file is refused outright (before the
    ``flock`` and before any write) so unrelated private data is never clobbered.
    """

    def __init__(self, directory: pathlib.Path, identity: dict | None = None):
        self.path = directory / LOCK_NAME
        self.identity = identity or {}
        self.fd = -1

    def __enter__(self):
        flags = os.O_CREAT | os.O_RDWR | getattr(os, "O_NOFOLLOW", 0)
        try:
            self.fd = os.open(self.path, flags, 0o600)
        except OSError as exc:
            raise LauncherError(f"cannot open settings lock: {exc}") from exc
        info = os.fstat(self.fd)
        if not stat.S_ISREG(info.st_mode) or info.st_uid != os.getuid() or info.st_mode & 0o077:
            os.close(self.fd)
            self.fd = -1
            raise LauncherError("settings lock is not a private same-UID file")
        if info.st_nlink != 1:
            # Writing bounded holder metadata truncates the file; a hardlink to
            # another private file must never be truncated, so refuse and leave
            # every link untouched.
            os.close(self.fd)
            self.fd = -1
            raise LauncherError(
                "settings lock is hardlinked to another private file; refusing to "
                "write holder metadata into it")
        try:
            fcntl.flock(self.fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as exc:
            holder = self._read_holder()
            os.close(self.fd)
            self.fd = -1
            detail = f": {holder}" if holder else " (the holder did not record its identity)"
            raise LauncherError(
                "another ATOK settings GUI is already active" + detail) from exc
        self._record_identity()
        return self

    def _read_holder(self) -> str:
        """Sanitised holder text recorded in the lock file (diagnostics only)."""
        try:
            os.lseek(self.fd, 0, os.SEEK_SET)
            raw = os.read(self.fd, 512).decode("utf-8", "replace")
        except OSError:
            return ""
        printable = "".join(ch for ch in raw if ch.isprintable() and ch not in "\r\n\t")
        return printable.strip()

    def _record_identity(self) -> None:
        """Write this holder's identity into the held private lock file."""
        fields = []
        for key in ("pid", "tool", "owner_pid", "started"):
            value = self.identity.get(key)
            if value is None:
                continue
            text = "".join(ch if (ch.isalnum() or ch in "-_.:+") else "_"
                           for ch in str(value))
            if text:
                fields.append(f"{key}={text}")
        if not fields:
            return
        line = " ".join(fields).encode("utf-8")[:1023] + b"\n"
        try:
            os.lseek(self.fd, 0, os.SEEK_SET)
            os.ftruncate(self.fd, 0)
            os.write(self.fd, line)
            os.fsync(self.fd)
        except OSError:
            # Metadata is only a diagnostic aid; never fail a valid launch.
            pass

    def __exit__(self, *_exc):
        if self.fd >= 0:
            os.close(self.fd)
            self.fd = -1
        return False


def require_private_state_directory(path: pathlib.Path, what: str) -> bool:
    """Return True for an existing private directory; None -> missing.

    A pre-existing symlink, a foreign owner, or a group/other-accessible mode is
    refused so a swapped-in link can never redirect the private GUI state.
    """
    try:
        info = path.lstat()
    except FileNotFoundError:
        return False
    if stat.S_ISLNK(info.st_mode) or not stat.S_ISDIR(info.st_mode):
        raise LauncherError(f"{what} must be a real directory: {path}")
    if info.st_uid != os.getuid():
        raise LauncherError(f"{what} must be owned by this user: {path}")
    if info.st_mode & 0o077:
        raise LauncherError(f"{what} must be private (0700): {path}")
    return True


def prepare_private_home(home: pathlib.Path) -> None:
    """Create the private GUI home one level at a time, mode 0700.

    Every level is validated before anything is created, so an existing home
    that is unsafe is refused before any child directory is written, and a
    symlinked .config/.local/share/runtime is refused as well.  Re-running on an
    acceptable home simply reuses it.  ``--dry-run`` never calls this.
    """
    levels = (home, home / ".config", home / ".cache", home / ".local",
              home / ".local/share", home / "runtime")
    missing = []
    for directory in levels:
        if not require_private_state_directory(directory, "private GUI home"):
            missing.append(directory)
    for directory in missing:
        try:
            os.mkdir(directory, 0o700)
        except FileExistsError:
            pass
        else:
            os.chmod(directory, 0o700)
        require_private_state_directory(directory, "private GUI home")


def spawn(bridge: pathlib.Path, product: pathlib.Path, argv: list, environment: dict,
          owner_pid: int, owner_identity, tool: str = DEFAULT_TOOL,
          lock_held: bool = False) -> int:
    lock_directory = require_private_directory(pathlib.Path(
        environment["ATOK_AUX_SOCKET"]).parent, "socket parent")
    stopping = {"value": False}

    def forward(_signum, _frame):
        stopping["value"] = True

    identity = {"pid": os.getpid(), "tool": TOOLS.get(tool, tool),
                "owner_pid": owner_pid,
                "started": time.strftime("%Y-%m-%dT%H:%M:%S%z", time.localtime())}
    with (contextlib.nullcontext() if lock_held else LaunchLock(lock_directory, identity)):
        prepare_private_home(pathlib.Path(environment["HOME"]))
        signal.signal(signal.SIGTERM, forward)
        signal.signal(signal.SIGINT, forward)
        process = subprocess.Popen(argv, env=environment)
        try:
            while True:
                if process.poll() is not None:
                    return process.returncode
                if stopping["value"] or not owner_alive(owner_pid, owner_identity):
                    process.terminate()
                    try:
                        process.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait()
                    return 0 if stopping["value"] else 1
                time.sleep(0.5)
        except KeyboardInterrupt:
            process.terminate()
            process.wait()
            return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--socket", type=pathlib.Path,
                        help="Fcitx AuxService endpoint for this GUI")
    parser.add_argument("--owner-pid", type=int,
                        help="owning process that this GUI must follow")
    parser.add_argument("--tool", choices=tuple(TOOLS), default=DEFAULT_TOOL,
                        help="installed product GUI to launch (default: propertyaux)")
    parser.add_argument("--dry-run", action="store_true",
                        help="print the planned argv and environment as JSON")
    parser.add_argument("--read-only", action="store_true",
                        help="never allow the GUI to save settings")
    parser.add_argument("--check", action="store_true",
                        help="report missing 32-bit loader and runtime libraries")
    arguments = parser.parse_args()

    if os.geteuid() == 0:
        print("atokx3-tool.py refuses to run as root", file=sys.stderr)
        return 1
    try:
        tool = require_tool(arguments.tool)
        if tool == TOOL_DICUT and arguments.read_only:
            raise LauncherError(
                "DicUT is not a read-only dictionary tool; "
                "--tool dicut cannot be combined with --read-only")
        layout = load_layout(script_directory())
        bridge = layout["bridge_dir"]
        product = layout["product_root"]
        require_directory(bridge, "bridge directory")
        require_directory(product, "product root")
        require_installed_file(bridge / "propertyaux-launcher", "bridge launcher", True)
        require_installed_file(bridge / "libiiimcf.so.3", "bridge shim")
        require_installed_file(bridge / "libiiimp.so.1", "bridge protocol library")
        # Apply the launch-time executable safety checks before --check as well;
        # dependency inspection must never follow a symlink or unsafe file.
        require_installed_file(tool_executable(product, tool),
                               f"{TOOLS[tool]} product GUI", True)
        if arguments.check:
            return run_check(bridge, product, tool)
        endpoint = arguments.socket or default_endpoint()
        owner_pid = arguments.owner_pid if arguments.owner_pid is not None else os.getppid()
        owner_identity = validate_owner(owner_pid)
        environment = build_environment(bridge, product, endpoint, arguments.read_only, tool)
        argv = build_argv(bridge, product, tool)
        if arguments.dry_run:
            validate_endpoint(endpoint, owner_pid)
            print(json.dumps({"argv": argv, "env": environment}, sort_keys=True))
            return 0
        missing = missing_dependencies(bridge, product, tool)
        if missing:
            return run_check(bridge, product, tool)
        lock_directory = require_private_directory(endpoint.parent, "socket parent")
        identity = {"pid": os.getpid(), "tool": TOOLS[tool],
                    "owner_pid": owner_pid,
                    "started": time.strftime("%Y-%m-%dT%H:%M:%S%z", time.localtime())}
        with LaunchLock(lock_directory, identity):
            validate_endpoint(endpoint, owner_pid)
            return spawn(bridge, product, argv, environment, owner_pid,
                         owner_identity, tool, lock_held=True)
    except LauncherError as error:
        print(f"atokx3-tool.py: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
