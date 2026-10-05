#!/usr/bin/env python3
"""Inspect synthetic Escape via IPC; fresh real LE store for each case."""
from check_worker import ROOT, worker, Client, integers, CREATE, FOCUS, STATE, STOP, COMMIT, FORWARD, passed


def run():
    for name, word, spaces in (
        ('empty', '', 0), ('roman', 'k', 0), ('reading', 'kanji', 0),
        ('converted', 'kanji', 1), ('lookup', 'kanji', 2),
        ('segments', 'watashihanihongowonyuuryokushimasu', 2),
    ):
        with worker('internal-escape-' + name) as path, (ROOT / f'build/ipc/internal-escape-{name}-transcript.log').open('w', encoding='utf-8') as trace:
            c = Client(path, transcript=trace)
            try:
                c.request(CREATE, 1)
                c.request(FOCUS, 1, integers(1))
                c.type(1, word)
                for _ in range(spaces):
                    c.key(1, 32, 32)
                before = dict(c.states[1])
                events = c.key(1, 27, 0xff1b)
                assert not any(kind == COMMIT for kind, _, _ in events), (name, events)
                forwards = [value for kind, _, value in events if kind == FORWARD]
                if word:
                    assert before['preedit'], (name, before)
                    assert not forwards, (name, forwards)
                else:
                    assert forwards == [(27, 0xff1b, 0)], (name, forwards)
                c.request(STATE, 1)
                assert not c.states[1]['preedit'] and not c.states[1]['visible'], (name, c.states[1])
                # A second Esc on already empty state must be observed separately.
                repeated = c.key(1, 27, 0xff1b)
                assert not any(kind == COMMIT for kind, _, _ in repeated), (name, repeated)
                repeated_forwards = [value for kind, _, value in repeated if kind == FORWARD]
                assert repeated_forwards == [(27, 0xff1b, 0)], (name, repeated_forwards)
                c.type(1, 'hashi')
                c.key(1, 32, 32)
                expected = c.states[1]['preedit']
                assert expected, (name, c.states[1])
                commits = [value for kind, _, value in c.key(1, 10, 10) if kind == COMMIT]
                assert commits == [expected], (name, commits, expected)
                assert not c.states[1]['preedit']
                c.request(STOP)
                passed(f'internal Escape {name}: first_forward={forwards!r} repeat_forward={repeated_forwards!r}; empty STATE; reinput commit={expected!r}')
            finally:
                c.close()


if __name__ == '__main__':
    run()
