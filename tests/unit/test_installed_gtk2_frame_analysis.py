import importlib.util
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    'run_installed_gtk2', ROOT / 'tools/probe/run_installed_gtk2.py')
runner = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(runner)


def aux_frame(direction, kind, request, session, command, strings):
    return {
        'direction': direction, 'type': kind, 'request': request, 'session': session,
        'aux': {'index': 4, 'ints': [6, 0, command, 7, 1, 0], 'strings': strings},
    }


class InstalledGtk2FrameAnalysisTests(unittest.TestCase):
    def test_reopened_gui_mode_get_is_both_after_mode_and_readback(self):
        events = [
            {'direction': 'client_to_worker', 'type': 1, 'request': 1, 'session': 1},
            {'direction': 'client_to_worker', 'type': 15, 'request': 2, 'session': 2},
            aux_frame('worker_to_client', 106, 3, 1, runner.MODE_GET_REPLY,
                      ['入力・変換', '漢字入力モード', 'Ｒ漢']),
            aux_frame('client_to_worker', 11, 4, 2, runner.SAVE_REQUEST,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
            aux_frame('worker_to_client', 106, 4, 2, runner.SAVE_REPLY,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
            {'direction': 'client_to_worker', 'type': 15, 'request': 5, 'session': 3},
            aux_frame('worker_to_client', 106, 6, 3, runner.MODE_GET_REPLY,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
        ]

        result = runner.analyze_frames(events)

        self.assertEqual(result['input_mode_before'], 'Ｒ漢')
        self.assertEqual(result['input_mode_after'], 'カナ漢')
        self.assertEqual(result['input_mode_readback'], 'カナ漢')
        self.assertEqual(result['input_mode_after_source'],
                         'reopened_gui_session_post_save_readback')
        # The reopened GUI reply must never be copied into the ordinary-session
        # engine readback field.
        self.assertIsNone(result['engine_input_mode_readback'])

    def test_editing_session_post_save_reply_is_never_a_readback(self):
        # The editing session (created before the save) keeps polling the same
        # in-memory mode.  That old, separate reply must not be mistaken for a
        # persisted readback.
        events = [
            {'direction': 'client_to_worker', 'type': 1, 'request': 1, 'session': 1},
            {'direction': 'client_to_worker', 'type': 15, 'request': 2, 'session': 2},
            aux_frame('worker_to_client', 106, 3, 2, runner.MODE_GET_REPLY,
                      ['入力・変換', '漢字入力モード', 'Ｒ漢']),
            aux_frame('client_to_worker', 11, 4, 2, runner.SAVE_REQUEST,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
            aux_frame('worker_to_client', 106, 4, 2, runner.SAVE_REPLY,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
            aux_frame('worker_to_client', 106, 5, 2, runner.MODE_GET_REPLY,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
        ]

        result = runner.analyze_frames(events)

        self.assertEqual(result['input_mode_before'], 'Ｒ漢')
        self.assertIsNone(result['input_mode_after'])
        self.assertIsNone(result['input_mode_readback'])
        self.assertIsNone(result['engine_input_mode_readback'])

    def test_engine_readback_is_the_ordinary_session_after_save(self):
        events = [
            {'direction': 'client_to_worker', 'type': 1, 'request': 1, 'session': 1},
            {'direction': 'client_to_worker', 'type': 15, 'request': 2, 'session': 2},
            aux_frame('worker_to_client', 106, 3, 1, runner.MODE_GET_REPLY,
                      ['入力・変換', '漢字入力モード', 'Ｒ漢']),
            aux_frame('client_to_worker', 11, 4, 2, runner.SAVE_REQUEST,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
            aux_frame('worker_to_client', 106, 4, 2, runner.SAVE_REPLY,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
            aux_frame('worker_to_client', 106, 5, 1, runner.MODE_GET_REPLY,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
            {'direction': 'client_to_worker', 'type': 15, 'request': 6, 'session': 3},
            aux_frame('worker_to_client', 106, 7, 3, runner.MODE_GET_REPLY,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
        ]

        result = runner.analyze_frames(events)

        self.assertEqual(result['input_mode_readback'], 'カナ漢')
        self.assertEqual(result['engine_input_mode_readback'], 'カナ漢')
        self.assertEqual(result['input_mode_after'], 'カナ漢')
        self.assertEqual(result['input_mode_after_source'],
                         'reopened_gui_session_post_save_readback')

    def test_missing_reopened_gui_leaves_readback_none_but_keeps_engine_sync(self):
        # Without a reopened GUI session the independent readback cannot be
        # claimed, even though the ordinary input session did re-sync.
        events = [
            {'direction': 'client_to_worker', 'type': 1, 'request': 1, 'session': 1},
            {'direction': 'client_to_worker', 'type': 15, 'request': 2, 'session': 2},
            aux_frame('worker_to_client', 106, 3, 2, runner.MODE_GET_REPLY,
                      ['入力・変換', '漢字入力モード', 'Ｒ漢']),
            aux_frame('client_to_worker', 11, 4, 2, runner.SAVE_REQUEST,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
            aux_frame('worker_to_client', 106, 4, 2, runner.SAVE_REPLY,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
            aux_frame('worker_to_client', 106, 5, 1, runner.MODE_GET_REPLY,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
        ]

        result = runner.analyze_frames(events)

        self.assertIsNone(result['input_mode_readback'])
        self.assertEqual(result['engine_input_mode_readback'], 'カナ漢')
        self.assertEqual(result['input_mode_after'], 'カナ漢')
        self.assertEqual(result['input_mode_after_source'], 'engine_post_save_readback')

    def test_engine_field_never_copies_the_reopened_gui_value(self):
        # The two readback fields are independent: the reopened GUI proves what
        # the LE persisted, while the engine field is strictly whatever the
        # ordinary input session itself observed.
        events = [
            {'direction': 'client_to_worker', 'type': 1, 'request': 1, 'session': 1},
            {'direction': 'client_to_worker', 'type': 15, 'request': 2, 'session': 2},
            aux_frame('client_to_worker', 11, 4, 2, runner.SAVE_REQUEST,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
            aux_frame('worker_to_client', 106, 4, 2, runner.SAVE_REPLY,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
            {'direction': 'client_to_worker', 'type': 15, 'request': 5, 'session': 3},
            aux_frame('worker_to_client', 106, 6, 3, runner.MODE_GET_REPLY,
                      ['入力・変換', '漢字入力モード', 'カナ漢']),
            aux_frame('worker_to_client', 106, 7, 1, runner.MODE_GET_REPLY,
                      ['入力・変換', '漢字入力モード', 'Ｒ漢']),
        ]

        result = runner.analyze_frames(events)

        self.assertEqual(result['input_mode_after'], 'カナ漢')
        self.assertEqual(result['input_mode_readback'], 'カナ漢')
        self.assertEqual(result['engine_input_mode_readback'], 'Ｒ漢')

    def test_mode_value_reads_real_flat_section_reply(self):
        # A genuine PropertyAux section reply lists 漢字入力モード after other
        # keys, so the mode is a key/value pair rather than a fixed slot.
        event = aux_frame('worker_to_client', 106, 1, 1, runner.MODE_GET_REPLY,
                          ['入力・変換', '無効変換タイプ', '', '漢字入力モード', 'カナ漢',
                           '入力文字種', 'ひらがな'])
        self.assertEqual(runner.mode_value(event), 'カナ漢')


if __name__ == '__main__':
    unittest.main()
