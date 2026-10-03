"""Product assets always live outside the source repository (also after symlinks)."""
import os
import pathlib

REPOSITORY = pathlib.Path(__file__).resolve().parents[2]


def outside(path):
    path = pathlib.Path(path).expanduser().resolve()
    if path == REPOSITORY or REPOSITORY in path.parents:
        raise SystemExit(f"External assets must not be inside the repository: {path}")
    return path


def assets():
    value = os.environ.get("ATOK_EXTERNAL_DIR")
    if not value:
        raise SystemExit("Set ATOK_EXTERNAL_DIR to the external extracted investigation tree")
    return outside(value)


def runtime():
    return outside(os.environ.get("ATOK_RUNTIME_DIR", str(assets() / "connector-runtime")))
