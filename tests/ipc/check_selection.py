#!/usr/bin/env python3
"""Replay 23 applicable selection/state cases over IPC with fresh stores.

The probe's RESET no-op case is deliberately excluded: v1 has no reset API.
"""
from check_worker import ROOT, worker, Client, integers, CREATE, FOCUS, KEY, LOOKUP, STOP, commit_text, passed

CASES = [
    ("kanji-digit1", "kanji", "SPACE,SPACE,1", ["感じ"]),
    ("kanji-digit3", "kanji", "SPACE,SPACE,3", ["幹事"]),
    ("hashi-up", "hashi", "SPACE,SPACE,UPSYM,ENTER", ["橋"]),
    ("hashi-cycle", "hashi", "SPACE,SPACE,SPACE,ENTER", ["箸"]),
    ("select3", "kanji", "SPACE,SPACE,AUXSELECT3,ENTER", ["幹事"]),
    ("select10", "kanji", "SPACE,SPACE,AUXSELECT10,ENTER", ["完二"]),
    ("toggle", "kanji", "SPACE,SPACE,AUXSELECT3,AUXSELECT1,AUXSELECT2,ENTER", ["漢字"]),
    ("commit3", "kanji", "SPACE,SPACE,AUXCOMMIT3,AUXSELECT1", ["幹事"]),
    ("range", "kanji", "SPACE,SPACE,AUXSELECT999,ENTER", ["漢字"]),
    ("nihongo-cache", "nihongo", "SPACE,SPACE,AUXSELECT1,ENTER", ["にほんご"]),
    ("nihongo-reading", "nihongo", "SPACE,SPACE,SPACE,ENTER", ["にほんご"]),
    ("nihongo-return", "nihongo", "SPACE,SPACE,SPACE,SPACE,ENTER", ["日本語"]),
    ("escape", "kanji", "SPACE,SPACE,ESC,AUXSELECT3,ENTER", []),
    ("escape-newword", "kanji", "SPACE,SPACE,ESC,AUXSELECT3,TYPE:hashi,SPACE,SPACE,AUXSELECT3,ENTER", ["箸"]),
    ("refocus", "kanji", "SPACE,SPACE,UNFOCUS,AUXSELECT3,FOCUS,AUXSELECT3,ENTER", ["幹事"]),
    ("repeat", "kanji", "SPACE,SPACE,AUXCOMMIT3,TYPE:hashi,SPACE,SPACE,AUXCOMMIT3,TYPE:kanji,SPACE,SPACE,AUXCOMMIT1", ["幹事", "箸", "幹事"]),
    ("next", "kanji", "SPACE,SPACE,AUXNEXT,ENTER", ["幹事"]),
    ("prev", "kanji", "SPACE,SPACE,AUXPREV,ENTER", ["感じ"]),
    ("page-next", "kanji", "SPACE,SPACE,AUXPAGEDOWN,1", ["完二"]),
    ("page-prev", "kanji", "SPACE,SPACE,AUXSELECT10,AUXPAGEUP,1", ["感じ"]),
    ("page-wrap", "kanji", "SPACE,SPACE,AUXPAGEUP,AUXPAGEDOWN,1", ["感じ"]),
    ("last-page", "kanji", "SPACE,SPACE,AUXPAGEUP,AUXCOMMIT39", ["観じ"]),
    ("page-hidden", "kanji", "SPACE,SPACE,UNFOCUS,AUXPAGEDOWN,FOCUS,AUXPAGEDOWN,1", ["完二"]),
]


def run():
    for name, word, sequence, expected in CASES:
        with worker("selection-" + name) as path, (ROOT / f"build/ipc/selection-{name}-transcript.log").open("w", encoding="utf-8") as trace:
            c = Client(path, transcript=trace)
            try:
                c.request(CREATE, 1)
                c.request(FOCUS, 1, integers(1))
                c.type(1, word)
                commits = []
                for token in sequence.split(","):
                    events = []
                    if token.startswith("TYPE:"):
                        c.type(1, token[5:])
                    elif token in ("FOCUS", "UNFOCUS"):
                        c.request(FOCUS, 1, integers(int(token == "FOCUS")))
                    elif token.startswith(("AUXSELECT", "AUXCOMMIT")):
                        action = 2 if token.startswith("AUXSELECT") else 1
                        ordinal = int(token[9:])
                        state = c.states[1]
                        rejected = not state["visible"] or not 1 <= ordinal <= state["total"]
                        events = c.request(LOOKUP, 1, integers(action, ordinal), expected_error=3 if rejected else 0)
                    elif token.startswith("AUX"):
                        action = {"AUXNEXT": 4, "AUXPREV": 5, "AUXPAGEDOWN": 6, "AUXPAGEUP": 7}[token]
                        events = c.request(LOOKUP, 1, integers(action, 0), expected_error=0 if c.states[1]["visible"] else 3)
                    else:
                        code, char = {"SPACE": (32, 32), "ENTER": (10, 10), "ESC": (27, 0xff1b), "UPSYM": (0x26, 0xff52)}.get(token, (ord(token[0]), ord(token[0])))
                        events = c.key(1, code, char)
                    commits.extend(value for sid, value in commit_text(events))
                assert commits == expected, (name, commits, expected)
                c.request(STOP)
            finally:
                c.close()
        passed(f"IPC selection {name}: {commits!r}")
    passed("23/23 applicable selection/state cases over IPC (RESET API intentionally absent)")


if __name__ == "__main__":
    from check_worker import ROOT, lines
    try:
        run()
    finally:
        (ROOT / "build/ipc/selection-results.log").write_text("\n".join(lines) + "\n", encoding="utf-8")
