#!/usr/bin/env python3
"""Copy SunIMSubr.c into the build tree and remove its invalid early free."""
import pathlib
import sys


BUG = (
    b"        free(s->PreEditTextInfo.text->feedback);\n"
    b"        for (i = 0; i < s->PreEditTextBufferSize; i++) {\n"
)
FIX = b"        for (i = 0; i < s->PreEditTextBufferSize; i++) {\n"


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: prepare_iiimf_sunimsubr_overlay.py SOURCE DEST", file=sys.stderr)
        return 2
    source = pathlib.Path(sys.argv[1])
    destination = pathlib.Path(sys.argv[2])
    if source.resolve() == destination.resolve():
        print("source and overlay destination must differ", file=sys.stderr)
        return 2
    original = source.read_bytes()
    if original.count(BUG) != 1:
        print("expected exactly one known SunIMSubr.c caret-free sequence", file=sys.stderr)
        return 1
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_bytes(original.replace(BUG, FIX, 1))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
