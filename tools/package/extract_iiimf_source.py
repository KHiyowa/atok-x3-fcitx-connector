#!/usr/bin/env python3
"""Safely extract the IIIMF headers and helper C sources needed to build worker."""
import pathlib
import shutil
import sys
import tarfile
import tempfile


def safe_name(name):
    path = pathlib.PurePosixPath(name)
    if str(path) == ".":
        return True
    return not path.is_absolute() and all(part not in ("", ".", "..") for part in path.parts)


def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: extract_iiimf_source.py CD_SOURCE_ARCHIVE NEW_EMPTY_DESTINATION")
    source = pathlib.Path(sys.argv[1]).resolve(strict=True)
    destination_arg = pathlib.Path(sys.argv[2]).expanduser()
    if destination_arg.exists() or destination_arg.is_symlink():
        raise ValueError("destination must be new")
    destination = destination_arg.absolute()
    destination.mkdir(parents=True)
    with tempfile.TemporaryDirectory(prefix="atok-iiimf-archive-") as temp:
        nested = pathlib.Path(temp) / "iiimf-source.tar.gz"
        with tarfile.open(source, "r:gz") as outer:
            candidates = [m for m in outer.getmembers()
                          if pathlib.PurePosixPath(m.name).name == "iiimf-trunk_r3104.tar.gz"]
            if len(candidates) != 1 or not candidates[0].isfile():
                raise ValueError("expected exactly one regular iiimf-trunk_r3104.tar.gz member")
            stream = outer.extractfile(candidates[0])
            if stream is None:
                raise ValueError("cannot read nested IIIMF source archive")
            with stream, nested.open("wb") as output:
                shutil.copyfileobj(stream, output)
        with tarfile.open(nested, "r:gz") as archive:
            members = archive.getmembers()
            for member in members:
                if not safe_name(member.name):
                    raise ValueError(f"unsafe source archive member: {member.name}")
                name = pathlib.PurePosixPath(member.name)
                parts = name.parts[1:] if name.parts and name.parts[0] == "." else name.parts
                if not parts and member.isdir():
                    continue
                if not parts or parts[0] != "trunk":
                    raise ValueError(f"unexpected source archive root: {member.name}")
                if not (member.isdir() or member.isfile()):
                    raise ValueError(f"link or special file rejected: {member.name}")
            for member in members:
                name = pathlib.PurePosixPath(member.name)
                parts = name.parts[1:] if name.parts and name.parts[0] == "." else name.parts
                relative = pathlib.Path(*parts)
                target = destination / relative
                if member.isdir():
                    target.mkdir(parents=True, exist_ok=True)
                else:
                    target.parent.mkdir(parents=True, exist_ok=True)
                    stream = archive.extractfile(member)
                    if stream is None:
                        raise ValueError(f"cannot read source member: {member.name}")
                    with stream, target.open("xb") as output:
                        shutil.copyfileobj(stream, output)
    print(f"PASS extracted validated IIIMF source tree to {destination}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, tarfile.TarError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        raise SystemExit(2)
