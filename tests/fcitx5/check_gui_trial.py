#!/usr/bin/env python3
"""Controller-only preparation and real-worker checks; no host GUI/config mounts."""
import os
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/gui'))
from worker import command


def main():
    pathlib.Path('/tmp/opencode').mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='atok-gui-fixture-', dir='/tmp/opencode') as home:
        original = pathlib.Path(home) / 'original'
        env = dict(os.environ, HOME=home, FCITX_CONFIG_HOME=str(original))
        prepared = []
        try:
            for present in (False, True):
                if present:
                    original.mkdir()
                    (original / 'profile').write_text('original untouched\n')
                result = subprocess.check_output(['sh', 'tools/gui/prepare.sh'], cwd=ROOT, env=env, text=True)
                session = pathlib.Path(next(line for line in result.splitlines() if line.startswith('/tmp/opencode/atok-gui-')))
                prepared.append(session)
                assert session.stat().st_mode & 0o077 == 0
                assert (session / 'backup/state').read_text().strip() == ('present' if present else 'absent')
                if present:
                    assert (session / 'backup/fcitx5/profile').read_text() == (original / 'profile').read_text()
                else:
                    assert not original.exists()
                assert 'DefaultIM=atokx3' in (session / 'config/profile').read_text()
            print('PASS prepare: absent/present config, private backup, original unchanged', flush=True)
            session = prepared[-1]
            profile_check = subprocess.run([
                'docker', 'run', '--rm', '--init', '--pull=never', '--network=none',
                '--read-only', '--cap-drop=ALL', '--security-opt=no-new-privileges', '--user=1000:1000',
                '--tmpfs=/tmp:rw,nosuid,nodev,size=32m,uid=1000,gid=1000', '--env=HOME=/tmp',
                '--mount', f'type=bind,source={session / "config"},target=/trial/config',
                '--mount', f'type=bind,source={session / "data"},target=/trial/data,readonly',
                '--mount', f'type=bind,source={session / "addon"},target=/trial/addon,readonly',
                '--env=FCITX_CONFIG_HOME=/trial/config', '--env=FCITX_DATA_HOME=/trial/data',
                '--env=FCITX_ADDON_DIRS=/trial/addon:/usr/lib/x86_64-linux-gnu/fcitx5', 'atok-x3-fcitx5:resolute',
                'timeout', '2', 'fcitx5', '--disable=all', '--enable=keyboard,atokx3,dbus,dbusfrontend,classicui'],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=10)
            assert profile_check.returncode in (0, 124), profile_check.stdout
            assert 'Loaded addon atokx3' in profile_check.stdout, profile_check.stdout
            assert 'Loaded addon classicui' in profile_check.stdout, profile_check.stdout
            assert 'Could not locate library libdbus.so' not in profile_check.stdout, profile_check.stdout
            saved_profile = (session / 'config/profile').read_text()
            assert 'ATOK isolated test' in saved_profile and 'DefaultIM=atokx3' in saved_profile, saved_profile
            assert (original / 'profile').read_text() == 'original untouched\n'
            print('PASS isolated profile and addon search paths with packaged Fcitx (no GUI)', flush=True)
            args = command(session, 'trial-command-check')
            for flag in ('--network=none', '--read-only', '--cap-drop=ALL', '--user=1000:1000'):
                assert flag in args
            assert '--tmpfs=/var/lib/iiim/le/atokx3:rw,nosuid,nodev,size=32m,uid=1000,gid=1000,mode=0700' in args
            assert not any('docker.sock' in arg for arg in args)
            assert not any('connector-stores' in arg for arg in args)
            print('PASS worker command: fresh tmpfs, same UID, no network/Docker socket', flush=True)
            process = subprocess.Popen(['python3', 'tools/gui/worker.py', str(session), '--seconds', '60'],
                                       cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            try:
                ready = process.stdout.readline()
                assert ready.startswith('READY socket='), ready
                client = ['docker', 'run', '--rm', '--init', '--pull=never', '--network=none',
                          '--read-only', '--cap-drop=ALL', '--security-opt=no-new-privileges', '--user=1000:1000',
                          '--ulimit=core=0', '--tmpfs=/tmp:rw,nosuid,nodev,size=32m,uid=1000,gid=1000', '--env=HOME=/tmp',
                          '--mount', f'type=bind,source={ROOT},target=/work,readonly',
                          '--mount', f'type=bind,source={session / "ipc"},target=/ipc,readonly',
                          'atok-x3-fcitx5:resolute', '/work/build/fcitx5/test_fcitx_ipc', '--real', '/ipc/worker.sock']
                subprocess.run(client, check=True, timeout=30)
                output, _ = process.communicate(timeout=15)
                print(output, end='')
                assert process.returncode == 0
                retry = subprocess.run(['python3', 'tools/gui/worker.py', str(session)], cwd=ROOT,
                                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=10)
                assert retry.returncode != 0 and 'FileExistsError' in retry.stdout
                print('PASS real worker lifecycle / headless input / single-use rejection', flush=True)
            finally:
                if process.poll() is None:
                    process.terminate()
                    process.communicate(timeout=20)
            for stop_mode in ('signal', 'duration'):
                result = subprocess.check_output(['sh', 'tools/gui/prepare.sh'], cwd=ROOT, env=env, text=True)
                fresh = pathlib.Path(next(line for line in result.splitlines() if line.startswith('/tmp/opencode/atok-gui-')))
                prepared.append(fresh)
                process = subprocess.Popen(['python3', 'tools/gui/worker.py', str(fresh), '--seconds',
                                            '60' if stop_mode == 'signal' else '1'], cwd=ROOT,
                                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
                try:
                    assert process.stdout.readline().startswith('READY socket=')
                    if stop_mode == 'signal':
                        process.terminate()
                    output, _ = process.communicate(timeout=20)
                    assert process.returncode == 0, output
                    assert 'Worker stopped.' in output, output
                    print(f'PASS worker {stop_mode} stop before client connection', flush=True)
                finally:
                    if process.poll() is None:
                        process.terminate()
                        process.communicate(timeout=20)
        finally:
            # Only freshly created test-owned directories; never host config/evidence.
            import shutil
            for session in prepared:
                shutil.rmtree(session)


if __name__ == '__main__':
    main()
