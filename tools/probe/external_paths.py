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


def test_image():
    return os.environ.get("ATOK_TEST_IMAGE", "python:3.11-slim")


def test_library_mounts():
    """Legacy host libraries, or libraries installed in the selected test image."""
    setting = os.environ.get("ATOK_TEST_CONTAINER_LIBS", "0")
    if setting not in ("0", "1"):
        raise SystemExit("ATOK_TEST_CONTAINER_LIBS must be 0 or 1")
    if setting == "1":
        return []
    return ["--mount", "type=bind,source=/lib32,target=/lib32,readonly",
            "--mount", "type=bind,source=/usr/lib32,target=/usr/lib32,readonly"]
