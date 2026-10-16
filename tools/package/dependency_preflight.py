#!/usr/bin/env python3
"""Conservative checks for the 32-bit GTK2 GUI runtime; never execute vendor code."""
import pathlib
import subprocess


REQUIRED_32BIT = (
    "libgtk-x11-2.0.so.0", "libgdk-x11-2.0.so.0", "libX11.so.6",
    "libpangox-1.0.so.0", "libpango-1.0.so.0", "libgobject-2.0.so.0",
    "libglib-2.0.so.0",
)


def missing_runtime(root=pathlib.Path("/")):
    """Return actionable missing-runtime diagnostics without ldd or product execution."""
    root = pathlib.Path(root)
    missing = []
    loader_candidates = (root / "lib/ld-linux.so.2", root / "lib32/ld-linux.so.2",
                         root / "lib/i386-linux-gnu/ld-linux.so.2")
    if not any(path.is_file() for path in loader_candidates):
        missing.append("32-bit ELF loader (lib/ld-linux.so.2; install the distro's i386 libc runtime)")
    if root != pathlib.Path("/"):
        return missing
    try:
        result = subprocess.run(["ldconfig", "-p"], check=False, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    except OSError:
        missing.append("ldconfig (install the distro's libc-bin package to inspect runtime availability)")
        return missing
    if result.returncode:
        missing.append("ldconfig cache (refresh using the distro's approved package-management procedure)")
        return missing
    lines = result.stdout.splitlines()
    for library in REQUIRED_32BIT:
        matching = [line for line in lines if library in line]
        # Debian multiarch identifies i386 entries by path; other supported
        # distributions may use /lib32 or /usr/lib32.
        if not any(("i386-linux-gnu" in line or "/lib32/" in line or "/usr/lib32/" in line)
                   for line in matching):
            package = "libgtk2.0-0:i386" if library.startswith(("libgtk", "libgdk")) else "the matching i386 GTK2/X11/Pango runtime package"
            missing.append(f"32-bit {library} (install {package}; legacy PangoX may require a separately licensed runtime)")
    return missing


def require_runtime(root=pathlib.Path("/")):
    missing = missing_runtime(root)
    if missing:
        raise ValueError("GTK2 runtime preflight failed; no files were written:\n  - " +
                         "\n  - ".join(missing))
