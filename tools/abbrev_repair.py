#!/usr/bin/env python3
"""Safe, explicit repair of ATOK abbreviation profile values."""
import argparse
import fcntl
import hashlib
import json
import os
import pwd
import re
import secrets
import stat
import subprocess
import sys
import tempfile
import time
MAX_FILE = 1 << 20
MAX_NAME = 231
DIGITS = '０１２３４５６７８９'
FACTORY = {1: ('ON', 'atokkh.dar', '慣用表現データ'), 2: ('ON', 'atoken.dar', '英単語・文例データ'), 3: ('OFF', 'atokeb.dar', '経済・ビジネス用語データ'), 4: ('OFF', 'atokci.dar', 'コンピュータ・インターネット用語データ'), 5: ('OFF', 'j_ekimei.dar', '乗換案内 駅名省入力データ')}
FAIL_NAMES = {0: 'OK', 1: 'FIELDCOUNT', 2: 'FLAG', 3: 'TYPE', 4: 'BASENAME_EMPTY', 5: 'CONTROL', 6: 'LABEL_LENGTH', 7: 'COMBINED_LENGTH', 8: 'BASENAME_LENGTH', 9: 'ARGUMENT'}

class ParserMismatch(Exception):
    pass

class RepairError(Exception):

    def __init__(self, reason, code):
        self.reason, self.code = (reason, code)

def _key(slot):
    d = lambda n: DIGITS[n]
    return 'システムデータ' + (d(slot) if slot < 10 else d(slot // 10) + d(slot % 10))

def _section_lines(data):
    try:
        text = data.decode('utf-8')
    except UnicodeDecodeError:
        return None
    if '\x00' in text or len(data) > MAX_FILE:
        return None
    section = None
    entries = {}
    sections = set()
    count = 0
    for line in text.split('\n'):
        if line.endswith('\r'):
            line = line[:-1]
        if not line:
            continue
        if line[0] in '#;':
            continue
        if line[0] == '[':
            if len(line) < 3 or line[-1] != ']' or '[' in line[1:-1] or (']' in line[1:-1]):
                return None
            section = line[1:-1]
            if section in sections or len(sections) >= 128:
                return None
            sections.add(section)
            continue
        if '=' not in line or section is None:
            return None
        k, v = line.split('=', 1)
        if not k or '[' in k or ']' in k:
            return None
        if v.startswith('"') and (len(v) < 2 or not v.endswith('"')):
            return None
        if v.startswith('"'):
            v = v[1:-1]
        if (section, k) in entries:
            return None
        entries[section, k] = v
        count += 1
        if count > 4096:
            return None
    return entries

def _value(raw):
    if len(raw) > MAX_FILE or b'\x00' in raw:
        return None
    entries = _section_lines(raw)
    if entries is None:
        return None
    out = {}
    for (sec, key), v in entries.items():
        m = re.fullmatch('システムデータ([０-９]{1,2})', key) if sec == '省入力データ' and len(key.encode()) <= 63 else None
        if not m:
            continue
        slot = int(m.group(1).translate(str.maketrans(DIGITS, '0123456789')))
        # Canonical key only. Spellings such as a leading zero address the same
        # slot numerically but are not the key the store writes; leave them out
        # so detection and replacement agree with the C oracle.
        if not 1 <= slot <= 30 or key != _key(slot):
            continue
        quoted = len(v) >= 2 and v[0] == '"' and (v[-1] == '"')
        if v.startswith('"') or v.endswith('"'):
            if not quoted:
                out[slot] = (v, [], 'FIELDCOUNT', 1)
                continue
            v = v[1:-1]
        fs = v.split(',')
        field_count = min(5, 1 + v.count(','))
        failure = 'OK'
        if field_count < 3 or field_count > 4:
            failure = 'FIELDCOUNT'
        elif fs[0] not in ('ON', 'OFF'):
            failure = 'FLAG'
        elif fs[1] != '1':
            failure = 'TYPE'
        elif not fs[2]:
            failure = 'BASENAME_EMPTY'
        elif any((ord(c) < 32 or ord(c) == 127 for c in v)):
            failure = 'CONTROL'
        elif len(fs[2].encode()) > MAX_NAME:
            failure = 'BASENAME_LENGTH'
        elif len(fs) == 4 and len(fs[3].encode()) > 255:
            failure = 'LABEL_LENGTH'
        elif len(fs) == 4 and fs[3] and (len((fs[2] + fs[3]).encode()) > 505):
            failure = 'COMBINED_LENGTH'
        out[slot] = (v, fs, failure, field_count)
    return out

def audit_bytes(data, limits=(231,)):
    data = bytes(data)
    entries = _section_lines(data)
    parse_ok = entries is not None and len(data) <= MAX_FILE and (b'\x00' not in data)
    vals = _value(data) if parse_ok else None
    slots = []
    if parse_ok and vals is not None:
        for n, (v, fs, fail, count) in sorted(vals.items()):
            if fail == 'OK':
                slots.append(dict(slot=n, found=0, failure='OK', failure_code=0, field_count=count, flag=fs[0], flag_len=len(fs[0]), basename_len=len(fs[2].encode()), label_len=len(fs[3].encode()) if len(fs) > 3 else 0))
            else:
                slots.append(dict(slot=n, found=-1, failure=fail, failure_code=next((k for k, x in FAIL_NAMES.items() if x == fail)), field_count=count))
    scans = []
    prefix = 'システムデータ'.encode()
    section_name = '省入力データ'.encode()
    validkeys = {prefix + strnum.encode() for i in range(1, 31) for strnum in [''.join((DIGITS[int(c)] for c in str(i)))]}
    for lim in limits:
        in_section = False
        unsafe = 0
        for line in data.split(b'\n'):
            if line.endswith(b'\r'):
                line = line[:-1]
            if not line or line.startswith((b'#', b';')):
                continue
            if line.startswith(b'['):
                in_section = len(line) == len(section_name) + 2 and line.endswith(b']') and (line[1:-1] == section_name)
                continue
            if not in_section or b'=' not in line:
                continue
            key, v = line.split(b'=', 1)
            if not key or len(key) >= 64 or key not in validkeys:
                continue
            if len(v) >= 2 and v.startswith(b'"') and v.endswith(b'"'):
                v = v[1:-1]
            f = v.split(b',')
            if len(f) < 3 or f[0] not in (b'ON', b'OFF') or f[1] != b'1':
                continue
            if len(f[2]) > lim:
                unsafe = 1
        scans.append({'limit': int(lim), 'unsafe': unsafe})
    return {'schema': 1, 'input_bytes': len(data), 'parse_ok': bool(parse_ok), 'scans': scans, 'slots': slots}

def require_agreement(py, c, limits):

    def normalized(x):
        return (x.get('schema'), x.get('input_bytes'), x.get('parse_ok'), x.get('scans'), [tuple((s.get(k) for k in ('slot', 'found', 'failure', 'failure_code', 'field_count', 'flag', 'flag_len', 'basename_len', 'label_len'))) for s in x.get('slots', [])])
    if normalized(py) != normalized(c):
        raise ParserMismatch('parser_mismatch')
    return True

def _token(action, **fields):
    print('ATOK detail component=store event=abbrev_repair action=' + action + ''.join((' %s=%s' % (k, v) for k, v in fields.items())), file=sys.stderr)

def _oracle(data, limit, required):
    path = os.environ.get('ATOK_ABBREV_ORACLE')
    cleanup = None
    if path:
        if not os.path.isfile(path) or not os.access(path, os.X_OK):
            if required:
                raise RepairError('oracle_unavailable', 2)
            return None
    else:
        if not required:
            return None
        try:
            td = tempfile.TemporaryDirectory(prefix='atok-abbrev-oracle-')
            cleanup = td
            os.chmod(td.name, 448)
            st = os.stat(td.name)
            if st.st_uid != os.geteuid() or stat.S_IMODE(st.st_mode) != 448:
                raise OSError()
            src = os.path.join(os.path.dirname(__file__), '../src/ipc/dicset_profile.c')
            src = os.path.realpath(src)
            digest = hashlib.sha256(open(src, 'rb').read()).hexdigest()
            path = os.path.join(td.name, 'oracle')
            subprocess.run(['cc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-I', os.path.realpath(os.path.join(os.path.dirname(__file__), '../src/ipc')), os.path.join(os.path.dirname(__file__), 'abbrev_oracle.c'), '-o', path], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            if hashlib.sha256(open(src, 'rb').read()).hexdigest() != digest:
                raise OSError()
        except Exception:
            if cleanup:
                cleanup.cleanup()
            if required:
                raise RepairError('oracle_unavailable', 2)
            return None
    p = subprocess.run([path, '--limit', str(limit)], input=data, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if cleanup:
        cleanup.cleanup()
    try:
        return json.loads(p.stdout)
    except Exception:
        raise RepairError('oracle_unavailable', 2)

def _read_store(path):
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | os.O_CLOEXEC)
    st = os.fstat(fd)
    if not stat.S_ISREG(st.st_mode) or st.st_uid != os.geteuid() or st.st_nlink != 1 or st.st_mode & 63 or (st.st_size > MAX_FILE):
        os.close(fd)
        raise RepairError('unreadable', 2)
    data = b''
    while len(data) < st.st_size:
        b = os.read(fd, st.st_size - len(data))
        if not b:
            os.close(fd)
            raise RepairError('unreadable', 2)
        data += b
    now = os.fstat(fd)
    at = os.stat(path, follow_symlinks=False)
    sig = lambda x: (x.st_dev, x.st_ino, x.st_size, x.st_mtime_ns, x.st_ctime_ns)
    if sig(st) != sig(now) or sig(st) != sig(at):
        os.close(fd)
        raise RepairError('concurrent_change', 3)
    return (fd, st, data, sig(st))

def _rewrite(data, danger, slots):
    text = data.decode('utf-8')
    # Only LF separates lines. CR, Unicode NEL/LS/PS and other characters stay
    # inside their line so every byte outside the canonical row is preserved.
    lines = text.split('\n')
    section = None
    output = []
    changed = set()
    for index, line in enumerate(lines):
        body = line[:-1] if line.endswith('\r') else line
        if body.startswith('[') and body.endswith(']'):
            section = body[1:-1]
        elif section == '省入力データ' and '=' in body:
            k, _ = body.split('=', 1)
            for n in danger:
                # Exact canonical key only; whitespace, leading zeros and
                # other non-canonical spellings must stay untouched.
                if k == _key(n):
                    flag = slots[n][1][0]
                    eol = line[len(body):]
                    line = k + '=' + flag + ',1,' + FACTORY[n][1] + ',' + FACTORY[n][2] + eol
                    changed.add(index)
                    break
        output.append(line)
    new = '\n'.join(output).encode()
    old_lines = data.split(b'\n')
    new_lines = new.split(b'\n')
    if len(old_lines) != len(new_lines):
        raise RepairError('verify_failed', 6)
    for i, (old, after) in enumerate(zip(old_lines, new_lines)):
        if i in changed:
            if old.split(b'=', 1)[0] != after.split(b'=', 1)[0]:
                raise RepairError('verify_failed', 6)
        elif old != after:
            raise RepairError('verify_failed', 6)
    return new

def _verify(data):
    py = audit_bytes(data, (231,))
    c = _oracle(data, 231, True)
    require_agreement(py, c, (231,))
    if not py['parse_ok'] or py['scans'][0]['unsafe']:
        raise RepairError('verify_failed', 6)

def _write_atomic(path, oldst, old, data, backup_dir=None, require_clean=True):
    directory = os.path.dirname(path)
    bdir = backup_dir or directory
    stamp = time.strftime('%Y%m%dT%H%M%SZ', time.gmtime())
    backup = os.path.join(bdir, 'atokx3.aen.bak.%s.%d' % (stamp, os.getpid()))
    bfd = os.open(backup, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 384)
    with os.fdopen(bfd, 'wb') as f:
        f.write(old)
        f.flush()
        os.fsync(f.fileno())
    dfd = os.open(directory, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
    os.fsync(dfd)
    temp = '.atokx3.aen.repair.%d.%s' % (os.getpid(), secrets.token_hex(8))
    tp = os.path.join(directory, temp)
    try:
        fd = os.open(tp, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 384)
        with os.fdopen(fd, 'wb') as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
            os.fchmod(f.fileno(), stat.S_IMODE(oldst.st_mode))
        candidate = open(tp, 'rb').read()
        if require_clean:
            _verify(candidate)
        else:
            py = audit_bytes(candidate, (231,))
            c = _oracle(candidate, 231, True)
            require_agreement(py, c, (231,))
            if not py['parse_ok']:
                raise RepairError('verify_failed', 6)
        now = os.stat(path, follow_symlinks=False)
        sig = lambda x: (x.st_dev, x.st_ino, x.st_size, x.st_mtime_ns, x.st_ctime_ns)
        if sig(now) != sig(oldst):
            raise RepairError('concurrent_change', 3)
        os.rename(tp, path)
        os.fsync(dfd)
        try:
            post = open(path, 'rb').read()
            if require_clean:
                _verify(post)
            else:
                py = audit_bytes(post, (231,))
                c = _oracle(post, 231, True)
                require_agreement(py, c, (231,))
                if not py['parse_ok']:
                    raise RepairError('verify_failed', 6)
        except Exception:
            raise RepairError('verify_failed', 6)
    finally:
        try:
            os.unlink(tp)
        except FileNotFoundError:
            pass
        os.close(dfd)
    return backup

def main(argv=None):
    p = argparse.ArgumentParser()
    p.add_argument('--store', required=True)
    p.add_argument('--account')
    g = p.add_mutually_exclusive_group()
    g.add_argument('--dry-run', action='store_true')
    g.add_argument('--repair', action='store_true')
    p.add_argument('--yes', action='store_true')
    p.add_argument('--slot', type=int, action='append')
    p.add_argument('--mode', default='keep-flag')
    p.add_argument('--systemdic-prefix', default='/opt/atokx3/share/systemdic/')
    p.add_argument('--backup-dir')
    p.add_argument('--restore')
    p.add_argument('--json', action='store_true')
    a = p.parse_args(argv)
    if a.dry_run and a.restore:
        _token('abort', reason='invalid_argument')
        return 2
    if os.geteuid() == 0:
        _token('abort', reason='root_not_allowed')
        return 2
    if a.mode != 'keep-flag' or (a.slot and any((n < 1 or n > 5 for n in a.slot))):
        _token('abort', reason='invalid_argument')
        return 2
    try:
        account = a.account or pwd.getpwuid(os.geteuid()).pw_name
        root = os.path.abspath(a.store)
        for d in (root, os.path.join(root, 'users'), os.path.join(root, 'users', account)):
            st = os.lstat(d)
            if not stat.S_ISDIR(st.st_mode) or st.st_uid != os.geteuid() or st.st_mode & 63:
                raise RepairError('store_invalid', 2)
        user = os.path.join(root, 'users', account)
        path = os.path.join(user, 'atokx3.aen')
        lockfd = None
        if a.repair or a.restore:
            lock = os.path.join(root, '.connector-lock')
            lockfd = os.open(lock, os.O_RDWR | os.O_CREAT | os.O_NOFOLLOW | os.O_CLOEXEC, 384)
            ls = os.fstat(lockfd)
            if not stat.S_ISREG(ls.st_mode) or ls.st_uid != os.geteuid() or ls.st_nlink != 1:
                raise RepairError('store_invalid', 2)
            try:
                fcntl.flock(lockfd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                raise RepairError('busy', 3)
        fd, st, data, sig = _read_store(path)
        try:
            py = audit_bytes(data, (231,))
            c = _oracle(data, 231, a.repair)
            if not py['parse_ok']:
                raise RepairError('parse_failed', 2)
            slots = {x['slot']: x for x in py['slots']}
            danger = []
            for n, x in slots.items():
                if x['failure'] == 'BASENAME_LENGTH' or x.get('basename_len', 0) > 231:
                    danger.append(n)
            if any((n not in slots for n in range(1, 6))):
                raise RepairError('missing_rows', 4)
            if c is not None:
                require_agreement(py, c, (231,))
            if not danger and py['scans'][0]['unsafe']:
                raise RepairError('malformed_rows', 4)
            if any((n > 5 for n in danger)):
                raise RepairError('incomplete', 4)
            if a.restore:
                backupfd, backupst, backupdata, _ = _read_store(a.restore)
                try:
                    bp = audit_bytes(backupdata, (231,))
                    bc = _oracle(backupdata, 231, True)
                    require_agreement(bp, bc, (231,))
                    if not bp['parse_ok']:
                        raise RepairError('parse_failed', 2)
                    if bp['scans'][0]['unsafe'] and (not a.yes):
                        raise RepairError('user_declined', 7)
                    backup = _write_atomic(path, st, data, backupdata, a.backup_dir, False)
                    _token('restored', backup='created')
                    return 0
                finally:
                    os.close(backupfd)
            if a.slot:
                selected = set(a.slot)
                if any((n not in selected for n in danger)):
                    raise RepairError('incomplete', 4)
                repair_slots = [n for n in danger if n in selected]
            else:
                repair_slots = list(danger)
            prefix_text = os.path.abspath(a.systemdic_prefix).rstrip('/') + '/'
            prefix = os.fsencode(prefix_text)
            values = _value(data)
            # The LE dictionary path buffer is 260 bytes including NUL, so the
            # safe basename limit depends on the configured systemdic prefix.
            # Keep the fixed 231-byte parser limit as an upper bound. Evaluate
            # every row, including safe-looking rows that v1 does not repair,
            # before diagnostics or writing; an over-limit row is never a
            # successful dry-run or not_needed result.
            limit = min(231, max(0, 259 - len(prefix)))
            for n, (_, fields, _, _) in values.items():
                if len(fields) < 3:
                    continue
                name = FACTORY[n][1] if n in repair_slots else fields[2]
                if len(name.encode()) > limit:
                    raise RepairError('path_too_long', 4)
            if not danger:
                _token('not_needed')
                return 0
            for n in repair_slots:
                name = FACTORY[n][1]
                bundle = os.path.join(prefix_text, name)
                try:
                    bs = os.lstat(bundle)
                except OSError:
                    raise RepairError('missing_bundle', 4)
                if not stat.S_ISREG(bs.st_mode) or len(prefix) + len(name.encode()) + 1 > 260:
                    raise RepairError('missing_bundle', 4)
                for m, x in slots.items():
                    if m != n and x.get('basename_len') and (m in slots) and (x.get('failure') == 'OK'):
                        pass
            targets = []
            for n in repair_slots:
                v, fields, fail, count = values[n]
                if any((m != n and z[1][2] == FACTORY[n][1] for m, z in values.items() if len(z[1]) >= 3)):
                    raise RepairError('duplicate', 4)
                targets.append({'slot': n, 'reason': 'basename_length', 'old_bytes': len(fields[2].encode()), 'action': 'restore_factory', 'new_basename': FACTORY[n][1], 'new_bytes': len(FACTORY[n][1].encode())})
            if a.json:
                print(json.dumps({'event': 'abbrev_repair_plan', 'limit': 231, 'plan': targets, 'refused': [], 'complete': True}, ensure_ascii=False))
            else:
                for x in targets:
                    _token('plan', slot=x['slot'], reason=x['reason'], old_bytes=x['old_bytes'], mode='keep-flag', new_bytes=x['new_bytes'])
            if not a.repair:
                return 0
            if not a.yes and (not sys.stdin.isatty() or input('修復する場合は REPAIR と入力してください: ') != 'REPAIR'):
                raise RepairError('user_declined', 7)
            if any((len(os.fsencode(FACTORY[n][1])) > limit for n in repair_slots)):
                raise RepairError('missing_bundle', 4)
            new = _rewrite(data, repair_slots, values)
            _verify(new)
            now = os.stat(path, follow_symlinks=False)
            cur = (now.st_dev, now.st_ino, now.st_size, now.st_mtime_ns, now.st_ctime_ns)
            if cur != sig:
                raise RepairError('concurrent_change', 3)
            backup = _write_atomic(path, st, data, new, a.backup_dir)
            print('バックアップ: ' + backup)
            _token('applied', slots=','.join(map(str, repair_slots)), backup='created')
            return 0
        finally:
            os.close(fd)
    except ParserMismatch:
        _token('abort', reason='parser_mismatch')
        return 2
    except RepairError as e:
        _token('abort', reason=e.reason)
        return e.code
    except (OSError, ValueError, UnicodeError):
        _token('abort', reason='unreadable')
        return 2
    finally:
        if 'lockfd' in locals() and lockfd is not None:
            os.close(lockfd)
if __name__ == '__main__':
    sys.exit(main())
