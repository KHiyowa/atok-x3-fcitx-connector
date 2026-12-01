#!/usr/bin/env python3
import pathlib
import sys
import tempfile

from tools.prepare_iiimf_sunimsubr_overlay import BUG, FIX


def main() -> int:
    if len(sys.argv) != 2:
        raise SystemExit("usage: test_iiimf_sunimsubr_overlay.py SOURCE")
    source = pathlib.Path(sys.argv[1])
    before = source.read_bytes()
    assert before.count(BUG) == 1
    with tempfile.TemporaryDirectory() as temp:
        overlay = pathlib.Path(temp) / "SunIMSubr.c"
        # Exercise the same strict production transform and leave the source untouched.
        from tools.prepare_iiimf_sunimsubr_overlay import main as transform
        old_argv = sys.argv
        try:
            sys.argv = ["prepare", str(source), str(overlay)]
            assert transform() == 0
        finally:
            sys.argv = old_argv
        result = overlay.read_bytes()
        assert result == before.replace(BUG, FIX, 1)
        assert result.count(BUG) == 0
        assert b"        free(s->PreEditTextInfo.text->feedback);\n" in result
    assert source.read_bytes() == before
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
