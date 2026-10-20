"""Do not mistake the product's 32-bit runtime for the 64-bit Qt helper runtime."""
import importlib.util
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest import mock

ROOT=Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('detail_runtime_installer',ROOT/'tools/package/install_system.py')
installer=importlib.util.module_from_spec(spec)
spec.loader.exec_module(installer)


class DetailRuntimePreflight(unittest.TestCase):
    def check(self,lines):
        with mock.patch.object(installer.subprocess,'run',return_value=SimpleNamespace(returncode=0,stdout=lines)):
            installer.require_detail_runtime(Path('/'))

    def test_i386_only_is_not_a_64bit_qt_runtime(self):
        cache='\n'.join(f'{name} (libc6) => /lib/i386-linux-gnu/{name}' for name in installer.DETAIL_RUNTIME)
        with self.assertRaises(ValueError):self.check(cache)

    def test_complete_64bit_runtime_is_accepted(self):
        cache='\n'.join(f'{name} (libc6,x86-64) => /lib/x86_64-linux-gnu/{name}' for name in installer.DETAIL_RUNTIME)
        self.check(cache)

    def test_library_name_substring_is_not_accepted(self):
        cache='\n'.join(f'{name}.wrong (libc6,x86-64) => /lib/x86_64-linux-gnu/{name}.wrong' for name in installer.DETAIL_RUNTIME)
        with self.assertRaises(ValueError):self.check(cache)


if __name__=='__main__':unittest.main()
