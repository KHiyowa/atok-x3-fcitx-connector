"""Installed GUI preflight must honor the distro's 32-bit loader cache."""
import importlib.util
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]


class InstalledGtk2Dependencies(unittest.TestCase):
    def test_private_legacy_directory_registered_with_ldconfig_is_usable(self):
        spec = importlib.util.spec_from_file_location('installed_gui_dependency_test', ROOT / 'tools/package/installed_gui.py')
        launcher = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(launcher)
        with tempfile.TemporaryDirectory(prefix='gtk2-cache-') as temporary:
            root = Path(temporary)
            bridge, product, legacy = root / 'bridge', root / 'product', root / 'legacy'
            bridge.mkdir(); legacy.mkdir(); (product / 'lib/client/xaux').mkdir(parents=True)
            for path in (product / 'lib/client/xaux/PropertyAux', bridge / 'libiiimcf.so.3',
                         bridge / 'libiiimp.so.1', bridge / 'propertyaux-launcher'):
                path.write_bytes(b'synthetic-subject')
            loader = root / 'ld-linux.so.2'
            loader.write_bytes(b'synthetic-loader')
            library = legacy / 'libconnector-preflight-fixture.so.0'
            library.write_bytes(b'synthetic-library')
            name = library.name
            for architecture, accepted in (('libc6', True), ('libc6,x86-64', False)):
                cache = subprocess.CompletedProcess(['ldconfig', '-p'], 0,
                    stdout=f'1 libs found in cache\n\t{name} ({architecture}) => {library}\n', stderr='')
                with self.subTest(architecture=architecture), \
                        mock.patch.object(launcher, '_elf_needed', return_value=[name]), \
                        mock.patch.object(launcher, 'LOADER_CANDIDATES', (str(loader),)), \
                        mock.patch.object(launcher.subprocess, 'run', return_value=cache):
                    missing = launcher.missing_dependencies(bridge, product)
                    self.assertEqual(not missing, accepted, str(missing))


if __name__ == '__main__':
    unittest.main()
