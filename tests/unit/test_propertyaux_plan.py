import importlib.util
from pathlib import Path
import tempfile
import unittest
import os
from unittest.mock import patch


ROOT=Path(__file__).resolve().parents[2]


class RuntimePlan(unittest.TestCase):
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
