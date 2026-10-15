"""Opt-in, byte-transparent observer for isolated DicUT worker tests."""
from contextlib import AbstractContextManager
import importlib.util
import os
from pathlib import Path
import socket
import struct
import threading


_MAX_FRAME = 1024 * 1024
_IO_TIMEOUT = 0.25
_IPC_CLIENT_PATH = Path(__file__).resolve().parents[2] / "tools" / "ipc_client.py"
_IPC_CLIENT_SPEC = importlib.util.spec_from_file_location("_dicut_proxy_ipc_client", _IPC_CLIENT_PATH)
_IPC_CLIENT = importlib.util.module_from_spec(_IPC_CLIENT_SPEC)
_IPC_CLIENT_SPEC.loader.exec_module(_IPC_CLIENT)


def _peer_is_same_uid(sock):
    if not hasattr(socket, "SO_PEERCRED"):
        raise OSError("SO_PEERCRED is required")
    credentials = sock.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12)
    _, uid, _ = struct.unpack("3i", credentials)
    if uid != os.getuid():
        raise PermissionError("socket peer UID does not match")


def _private_directory(path):
    info = path.stat()
    if not path.is_dir() or info.st_uid != os.getuid() or info.st_mode & 0o077:
        raise PermissionError("socket directory must be owned by this UID and private")


class _FrameObserver:
    def __init__(self, direction, events):
        self.direction = direction
        self.events = events
        self.buffer = bytearray()
        self.expected = None

    def feed(self, chunk):
        self.buffer.extend(chunk)
        while True:
            if self.expected is None:
                if len(self.buffer) < 4:
                    return
                length = struct.unpack_from("!I", self.buffer)[0]
                if not 16 <= length <= _MAX_FRAME:
                    # Observation is best-effort and must never affect forwarding.
                    self.buffer.clear()
                    return
                self.expected = length + 4
            if len(self.buffer) < self.expected:
                return
            frame = bytes(self.buffer[:self.expected])
            del self.buffer[:self.expected]
            self.expected = None
            _, version, kind, request, session = struct.unpack_from("!5I", frame)
            if version != 3:
                continue
            payload = frame[20:]
            event = dict(direction=self.direction, type=kind, session=session, request=request)
            if kind == 3:
                if len(payload) == 12:
                    code, character, modifiers = struct.unpack("!3I", payload)
                    event["key"] = dict(code=code, character=character, modifiers=modifiers)
                else:
                    event["decode_error"] = "KEY payload must contain three integers"
            elif kind == 102:
                try:
                    units = struct.unpack_from("!I", payload)[0]
                    if len(payload) == 4 + units * 2:
                        event["text"] = payload[4:].decode("utf-16-be", "strict")
                    else:
                        event["decode_error"] = "COMMIT payload length mismatch"
                except (ValueError, UnicodeError, struct.error) as error:
                    event["decode_error"] = str(error)
            elif kind == 101:
                try:
                    event["snapshot"] = _IPC_CLIENT.snapshot(payload)
                except (ValueError, UnicodeError, struct.error) as error:
                    event["decode_error"] = str(error)
            self.events.append(event)


class WorkerProxy(AbstractContextManager):
    """Relay one client connection to a worker while observing complete IPC frames."""

    def __init__(self, upstream_path, listen_path):
        self.upstream_path = str(upstream_path)
        self.listen_path = Path(listen_path)
        self.events = []
        self._errors = []
        self._lock = threading.Lock()
        self._stop = threading.Event()
        self._active = []
        self._threads = []
        self._listener = None
        self._main_thread = None
        self._created_socket = False

    def __enter__(self):
        parent = self.listen_path.parent
        _private_directory(parent)
        if self.listen_path.exists() or self.listen_path.is_symlink():
            raise FileExistsError(self.listen_path)
        old_umask = os.umask(0o077)
        try:
            listener = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            listener.bind(str(self.listen_path))
            self._created_socket = True
        finally:
            os.umask(old_umask)
        os.chmod(self.listen_path, 0o600)
        listener.listen(1)
        listener.settimeout(_IO_TIMEOUT)
        self._listener = listener
        self._main_thread = threading.Thread(target=self._accept, name="dicut-worker-proxy")
        self._main_thread.start()
        return self

    def _save_error(self, exc):
        with self._lock:
            self._errors.append(exc)

    def _accept(self):
        try:
            client = None
            while not self._stop.is_set():
                try:
                    client, _ = self._listener.accept()
                    break
                except socket.timeout:
                    continue
            if client is None:
                return
            client.settimeout(_IO_TIMEOUT)
            _peer_is_same_uid(client)
            upstream = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            upstream.settimeout(5)
            upstream.connect(self.upstream_path)
            _peer_is_same_uid(upstream)
            upstream.settimeout(_IO_TIMEOUT)
            with self._lock:
                self._active = [client, upstream]
            for source, target, direction in (
                (client, upstream, "client_to_worker"),
                (upstream, client, "worker_to_client"),
            ):
                thread = threading.Thread(
                    target=self._relay_guarded,
                    args=(source, target, direction),
                    name="dicut-proxy-" + direction,
                )
                self._threads.append(thread)
                thread.start()
            for thread in self._threads:
                thread.join()
        except BaseException as exc:
            if not self._stop.is_set():
                self._save_error(exc)
        finally:
            with self._lock:
                active = list(self._active)
                self._active.clear()
            for sock in active:
                try:
                    sock.close()
                except OSError:
                    pass

    def _relay(self, source, target, direction):
        observer = _FrameObserver(direction, self.events)
        while not self._stop.is_set():
            try:
                chunk = source.recv(65536)
            except socket.timeout:
                continue
            if not chunk:
                try:
                    target.shutdown(socket.SHUT_WR)
                except OSError:
                    pass
                return
            observer.feed(chunk)
            target.sendall(chunk)

    def _relay_guarded(self, source, target, direction):
        try:
            self._relay(source, target, direction)
        except BaseException as exc:
            if not self._stop.is_set():
                self._save_error(exc)
            with self._lock:
                peers = list(self._active)
            for peer in peers:
                try:
                    peer.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass

    def __exit__(self, exc_type, exc, traceback):
        self._stop.set()
        if self._listener is not None:
            self._listener.close()
        with self._lock:
            active = list(self._active)
        for sock in active:
            try:
                sock.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
        if self._main_thread is not None:
            self._main_thread.join(6)
            if self._main_thread.is_alive():
                self._save_error(TimeoutError("proxy worker thread did not terminate"))
        if self._created_socket:
            try:
                self.listen_path.unlink()
            except FileNotFoundError:
                pass
        if exc_type is None and self._errors:
            raise self._errors[0]
        return False
