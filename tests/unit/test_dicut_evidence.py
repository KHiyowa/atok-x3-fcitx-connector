"""Headless acceptance must correlate genuine worker replies, not GUI logs alone."""
import importlib.util
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[2]


class DicUTEvidence(unittest.TestCase):
    def load(self):
        spec = importlib.util.spec_from_file_location('dicut_evidence', ROOT / 'tools/probe/run_dicut_initial_view.py')
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        return module

    def fixture(self):
        gui, worker = [], []
        fixtures = [(0xff200000, 7, 0, None, 7, 2),
                    (0xff200001, 5, 14, 12, 7, 26),
                    (0xff200001, 5, 6, 4, 7, 10),
                    (0xff200001, 5, 3, 1, 7, 4),
                    (0xff200001, 5, 7, 5, 7, 12),
                    (0xff200003, 4, 0, None, 5, 0),
                    (0xff200010, 4, 0, None, 55, 48)]
        for request, (command, ni, ns, selector, reply_ni, reply_ns) in enumerate(fixtures, 2):
            args = [ni, ns, command, request] + ([] if selector is None else [selector])
            if command == 0xff200000:
                args += [0, 0x11006, 1]
            if command == 0xff200010:
                args[3] = 0
            values = [reply_ni, reply_ns, command + 0x00100000, args[3]]
            values += ([0, 0x11006, 1] if command == 0xff200000 else
                       [1, 0, selector] if command == 0xff200001 else [0])
            if len(values) < reply_ni:
                values.extend([0] * (reply_ni - len(values)))
            gui += [f'PAUX_BRIDGE event=request id={request} session=1 type=13 index=5 command=0x{command:08x} ni={ni} ns={ns} ints=' + ','.join(map(str, args)),
                    f'PAUX_BRIDGE event=reply id={request} session=1 command=0x{command:08x} ni={reply_ni} ns={reply_ns}',
                    f'PAUX_BRIDGE event=done id={request} session=1 command=0x{command:08x} code=0']
            worker.append(f'IPC_DIAG stage=aux_reply_ints request={request} session=1 cmd=0x{command:08x} ni={reply_ni} ns={reply_ns} ints=' + ','.join(map(str, values)))
        return '\n'.join(gui), '\n'.join(worker)

    def test_real_worker_reply_is_required(self):
        module = self.load()
        gui, worker = self.fixture()
        result = module.initialization_evidence(gui, worker)
        self.assertTrue(result['real_negotiate_reply'])
        self.assertEqual(result['real_initial_get_replies'], 6)
        self.assertEqual(result['pending_initial_requests'], 0)
        self.assertTrue(result['initial_request_shapes_valid'])
        self.assertTrue(result['request_payload_metadata_complete'])
        missing = module.initialization_evidence(gui, '')
        self.assertFalse(missing['real_negotiate_reply'])
        self.assertEqual(missing['real_initial_get_replies'], 0)
        self.assertEqual(missing['pending_initial_requests'], 7)

    def test_wrong_worker_owner_or_reply_command_cannot_prove_initialization(self):
        module = self.load()
        gui, worker = self.fixture()
        for invalid in (worker.replace('session=1', 'session=2'),
                        worker.replace(str(0xff300000), str(0x04300003))):
            result = module.initialization_evidence(gui, invalid)
        self.assertFalse(result['real_negotiate_reply'])

    def test_aux_service_relay_requires_an_explicit_worker_mapping(self):
        module = self.load()
        gui, worker = self.fixture()
        rewritten = []
        mappings = []
        request_ids = []
        for line in gui.splitlines():
            if 'event=request ' in line:
                request_ids.append(line.split('id=')[1].split()[0])
        worker_lines = worker.splitlines()
        for request_id, line in zip(request_ids, worker_lines):
            match = __import__('re').search(r'request=(\d+) session=1 cmd=(0x[0-9a-f]+) ni=(\d+) ns=(\d+) ints=(.*)', line)
            self.assertIsNotNone(match)
            worker_id = int(request_id) + 100
            vals = match.group(5).split(',')
            rewritten.append(f'IPC_DIAG stage=aux_reply_ints request={worker_id} session=100 cmd={match.group(2)} ni={match.group(3)} ns={match.group(4)} ints=' + ','.join(vals))
            gui_request = next(line for line in gui.splitlines() if f'event=request id={request_id} ' in line)
            command = __import__('re').search(r'command=(0x[0-9a-f]+)', gui_request).group(1)
            seq = vals[3]
            mappings.append(f'AUX_SERVICE_RELAY event=map gui_request={request_id} gui_session=1 worker_request={worker_id} worker_session=100 tag={worker_id} command={command} reply_sequence={seq}')
        result = module.relayed_initialization_evidence(gui, '\n'.join(rewritten), '\n'.join(mappings))
        self.assertTrue(result['gui_to_worker_mapping_verified'])
        self.assertEqual(result['real_initial_get_replies'], 6)
        bad = module.relayed_initialization_evidence(gui, '\n'.join(rewritten), '\n'.join(mappings[1:]))
        self.assertFalse(bad['gui_to_worker_mapping_verified'])

    def test_rejections_are_measured_not_hardcoded(self):
        module = self.load()
        gui, worker = self.fixture()
        result = module.initialization_evidence(gui + '\nPAUX_BRIDGE event=error id=9 session=1 code=1', worker)
        self.assertGreater(result['unexpected_protocol_rejections'], 0)


if __name__ == '__main__':
    unittest.main()
