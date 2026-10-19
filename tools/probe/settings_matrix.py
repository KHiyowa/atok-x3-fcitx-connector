#!/usr/bin/env python3
"""Plan isolated settings probe cases and classify their observations.

This module contains only pure functions and synthetic contracts. It never
launches the product, opens a worker, or touches a schema/store. The runner
that actually talks to a backend lives elsewhere (``run_settings_matrix.py``).

Terminology and safety rules
----------------------------

``plan_cases(items)`` keeps **every** input identity in order, even when an
item cannot be probed. A row is only given ``candidates`` (scalar enum display
labels) when all of the following hold:

* the wire codec is a scalar enum codec (``2`` or ``10``);
* an explicit non-empty enum exists (labels are never synthesized from
  ``min``/``max``/``width`` and blobs are never turned into writable values);
* the enum labels *and* stored values are mutually distinct (otherwise
  ``ValueError`` is raised, mirroring fail-closed schema validation);
* the item does not share a wire identity with another input item and is not
  flagged ``wire_identity_ambiguous``. Wire aliases are computed across the
  whole input list so two rows that address the same ``(section, key)`` are
  both skipped rather than silently joined or written.

Items with unknown codecs, blobs or alias ambiguity are retained as rows with
an explicit ``skip_reason``. Nothing is ever inferred writable from a range.

``classify_case(observation)`` reports three independent axes:

* ``persistence`` -- the save actually survived. It is ``passed`` only when a
  changed target differs from the baseline, a real ``save_ack`` was observed,
  and the ``readback``, ``reopened`` (a fresh GUI-role context query) and
  ``restarted`` (a genuinely new worker) values all match the target. A stage
  that is present and mismatched yields ``failed`` plus ``failed_phase``; a
  stage that was never observed yields ``unverified``. Missing observations
  are never filled in.
* ``effect`` -- ``passed``/``failed`` from an explicit
  ``behavior_expected``/``behavior_observed`` pair, else ``unverified``.
* ``gui`` -- ``passed``/``failed`` from an explicit
  ``gui_expected``/``gui_observed`` pair, else ``unverified``. Only these keys
  (documented here as the GUI evidence keys) count as actual GUI observation;
  persistence, readback, reopen or restart never imply GUI or behavior
  success.

The module is import-safe and has an optional read-only CLI. Neither path runs
the product.
"""
import argparse
import json
import pathlib
import sys

# Codecs 2 and 10 are the codecs with explicit scalar enum choices in the
# normalized schema. Everything else, including blobs and still-unknown
# codecs, is read/observed but never mutated.
SCALAR_ENUM_CODECS = frozenset({2, 10})

# Explicit keys that alone may evidence actual GUI behavior. Documented so that
# persistence evidence can never be mistaken for a GUI or effect success.
GUI_EVIDENCE_KEYS = ('gui_expected', 'gui_observed')

# Phases of a persistence test, in the order the runner observes them. A phase
# that is present and mismatched fails; a missing phase leaves the result
# unverified because later stages cannot vouch for an earlier save.
PERSISTENCE_PHASES = (
    ('readback', 'readback'),
    ('reopened', 'reopen'),
    ('restarted', 'restart'),
)


def _wire_identity(item):
    """Wire identity shared by items that address the same stored value."""
    return (item.get('section'), item.get('key'))


def _normalized_enum(item):
    """Return ``[(value, label), ...]`` or raise ``ValueError`` when malformed."""
    raw = item.get('enum')
    if raw is None:
        return []
    if not isinstance(raw, list):
        raise ValueError('enum must be a list')
    entries = []
    for choice in raw:
        if not isinstance(choice, dict):
            raise ValueError('invalid enum choice')
        value = choice.get('value')
        label = choice.get('label')
        if not isinstance(value, int) or isinstance(value, bool):
            raise ValueError('invalid enum value')
        if not isinstance(label, str) or not label:
            raise ValueError('invalid enum label')
        entries.append((value, label))
    values = [value for value, _ in entries]
    labels = [label for _, label in entries]
    if len(set(values)) != len(values) or len(set(labels)) != len(labels):
        raise ValueError('duplicate enum choice')
    return entries


def plan_cases(items):
    """Return one planning row per input item, preserving identity and order.

    Each row is a dict with ``id``, ``section``, ``key``, ``codec``,
    ``candidates`` (scalar enum labels or ``[]``), ``skip_reason`` (a non-empty
    string when no case can be probed, else ``None``) and ``probeable``.
    """
    items = list(items)
    identity_counts = {}
    for item in items:
        identity = _wire_identity(item)
        identity_counts[identity] = identity_counts.get(identity, 0) + 1

    rows = []
    for item in items:
        codec = item.get('codec')
        entries = _normalized_enum(item)
        aliased = bool(item.get('wire_identity_ambiguous'))
        if identity_counts.get(_wire_identity(item), 0) > 1:
            aliased = True

        row = {
            'id': item.get('id'),
            'section': item.get('section'),
            'key': item.get('key'),
            'codec': codec,
            'candidates': [],
            'skip_reason': None,
            'probeable': False,
        }

        if not item.get('section') or not item.get('key'):
            row['skip_reason'] = 'sectionless item has no wire identity'
        elif codec not in SCALAR_ENUM_CODECS:
            row['skip_reason'] = (
                'codec %r is not a scalar enum codec; refusing to infer '
                'writability from min/max' % (codec,))
        elif not entries:
            row['skip_reason'] = 'no explicit scalar enum labels to probe'
        elif aliased:
            row['skip_reason'] = (
                'wire identity is shared or ambiguous; aliases are not joined '
                'or written')
        else:
            row['candidates'] = [label for _, label in entries]
            row['probeable'] = True

        rows.append(row)
    return rows


def _classify_matched_pair(observation, expected_key, observed_key):
    """Independent passed/failed/unverified for an expected/observed pair."""
    expected = observation.get(expected_key)
    observed = observation.get(observed_key)
    if expected is None or observed is None:
        return 'unverified'
    return 'passed' if expected == observed else 'failed'


def classify_persistence(observation):
    """Return ``(state, failed_phase)`` for the persistence axis."""
    target = observation.get('target')
    baseline = observation.get('baseline')
    if target is None or baseline is None:
        return 'unverified', None
    if target == baseline:
        # No change was requested: this cannot be a valid change test.
        return 'unverified', None
    if 'save_ack' not in observation:
        return 'unverified', None
    if not observation.get('save_ack'):
        # An observed refusal is a failure at the save stage; absence of the
        # key above is merely unverified.
        return 'failed', 'save'
    for key, phase in PERSISTENCE_PHASES:
        if key not in observation or observation.get(key) is None:
            return 'unverified', None
        if observation.get(key) != target:
            return 'failed', phase
    return 'passed', None


def classify_case(observation):
    """Classify one observation into independent persistence/effect/gui axes.

    See the module docstring for the exact semantics of each axis. Missing
    evidence is reported as ``unverified``; observed mismatches are reported as
    ``failed`` together with ``failed_phase`` for the persistence axis.
    """
    observation = dict(observation or {})
    persistence, failed_phase = classify_persistence(observation)

    effect = _classify_matched_pair(
        observation, 'behavior_expected', 'behavior_observed')
    gui = _classify_matched_pair(
        observation, *GUI_EVIDENCE_KEYS)

    return {
        'persistence': persistence,
        'effect': effect,
        'gui': gui,
        'failed_phase': failed_phase,
    }


def _load_json(path):
    with pathlib.Path(path).open(encoding='utf-8') as handle:
        return json.load(handle)


def _main(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest='command', required=True)

    plan = sub.add_parser('plan', help='plan cases from a JSON inventory')
    plan.add_argument('inventory', type=pathlib.Path,
                      help='JSON list of items, or {"items": [...]}')

    classify = sub.add_parser('classify', help='classify a JSON observation')
    classify.add_argument('observation', type=pathlib.Path)

    args = parser.parse_args(argv)
    if args.command == 'plan':
        document = _load_json(args.inventory)
        items = document.get('items', []) if isinstance(document, dict) else document
        rows = plan_cases(items)
        json.dump(rows, sys.stdout, ensure_ascii=False, indent=2)
        sys.stdout.write('\n')
    else:
        result = classify_case(_load_json(args.observation))
        json.dump(result, sys.stdout, ensure_ascii=False, indent=2)
        sys.stdout.write('\n')
    return 0


if __name__ == '__main__':
    raise SystemExit(_main(sys.argv[1:]))
