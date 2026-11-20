import importlib.util
from pathlib import Path
import tempfile
import unittest
import os
import json
import shutil
import subprocess
from unittest.mock import patch


ROOT=Path(__file__).resolve().parents[2]


class RuntimePlan(unittest.TestCase):
    def test_native_save_is_explicit_and_reaches_gui_container(self):
        spec=importlib.util.spec_from_file_location('native_gui_plan',ROOT/'tools/gui/propertyaux.py')
        module=importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        with patch.object(module,'assets',return_value=Path('/external')):
            with patch.dict(os.environ,{'ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE':'1'}):
                enabled=module.command('/tmp/opencode/atok-gui-test','test',':0','/authority')
            with patch.dict(os.environ,{'ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE':'0'}):
                disabled=module.command('/tmp/opencode/atok-gui-test','test',':0','/authority')
        self.assertIn('ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1',enabled)
        self.assertNotIn('ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1',disabled)
        self.assertIn('--network=none',enabled)
        self.assertIn('--read-only',enabled)
        self.assertIn('--cap-drop=ALL',enabled)

    def test_worker_controller_forwards_selected_stage(self):
        with tempfile.TemporaryDirectory() as temporary:
            base=Path(temporary)
            external=base/'external'
            external.mkdir()
            (external/'connector-runtime').mkdir()
            selected=base/'selected-worker'
            selected.mkdir()
            (selected/'atok-worker').write_text('fixture worker')
            commands=base/'bin'
            commands.mkdir()
            docker=commands/'docker'
            docker.write_text('#!/usr/bin/env python3\nimport json,sys\nprint(json.dumps(sys.argv[1:]))\n')
            docker.chmod(0o700)
            stat=commands/'stat'
            stat.write_text('#!/bin/sh\nif [ "$1" = -c ] && [ "$2" = %g ] && [ "$3" = /var/run/docker.sock ]; then printf "1000\\n"; else exec /usr/bin/stat "$@"; fi\n')
            stat.chmod(0o700)
            session_root=Path('/tmp/opencode')
            session_root.mkdir(mode=0o700,parents=True,exist_ok=True)
            env=dict(os.environ,PATH=str(commands)+os.pathsep+os.environ['PATH'],
                     ATOK_EXTERNAL_DIR=str(external),ATOK_WORKER_BUILD_DIR=str(selected))
            env.pop('ATOK_DOCKER_BIN',None)
            session=session_root/('atok-gui-'+os.urandom(4).hex())
            session.mkdir(mode=0o700)
            try:
                (session/'ipc').mkdir(mode=0o700)
                result=subprocess.run(['sh',str(ROOT/'tools/gui/worker.sh'),str(session)],
                                      env=env,text=True,capture_output=True)
                self.assertEqual(result.returncode,0,result.stderr)
                argv=json.loads(result.stdout)
                self.assertIn('ATOK_WORKER_BUILD_DIR='+str(selected),argv)
            finally:
                shutil.rmtree(session,ignore_errors=True)

    def test_worker_wrapper_rejects_bad_session_ipc_and_container_names(self):
        with tempfile.TemporaryDirectory() as temporary:
            base=Path(temporary)
            external=base/'external'
            (external/'connector-runtime').mkdir(parents=True)
            selected=base/'selected-worker'
            selected.mkdir()
            (selected/'atok-worker').write_text('fixture worker')
            commands=base/'bin'
            commands.mkdir()
            docker=commands/'docker'
            calls=base/'docker-calls'
            docker.write_text(f'#!/bin/sh\nprintf called >> {calls}\nexit 99\n')
            docker.chmod(0o700)
            env=dict(os.environ,PATH=str(commands)+os.pathsep+os.environ['PATH'],
                     ATOK_EXTERNAL_DIR=str(external),ATOK_WORKER_BUILD_DIR=str(selected))
            env.pop('ATOK_DOCKER_BIN',None)

            invalid_session=base/'not-a-private-session'
            invalid_session.mkdir()
            result=subprocess.run(['sh',str(ROOT/'tools/gui/worker.sh'),str(invalid_session)],
                                  env=env,text=True,capture_output=True)
            self.assertNotEqual(result.returncode,0)
            self.assertIn('direct child of /tmp/opencode',result.stderr)
            self.assertFalse(calls.exists())

            session_root=Path('/tmp/opencode')
            session_root.mkdir(mode=0o700,parents=True,exist_ok=True)
            bad_name=session_root/('not-atok-gui-'+os.urandom(4).hex())
            bad_name.mkdir(mode=0o700)
            (bad_name/'ipc').mkdir(mode=0o700)
            result=subprocess.run(['sh',str(ROOT/'tools/gui/worker.sh'),str(bad_name)],
                                  env=env,text=True,capture_output=True)
            self.assertNotEqual(result.returncode,0)
            self.assertIn('Unexpected trial session name',result.stderr)
            shutil.rmtree(bad_name)

            def run_with_session(extra_env=None, ipc_kind='directory'):
                session=session_root/('atok-gui-'+os.urandom(4).hex())
                session.mkdir(mode=0o700)
                try:
                    ipc=session/'ipc'
                    if ipc_kind=='symlink':
                        target=base/'outside-ipc'
                        target.mkdir()
                        ipc.symlink_to(target,target_is_directory=True)
                    else:
                        ipc.mkdir(mode=0o700)
                        if ipc_kind=='open-mode':
                            ipc.chmod(0o755)
                    trial_env=dict(env)
                    trial_env.update(extra_env or {})
                    return subprocess.run(['sh',str(ROOT/'tools/gui/worker.sh'),str(session)],
                                          env=trial_env,text=True,capture_output=True)
                finally:
                    shutil.rmtree(session,ignore_errors=True)

            result=run_with_session(ipc_kind='symlink')
            self.assertNotEqual(result.returncode,0)
            self.assertIn('IPC directory owner or permissions are unsafe',result.stderr)
            self.assertFalse(calls.exists())
            result=run_with_session(ipc_kind='open-mode')
            self.assertNotEqual(result.returncode,0)
            self.assertIn('IPC directory owner or permissions are unsafe',result.stderr)
            self.assertFalse(calls.exists())

            valid_worker='atok-gui-worker-0123456789abcdef'
            for names in (
                {'ATOK_GUI_WORKER_CONTROLLER_NAME':'atok-gui-controller-short',
                 'ATOK_GUI_WORKER_CONTAINER_NAME':valid_worker},
                {'ATOK_GUI_WORKER_CONTROLLER_NAME':'atok-gui-controller-0123456789abcdef',
                 'ATOK_GUI_WORKER_CONTAINER_NAME':'atok-gui-worker-0123456789abcdeg'},
                {'ATOK_GUI_WORKER_CONTROLLER_NAME':'atok-gui-controller-0123456789abcdef',
                 'ATOK_GUI_WORKER_CONTAINER_NAME':'atok-gui-worker-fedcba9876543210'},
            ):
                result=run_with_session(names)
                self.assertNotEqual(result.returncode,0)
                self.assertRegex(result.stderr,'Unsafe (controller|worker) container name|share the same session nonce')
                self.assertFalse(calls.exists())

    def test_explicit_bridge_diagnostics_do_not_require_strace(self):
        spec=importlib.util.spec_from_file_location('diag_gui_plan',ROOT/'tools/gui/propertyaux.py')
        module=importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        with patch.object(module,'assets',return_value=Path('/external')):
            with patch.dict(os.environ,{'ATOK_IPC_DIAG':'1'}):
                argv=module.command('/tmp/opencode/atok-gui-test','test',':0','/authority')
            with patch.dict(os.environ,{'ATOK_IPC_DIAG':'0'}):
                normal=module.command('/tmp/opencode/atok-gui-test','test',':0','/authority')
        self.assertIn('ATOK_IPC_DIAG=1',argv)
        self.assertNotIn('/usr/bin/strace',argv)
        self.assertNotIn('ATOK_IPC_DIAG=1',normal)

    def test_gui_uses_selected_staged_bridge_without_overwriting_default(self):
        spec=importlib.util.spec_from_file_location('staged_gui_plan',ROOT/'tools/gui/propertyaux.py')
        module=importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        selected=ROOT/'build/kana-screen-test/propertyaux'
        with patch.object(module,'assets',return_value=Path('/external')):
            with patch.dict(os.environ,{'ATOK_PROPERTYAUX_BUILD_DIR':str(selected)}):
                argv=module.command('/tmp/opencode/atok-gui-test','test',':0','/authority')
        self.assertTrue(any(f'source={selected},' in arg and 'readonly' in arg for arg in argv))
        self.assertFalse(any(f'source={ROOT / "build/propertyaux"},' in arg for arg in argv))

    def test_gui_kana_save_requires_explicit_container_opt_in(self):
        spec=importlib.util.spec_from_file_location('kana_gui_plan',ROOT/'tools/gui/propertyaux.py')
        module=importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        with patch.object(module,'assets',return_value=Path('/external')):
            with patch.dict(os.environ,{'ATOK_PROPERTYAUX_ALLOW_KANA_SAVE':'0'}):
                normal=module.command('/tmp/opencode/atok-gui-test','test',':0','/authority')
            with patch.dict(os.environ,{'ATOK_PROPERTYAUX_ALLOW_KANA_SAVE':'1'}):
                enabled=module.command('/tmp/opencode/atok-gui-test','test',':0','/authority')
        self.assertNotIn('ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1',normal)
        self.assertIn('ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1',enabled)
        self.assertIn('--read-only',enabled)
        self.assertIn('--network=none',enabled)
        self.assertIn('--cap-drop=ALL',enabled)
        self.assertNotIn('--privileged',enabled)

    def test_input_method_only_policy_is_forwarded_only_when_explicit(self):
        spec=importlib.util.spec_from_file_location('input_mode_only_plan',ROOT/'tools/gui/propertyaux.py')
        module=importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        with patch.object(module,'assets',return_value=Path('/external')):
            with patch.dict(os.environ,{'ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY':'0'}):
                normal=module.command('/tmp/opencode/atok-gui-test','test',':0','/authority')
            with patch.dict(os.environ,{'ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY':'1'}):
                enabled=module.command('/tmp/opencode/atok-gui-test','test',':0','/authority')
        self.assertNotIn('ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY=1',normal)
        self.assertIn('ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY=1',enabled)
        self.assertIn('--read-only',enabled)
        self.assertIn('--network=none',enabled)
        self.assertIn('--cap-drop=ALL',enabled)

    def test_startup_trace_is_opt_in_and_never_decodes_io_payloads(self):
        spec=importlib.util.spec_from_file_location('trace_gui_plan',ROOT/'tools/gui/propertyaux.py')
        module=importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        with patch.object(module,'assets',return_value=Path('/external')):
            args=(Path('/tmp/opencode/atok-gui-test'),'test',':0',Path('/authority'))
            normal=module.command(*args)
            traced=module.command(*args,trace_startup=True)
        self.assertNotIn('/usr/bin/strace',normal)
        self.assertIn('/usr/bin/strace',traced)
        self.assertIn('ATOK_IPC_DIAG=1',traced)
        self.assertNotIn('ATOK_IPC_DIAG=1',normal)
        self.assertIn('--cap-drop=ALL',traced)
        self.assertIn('--security-opt=no-new-privileges',traced)
        self.assertIn('--network=none',traced)
        self.assertFalse(any('SYS_PTRACE' in x or 'unconfined' in x for x in traced))
        syscall_filter=next(x for x in traced if x.startswith('trace='))
        raw_filter=next(x for x in traced if x.startswith('raw='))
        for operation in ('read','write','readv','writev','recvfrom','sendto','recvmsg','sendmsg'):
            self.assertIn(operation,raw_filter.split('=',1)[1].split(','))
        self.assertIn('poll',syscall_filter.split('=',1)[1].split(','))
        self.assertIn('connect',syscall_filter.split('=',1)[1].split(','))
        self.assertNotIn('-xx',traced)
        self.assertNotIn('-y',traced)
        self.assertNotIn('-yy',traced)

    def test_host_gui_prepares_private_environment_before_product_exec(self):
        spec=importlib.util.spec_from_file_location('host_gui_plan',ROOT/'tools/gui/propertyaux.py')
        module=importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        with patch.object(module,'assets',return_value=Path('/external')):
            command=module.command(Path('/tmp/opencode/atok-gui-test'),'test',':0',Path('/authority'))
        for setting in ('XDG_CONFIG_HOME=/tmp/home/.config',
                        'XDG_CACHE_HOME=/tmp/home/.cache',
                        'XDG_DATA_HOME=/tmp/home/.local/share',
                        'XDG_RUNTIME_DIR=/tmp/runtime',
                        'GTK_IM_MODULE=gtk-im-context-simple',
                        'XMODIFIERS=@im=none'):
            self.assertIn(setting,command)
        script=command[-1]
        self.assertIn('set -eu',script)
        self.assertIn('umask 077',script)
        self.assertIn('mkdir -p',script)
        for variable in ('HOME','XDG_CONFIG_HOME','XDG_CACHE_HOME','XDG_DATA_HOME','XDG_RUNTIME_DIR'):
            self.assertIn('"$'+variable+'"',script)
        self.assertIn('chmod 700 "$XDG_RUNTIME_DIR"',script)
        self.assertIn('PAUX_RUNTIME phase=prepared',script)
        self.assertIn('PAUX_RUNTIME phase=exec',script)
        exec_at=script.index('exec -a jp.co.justsystem.atokx3.PropertyAux')
        self.assertLess(script.index('mkdir -p'),exec_at)
        self.assertLess(script.index('PAUX_RUNTIME phase=exec'),exec_at)
        # Only the product is preloaded, not Docker or the pipe launcher.
        self.assertNotIn('LD_PRELOAD=/bridge/libiiimcf.so.3',command[:-1])

    def test_trusted_worker_wrapper_forwards_native_runtime_selection(self):
        wrapper=(ROOT/'tools/gui/worker.sh').read_text()
        self.assertIn('--env "ATOK_PROPERTYAUX_RUNTIME_IMAGE=',wrapper)

    def test_gui_uses_aux_service_and_isolated_native_runtime(self):
        path=ROOT/'tools/gui/propertyaux.py'
        spec=importlib.util.spec_from_file_location('propertyaux_plan',path)
        module=importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        with tempfile.TemporaryDirectory() as directory:
            base=Path(directory)
            session=base/'trial with spaces'
            authority=base/'Xauthority'
            external=base/'external assets'
            with patch.object(module,'assets',return_value=external):
                command=module.command(session,'atok-propertyaux-test',':1',authority)
            self.assertIn('--network=none',command)
            self.assertIn('--read-only',command)
            self.assertIn('--cap-drop=ALL',command)
            self.assertIn('ATOK_AUX_SOCKET=/ipc/aux.sock',command)
            self.assertIn('DISPLAY=:1',command)
            mounts=[command[i+1] for i,value in enumerate(command) if value=='--mount']
            self.assertTrue(any(f'source={session / "ipc"},target=/ipc,readonly' in value for value in mounts))
            self.assertTrue(any(f'source={authority},target=/run/propertyaux/Xauthority,readonly' in value for value in mounts))
            self.assertFalse(any('target=/legacy' in value or 'source=/lib32,' in value for value in mounts))
            self.assertTrue(any('target=/opt/atokx3,readonly' in value for value in mounts))
            self.assertFalse(any('target=/home' in value for value in mounts))

    def test_worker_can_opt_into_native_image_without_host_library_binds(self):
        path=ROOT/'tools/gui/worker.py'
        spec=importlib.util.spec_from_file_location('worker_runtime_plan',path)
        module=importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        with tempfile.TemporaryDirectory() as directory:
            base=Path(directory)
            external=base/'external'
            for relative in ('root/opt/atokx3','root/etc/opt/atokx3','root/usr/lib/iiim/le/atokx3'):
                (external/relative).mkdir(parents=True,exist_ok=True)
            overlay=base/'overlay'
            overlay.mkdir()
            source=base/'src'
            (source/'build/worker').mkdir(parents=True)
            (source/'tools/probe').mkdir(parents=True)
            (source/'tools/probe/passwd').write_text('fixture')
            session=base/'session'
            (session/'ipc').mkdir(parents=True)
            module.ROOT=source
            with patch.object(module,'assets',return_value=external), \
                 patch.object(module,'runtime',return_value=overlay), \
                 patch.object(module,'test_library_mounts',return_value=['--mount','host-library']), \
                 patch.dict(os.environ,{'ATOK_PROPERTYAUX_RUNTIME_IMAGE':'atok-propertyaux-runtime:trixie'}):
                command=module.command(session,'worker-test')
            self.assertIn('--entrypoint=/lib/ld-linux.so.2',command)
            self.assertIn('atok-propertyaux-runtime:trixie',command)
            self.assertNotIn('host-library',command)
            self.assertFalse(any('/lib32' in value or '/usr/lib32' in value for value in command))
            self.assertIn('--user=1000:1000',command)
            self.assertIn('--network=none',command)
            mounts=[command[i+1] for i,value in enumerate(command) if value=='--mount']
            self.assertEqual(sum('readonly' in mount for mount in mounts),6)


if __name__=='__main__':
    unittest.main()
