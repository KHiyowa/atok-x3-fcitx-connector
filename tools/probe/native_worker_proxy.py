#!/usr/bin/env python3
"""Byte-transparent IPC proxy used as the installed native worker.

The real Fcitx Engine spawns this script through ``ATOKX3_NATIVE_WORKER`` with
the normal installed contract::

    <this> LE.so <engine-socket> --native-store <store> [--native-gui]

It listens on the socket the Engine expects, starts the genuine installed
32-bit worker on a private socket, and relays the connection while recording
every complete IPC frame.  Only the relay is load-bearing: observation is
best-effort and never changes bytes on the wire.

Evidence written (atomic):
  * ``--log``          JSON list of frames seen in both directions
  * ``--exit-status``  the real worker's exit code, so the Engine's child exit
                       status can be proven without guessing
  * ``--argv``         the real worker argv, so ``--native-gui`` is observable
"""
import argparse
import json
import os
import signal
import socket
import struct
import subprocess
import sys
import threading
import time
from pathlib import Path

MAX_FRAME = 1024 * 1024
VERSION = 3
IO_TIMEOUT = 0.25
# Relay-friendly AUX message types (requests and their reply).
AUX_TYPES = (8, 9, 11, 12, 13, 14, 106)


def atomic_json(path, data):
    path = Path(path)
    temporary = path.with_name(path.name + f'.tmp.{os.getpid()}')
    temporary.write_text(json.dumps(data, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    os.replace(temporary, path)


def decode_aux(payload):
    """Decode the shared AUX wire shape: index, ni, ns, ni ints, ns strings."""
    if len(payload) < 12:
        raise ValueError('AUX payload shorter than its header')
    index, ni, ns = struct.unpack_from('!3I', payload)
    if ni > 4096 or ns > 1024:
        raise ValueError('implausible AUX element counts')
    offset = 12
    if offset + 4 * ni > len(payload):
        raise ValueError('AUX integer block truncated')
    ints = list(struct.unpack_from('!' + 'I' * ni, payload, offset))
    offset += 4 * ni
    strings = []
    for _ in range(ns):
        if offset + 4 > len(payload):
            raise ValueError('AUX string length truncated')
        units, = struct.unpack_from('!I', payload, offset)
        offset += 4
        if units > 65536 or offset + 2 * units > len(payload):
            raise ValueError('AUX string body truncated')
        strings.append(payload[offset:offset + 2 * units].decode('utf-16-be', 'replace'))
        offset += 2 * units
    if offset != len(payload):
        raise ValueError('AUX payload has trailing bytes')
    return {'index': index, 'ints': ints, 'strings': strings}


class Observer:
    def __init__(self, direction, events, lock, log_path):
        self.direction = direction
        self.events = events
        self.lock = lock
        self.log_path = log_path
        self.buffer = bytearray()
        self.expected = None

    def feed(self, chunk):
        self.buffer.extend(chunk)
        while True:
            if self.expected is None:
                if len(self.buffer) < 4:
                    return
                length = struct.unpack_from('!I', self.buffer)[0]
                if not 16 <= length <= MAX_FRAME:
                    self.buffer.clear()
                    return
                self.expected = length + 4
            if len(self.buffer) < self.expected:
                return
            frame = bytes(self.buffer[:self.expected])
            del self.buffer[:self.expected]
            self.expected = None
            _, version, kind, request, session = struct.unpack_from('!5I', frame)
            if version != VERSION:
                continue
            payload = frame[20:]
            event = {'direction': self.direction, 'type': kind,
                     'request': request, 'session': session}
            if kind == 3 and len(payload) == 12:
                code, character, modifiers = struct.unpack('!3I', payload)
                event['key'] = {'code': code, 'character': character, 'modifiers': modifiers}
            elif kind == 102:
                try:
                    units, = struct.unpack_from('!I', payload)
                    if len(payload) == 4 + units * 2:
                        event['text'] = payload[4:].decode('utf-16-be', 'strict')
                    else:
                        event['decode_error'] = 'COMMIT payload length mismatch'
                except (ValueError, UnicodeError, struct.error) as error:
                    event['decode_error'] = str(error)
            elif kind in AUX_TYPES:
                try:
                    event['aux'] = decode_aux(payload)
                except (ValueError, struct.error) as error:
                    event['decode_error'] = str(error)
            with self.lock:
                self.events.append(event)
                atomic_json(self.log_path, list(self.events))


class Relay:
    def __init__(self, listen_path, upstream_path, log_path):
        self.listen_path = Path(listen_path)
        self.upstream_path = str(upstream_path)
        self.log_path = log_path
        self.events = []
        self.lock = threading.Lock()
        self.stop = threading.Event()
        self.active = []
        self.threads = []
        self.listener = None
        self.main = None
        self.errors = []

    def listen(self):
        parent = self.listen_path.parent
        info = parent.stat()
        if info.st_uid != os.getuid() or info.st_mode & 0o077:
            raise PermissionError(f'socket directory is not private: {parent}')
        if self.listen_path.exists() or self.listen_path.is_symlink():
            raise FileExistsError(self.listen_path)
        old = os.umask(0o077)
        try:
            listener = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            listener.bind(str(self.listen_path))
        finally:
            os.umask(old)
        os.chmod(self.listen_path, 0o600)
        listener.listen(1)
        listener.settimeout(IO_TIMEOUT)
        self.listener = listener
        self.main = threading.Thread(target=self._accept, name='native-worker-proxy')
        self.main.start()

    @staticmethod
    def _same_uid(sock):
        cred = sock.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12)
        _, uid, _ = struct.unpack('3i', cred)
        if uid != os.getuid():
            raise PermissionError('socket peer UID does not match')

    def _accept(self):
        try:
            client = None
            while not self.stop.is_set():
                try:
                    client, _ = self.listener.accept()
                    break
                except socket.timeout:
                    continue
            if client is None:
                return
            client.settimeout(IO_TIMEOUT)
            self._same_uid(client)
            deadline = time.monotonic() + 10.0
            while True:
                upstream = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                upstream.settimeout(0.25)
                try:
                    upstream.connect(self.upstream_path)
                    break
                except OSError as error:
                    upstream.close()
                    if error.errno not in (2, 11, 111) or time.monotonic() >= deadline:
                        raise
                    time.sleep(0.025)
            self._same_uid(upstream)
            upstream.settimeout(IO_TIMEOUT)
            self.active = [client, upstream]
            for source, target, direction in ((client, upstream, 'client_to_worker'),
                                              (upstream, client, 'worker_to_client')):
                thread = threading.Thread(target=self._relay, args=(source, target, direction))
                self.threads.append(thread)
                thread.start()
            for thread in self.threads:
                thread.join()
        except BaseException as error:  # observation must never wedge the relay
            if not self.stop.is_set():
                self.errors.append(repr(error))
        finally:
            for sock in list(self.active):
                try:
                    sock.close()
                except OSError:
                    pass
            self.active = []

    def _relay(self, source, target, direction):
        observer = Observer(direction, self.events, self.lock, self.log_path)
        while not self.stop.is_set():
            try:
                chunk = source.recv(65536)
            except socket.timeout:
                continue
            except OSError:
                break
            if not chunk:
                try:
                    target.shutdown(socket.SHUT_WR)
                except OSError:
                    pass
                return
            observer.feed(chunk)
            try:
                target.sendall(chunk)
            except OSError:
                return

    def shutdown(self):
        self.stop.set()
        if self.listener is not None:
            try:
                self.listener.close()
            except OSError:
                pass
        for sock in list(self.active):
            try:
                sock.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
        if self.main is not None:
            self.main.join(6)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--log', required=True)
    parser.add_argument('--exit-status', required=True)
    parser.add_argument('--argv-out', required=True)
    parser.add_argument('--worker-stderr', required=True)
    parser.add_argument('--worker', required=True, help='real installed worker binary')
    parser.add_argument('--real-socket', required=True, help='private socket for the real worker')
    parser.add_argument('worker_argv', nargs=argparse.REMAINDER,
                        help='LE.so engine_socket [--native-store store] [--native-gui]')
    args = parser.parse_args()
    forwarded = [item for item in args.worker_argv if item != '--']
    if len(forwarded) < 2:
        raise SystemExit('proxy needs at least the LE path and the engine socket path')
    le_path, engine_socket = forwarded[0], forwarded[1]
    tail = forwarded[2:]
    real_argv = [args.worker, le_path, args.real_socket] + tail
    atomic_json(args.argv_out, real_argv)

    relay = Relay(engine_socket, args.real_socket, args.log)
    relay.listen()

    with open(args.worker_stderr, 'ab', buffering=0) as worker_stderr:
        process = subprocess.Popen(real_argv, stderr=worker_stderr)
    stopping = {'value': False}

    def forward(_signum, _frame):
        stopping['value'] = True

    signal.signal(signal.SIGTERM, forward)
    signal.signal(signal.SIGINT, forward)

    status = None
    deadline = time.monotonic() + 120
    while True:
        if process.poll() is not None:
            status = process.returncode
            break
        if stopping['value']:
            process.terminate()
            try:
                status = process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                status = process.wait()
            break
        if time.monotonic() > deadline:
            process.terminate()
            try:
                status = process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                status = process.wait()
            break
        time.sleep(0.05)

    relay.shutdown()
    atomic_json(args.log, relay.events)
    Path(args.exit_status).write_text(f'{status}\n', encoding='utf-8')
    return 0


if __name__ == '__main__':
    sys.exit(main())
